/*
 * EAD-2ESP32-LevelControler — V3.3.1 (HOTFIX — ESP-NOW ONLY)
 * Board: WaterTank-Pump (ESP32-C3 / SuperMini)
 *
 * Pins:
 *   LED_PIN          = 10  (user-configured LED pin, active HIGH)
 *   LINK_LED_PIN     = 4   (green LED for ESP-NOW link health)
 *   RELAY_PIN        = 5   (pump relay output)
 *   WATER_IN_PIN     = 6   (pre-pump water sensor, INPUT_PULLUP, LOW = water present)
 *   FLOW_PIN         = 7   (post-pump flowmeter pulse input, Interrupt RISING)
 *
 * Memory & Flash Protection (NVS Wear-Leveling):
 *   - ZERO NVS writes in loop().
 *   - Compare-before-write (dirty check) + 10s minimum cooldown on config saves.
 *   - Fixed 10-slot circular buffer (wt_hist) for fault events only (overwrites oldest).
 *   - Automatic freeEntries() check clears old wt_hist if NVS runs low (< 20 slots).
 *   - BLE completely removed for 100% radio stability.
 *
 * ArduinoDroid Note:
 *   - No default function arguments (prevents -fpermissive prototype clash).
 */
#include <WiFi.h>
#include "EspMsgV330.h"
#include "SoftClock.h"
#include "PeakHold.h"
#include "ResistiveFlowSensor.h"
#include <esp_wifi.h>
#include <esp_now.h>
#include <Preferences.h>

#define MY_ID             2
#define RFS_DRIVE_PIN 3
#define RFS_ADC_PIN 1
#define FW_VERSION        "3.3.1"
#define LED_PIN           10
#define LED_ACTIVE_LOW    0
#define LINK_LED_PIN      4
#define RELAY_PIN         5
#define RELAY_ACTIVE_LOW  0
#define WATER_IN_PIN      6
#define WATER_ACTIVE_LOW  1
#define FLOW_PIN          7
#define WIFI_CH           1

#define HB_INTERVAL_MS    1000
#define LINK_TIMEOUT_MS   5000
#define SAVE_COOLDOWN_MS  10000
#define HIST_SLOTS        10
#define NVS_MIN_FREE      20

uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// Packed 14-byte struct — MUST match WaterTank_Tank_V3_2_1.ino exactly!
typedef struct __attribute__((packed)) {
  uint8_t  sender;
  uint8_t  cmd;          // 1=SET_LED, 2=LED_ACK, 3=HB_PING, 4=HB_ACK, 5=SET_MODE, 6=SET_RELAY, 7=SET_CFG, 8=PUMP_STAT, 9=RESET_FAULT
  uint8_t  mode;         // 1=AUTO, 0=MANUAL
  uint8_t  flags;        // bit0=led, bit1=floatFull, bit2=relayOn, bit3=waterIn, bit4=fault
  uint8_t  levelPct;
  uint8_t  startPct;
  uint8_t  stopPct;
  uint8_t  faultCode;    // 0=OK, 1=NO_LINK, 2=NO_WATER, 3=NO_FLOW, 4=RETRY_WAIT, 5=FLOAT_FULL
  uint16_t flowPps;
  uint8_t  retryRound;
  uint8_t  retryTry;
  uint16_t retryWaitSec;
} EspMsg;

Preferences prefs;
esp_now_peer_info_t peerInfo = {};

volatile uint8_t  led2State = 0;
volatile uint8_t  relayOn = 0;
volatile uint8_t  waterIn = 0;
volatile uint8_t  pumpMode = 1; // 1=AUTO (default), 0=MANUAL
volatile uint8_t  tankLevelPct = 0;
volatile uint8_t  tankFloatFull = 0;
volatile uint8_t  cfgStartPct = 80;
volatile uint8_t  cfgStopPct = 95;
volatile uint8_t  cfgFlowSec = 5;
volatile uint16_t cfgMinPps = 2;

volatile uint32_t flowPulses = 0;
volatile uint16_t flowPps = 0;
volatile uint8_t  faultCode = 0;
uint8_t           prevFaultCode = 0;
volatile uint8_t  retryRound = 0;
volatile uint8_t  retryTry = 0;
volatile uint16_t retryWaitSec = 0;

volatile bool cfgDirty = false;
unsigned long lastSaveMs = 0;
unsigned long lastHistMs = 0;

volatile int lastRssi = 0;
volatile unsigned long lastPeerMs = 0;
volatile bool peerEverSeen = false;
bool espNowOk = false;

// Retry escalation state machine
unsigned long pumpStartMs = 0;
unsigned long retryUntilMs = 0;
bool waitingRetry = false;

unsigned long lastHbMs = 0;
unsigned long lastFlowMs = 0;

void IRAM_ATTR onFlowPulse() { flowPulses++; }

void pruneHistoryIfLow() {
  prefs.begin("wt_pump", true);
  size_t fe = prefs.freeEntries();
  prefs.end();
  if (fe < NVS_MIN_FREE) {
    prefs.begin("wt_hist", false);
    prefs.clear();
    prefs.end();
  }
}

void logFaultToRingBuffer(uint8_t fc) {
  if (fc < 2) return;
  unsigned long now = millis();
  if (now - lastHistMs < SAVE_COOLDOWN_MS) return;
  lastHistMs = now;
  pruneHistoryIfLow();
  prefs.begin("wt_hist", false);
  uint8_t idx = prefs.getUChar("idx", 0) % HIST_SLOTS;
  char key[6];
  snprintf(key, sizeof(key), "e%u", idx);
  uint32_t packed = ((now / 1000UL) << 8) | fc;
  prefs.putULong(key, packed);
  prefs.putUChar("idx", (uint8_t)((idx + 1) % HIST_SLOTS));
  prefs.end();
}

void saveConfigIfChanged() {
  unsigned long now = millis();
  if (!cfgDirty || (now - lastSaveMs < SAVE_COOLDOWN_MS)) return;
  pruneHistoryIfLow();
  prefs.begin("wt_pump", false);
  if (prefs.getUChar("mode", 1) != pumpMode)      prefs.putUChar("mode", pumpMode);
  if (prefs.getUChar("sp", 80) != cfgStartPct)    prefs.putUChar("sp", cfgStartPct);
  if (prefs.getUChar("ep", 95) != cfgStopPct)     prefs.putUChar("ep", cfgStopPct);
  if (prefs.getUChar("fs", 5) != cfgFlowSec)      prefs.putUChar("fs", cfgFlowSec);
  if (prefs.getUShort("mp", 2) != cfgMinPps)      prefs.putUShort("mp", cfgMinPps);
  prefs.end();
  cfgDirty = false;
  lastSaveMs = now;
}

void applyLocalLed(uint8_t v) {
  v = v ? 1 : 0;
  led2State = v;
#if LED_ACTIVE_LOW
  digitalWrite(LED_PIN, v ? LOW : HIGH);
#else
  digitalWrite(LED_PIN, v ? HIGH : LOW);
#endif
}

void applyRelay(uint8_t on) {
  on = on ? 1 : 0;
  if (on && !relayOn) pumpStartMs = millis();
  relayOn = on;
#if RELAY_ACTIVE_LOW
  digitalWrite(RELAY_PIN, on ? LOW : HIGH);
#else
  digitalWrite(RELAY_PIN, on ? HIGH : LOW);
#endif
}

void sendEspNow(uint8_t cmd) {
  EspMsg m = {};
  m.sender       = MY_ID;
  m.cmd          = cmd;
  m.mode         = pumpMode;
  m.flags        = (led2State ? 1 : 0) | (relayOn ? 4 : 0) | (waterIn ? 8 : 0) | (faultCode ? 16 : 0);
  m.levelPct     = tankLevelPct;
  m.startPct     = cfgStartPct;
  m.stopPct      = cfgStopPct;
  m.faultCode    = faultCode;
  m.flowPps      = flowPps;
  m.retryRound   = retryRound;
  m.retryTry     = retryTry;
  m.retryWaitSec = retryWaitSec;
  esp_now_send(broadcastAddr, (uint8_t *)&m, sizeof(m));
}

void resetFaults() {
  faultCode = 0;
  retryRound = 0;
  retryTry = 0;
  retryWaitSec = 0;
  waitingRetry = false;
  retryUntilMs = 0;
}

#if defined(ESP_ARDUINO_VERSION) && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 0)
void onDataSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
#else
void onDataSent(const uint8_t *info, esp_now_send_status_t status) {
#endif
  (void)info; (void)status;
}

#if defined(ESP_ARDUINO_VERSION) && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (info && info->rx_ctrl) lastRssi = info->rx_ctrl->rssi;
#else
void onDataRecv(const uint8_t *info, const uint8_t *data, int len) {
  (void)info;
#endif
  if (len != (int)sizeof(EspMsg)) return;
  EspMsg m;
  memcpy(&m, data, sizeof(m));
  if (m.sender != 1) return;

  lastPeerMs = millis();
  peerEverSeen = true;

  tankFloatFull = (m.flags & 2) ? 1 : 0;
  tankLevelPct  = m.levelPct;

  if (m.cmd == 5) {
    uint8_t md = m.mode ? 1 : 0;
    if (md != pumpMode) {
      pumpMode = md;
      cfgDirty = true;
    }
    resetFaults();
    sendEspNow(8);
    return;
  }
  if (m.cmd == 7) {
    if (cfgStartPct != m.startPct || cfgStopPct != m.stopPct ||
        cfgFlowSec != m.faultCode || cfgMinPps != m.flowPps) {
      cfgStartPct = m.startPct;
      cfgStopPct  = m.stopPct;
      cfgFlowSec  = m.faultCode;
      cfgMinPps   = m.flowPps;
      cfgDirty = true;
    }
    sendEspNow(8);
  } else if (m.cmd == 1) {
    applyLocalLed(m.flags & 1);
    sendEspNow(2);
  } else if (m.cmd == 6) {
    // Manual relay command works in MANUAL mode (or safely forces OFF in any mode)
    if (!(m.flags & 1)) {
      applyRelay(0);
    } else if (pumpMode == 0 && espNowOk && !tankFloatFull) {
      applyRelay(1);
    }
    sendEspNow(8);
  } else if (m.cmd == 9) {
    resetFaults();
    sendEspNow(8);
  } else if (m.cmd == 3) {
    sendEspNow(4);
  }
}

void runControlLogic(unsigned long now) {
  // Universal safety interlocks (always active in both AUTO and MANUAL modes!)
  if (!espNowOk) {
    applyRelay(0);
    faultCode = 1;
    retryWaitSec = 0;
    return;
  }
  if (tankFloatFull) {
    applyRelay(0);
    faultCode = 5;
    waitingRetry = false;
    retryWaitSec = 0;
    return;
  }

  // Manual mode: safety guards stay ON, auto logic pauses
  if (pumpMode == 0) {
    if (faultCode == 1 || faultCode == 5) faultCode = 0;
    retryWaitSec = 0;
    return;
  }

  // AUTO mode: Full autonomous pump control + dry-run escalation
  if (!waterIn) {
    applyRelay(0);
    faultCode = 2;
    retryWaitSec = 0;
    return;
  } else if (faultCode == 2) {
    faultCode = 0;
  }

  if (relayOn) {
    retryWaitSec = 0;
    if (tankLevelPct >= cfgStopPct) {
      applyRelay(0);
      resetFaults();
      return;
    }
    if (now - pumpStartMs >= (unsigned long)cfgFlowSec * 1000UL) {
      if (flowPps < cfgMinPps) {
        applyRelay(0);
        faultCode = 3; // Pump fault: water present but no flow!
        retryTry++;
        waitingRetry = true;
        if (retryTry < 3) {
          retryUntilMs = now + 60UL * 1000UL;          // 1 min retry (3 tries)
        } else {
          retryTry = 0;
          retryRound++;
          if (retryRound <= 5) {
            retryUntilMs = now + 15UL * 60UL * 1000UL; // 15 min wait (up to 5 rounds)
          } else {
            retryUntilMs = now + 60UL * 60UL * 1000UL; // 1 hour loop indefinitely
          }
        }
      } else {
        if (retryTry > 0 || retryRound > 0 || faultCode == 3) resetFaults();
      }
    }
  } else {
    if (waitingRetry) {
      long remMs = (long)(retryUntilMs - now);
      if (remMs <= 0) {
        waitingRetry = false;
        retryWaitSec = 0;
        if (tankLevelPct <= cfgStartPct && waterIn && !tankFloatFull) {
          applyRelay(1);
        }
      } else {
        retryWaitSec = (uint16_t)(remMs / 1000L);
        if (faultCode != 3) faultCode = 4;
      }
    } else {
      retryWaitSec = 0;
      if (tankLevelPct <= cfgStartPct && waterIn && !tankFloatFull) {
        faultCode = 0;
        applyRelay(1);
      }
    }
  }
}

static_assert(sizeof(EspMsg) == ESPMSG_LEGACY_SIZE, "Unexpected ESP-NOW packet size");
ResistiveFlowSensor rfs(RFS_DRIVE_PIN, RFS_ADC_PIN);
uint16_t tFlowAdc = FLOW_ADC_INVALID;

void setup() {
  pinMode(RELAY_PIN, OUTPUT);
  applyRelay(0);
  rfs.begin();
  Serial.begin(115200);
  prefs.begin("wt_pump", true);
  pumpMode    = prefs.getUChar("mode", 1) ? 1 : 0;
  cfgStartPct = prefs.getUChar("sp", 80);
  cfgStopPct  = prefs.getUChar("ep", 95);
  cfgFlowSec  = prefs.getUChar("fs", 5);
  cfgMinPps   = prefs.getUShort("mp", 2);
  prefs.end();

  pinMode(WATER_IN_PIN, INPUT_PULLUP);
  pinMode(FLOW_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(FLOW_PIN), onFlowPulse, RISING);

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  esp_wifi_set_channel(WIFI_CH, WIFI_SECOND_CHAN_NONE);
  delay(150);

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed!");
    while (true) delay(500);
  }
  esp_now_register_send_cb(onDataSent);
  esp_now_register_recv_cb(onDataRecv);

  memcpy(peerInfo.peer_addr, broadcastAddr, 6);
  peerInfo.channel = WIFI_CH;
  peerInfo.encrypt = false;
  esp_now_add_peer(&peerInfo);

  pinMode(LED_PIN, OUTPUT);
  pinMode(LINK_LED_PIN, OUTPUT);
  applyLocalLed(0);
  digitalWrite(LINK_LED_PIN, LOW);

  Serial.println("WaterTank-Pump (ESP32-C3) V3.3.1 READY — ESP-NOW ONLY");
}

void loop() {
  rfs.update();
  tFlowAdc = rfs.raw();
  unsigned long now = millis();

  int wRaw = digitalRead(WATER_IN_PIN);
#if WATER_ACTIVE_LOW
  waterIn = (wRaw == LOW) ? 1 : 0;
#else
  waterIn = (wRaw == HIGH) ? 1 : 0;
#endif

  if (now - lastFlowMs >= 1000) {
    noInterrupts();
    uint32_t p = flowPulses;
    flowPulses = 0;
    interrupts();
    flowPps = (uint16_t)p;
    lastFlowMs = now;
  }

  espNowOk = peerEverSeen && (now - lastPeerMs <= LINK_TIMEOUT_MS);
  digitalWrite(LINK_LED_PIN, espNowOk ? HIGH : LOW);

  runControlLogic(now);

  // Rolling NVS fault log only on transitions + wear-leveling save cooldown
  if (faultCode != prevFaultCode) {
    prevFaultCode = faultCode;
    if (faultCode >= 2) logFaultToRingBuffer(faultCode);
  }
  if (cfgDirty) saveConfigIfChanged();

  if (now - lastHbMs >= HB_INTERVAL_MS) {
    lastHbMs = now;
    sendEspNow(3);
  }

  delay(10);
}
