/*
 * EAD-2ESP32-LevelControler — V3.3.1 (HOTFIX)
 * Board: WaterTank-Tank (ESP32-WROOM-32) — Single BLE Gateway + ESP-NOW
 *
 * Pins:
 *   LED_PIN       = 2   (onboard blue LED, initialized AFTER WiFi/BLE + 3-blink confirm)
 *   LINK_LED_PIN  = 25  (green LED for ESP-NOW link health)
 *   TRIG_PIN      = 5   (Ultrasonic TRIG)
 *   ECHO_PIN      = 18  (Ultrasonic ECHO — use 1k/2k divider if sensor is 5V!)
 *   FLOAT_PIN     = 19  (Top safety float switch, INPUT_PULLUP, LOW = FULL)
 *
 * Memory & Flash Protection (NVS Wear-Leveling):
 *   - ZERO NVS writes in loop().
 *   - Compare-before-write (dirty check) + 10s minimum cooldown on config saves.
 *   - Fixed 10-slot circular buffer (wt_hist) for fault events only (overwrites oldest).
 *   - Automatic freeEntries() check clears old wt_hist if NVS ever runs low (< 20 slots).
 *   - Fixed-size char buffers (no unbounded String heap growth).
 *
 * ArduinoDroid Note:
 *   - No default function arguments (prevents -fpermissive prototype clash).
 *   - Compatible with ESP32 Arduino Core 3.x (including 3.3.5).
 */
#include <WiFi.h>
#include "EspMsgV330.h"
#include "SoftClock.h"
#include "PeakHold.h"
#include "TankGeometry.h"
#include <esp_wifi.h>
#include <esp_now.h>
#include <Preferences.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

#define MY_ID             1
#define DEV_NAME          "WaterTank-Tank"
#define FW_VERSION        "3.3.1"
#define LED_PIN           2
#define LINK_LED_PIN      25
#define TRIG_PIN          5
#define ECHO_PIN          18
#define FLOAT_PIN         19
#define FLOAT_ACTIVE_LOW  1
#define WIFI_CH           1

#define HB_INTERVAL_MS    1000
#define LINK_TIMEOUT_MS   5000
#define SENSOR_MS         500
#define NOTIFY_MS         1200
#define SAVE_COOLDOWN_MS  10000
#define HIST_SLOTS        10
#define NVS_MIN_FREE      20

#define SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define CHAR_RX_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define CHAR_TX_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// Packed 14-byte struct — MUST match WaterTank_Pump_ESP32_C3_V3_2_1.ino exactly!
typedef struct __attribute__((packed)) {
  uint8_t  sender;       // 1=Tank, 2=Pump
  uint8_t  cmd;          // 1=SET_LED, 2=LED_ACK, 3=HB_PING, 4=HB_ACK, 5=SET_MODE, 6=SET_RELAY, 7=SET_CFG, 8=PUMP_STAT, 9=RESET_FAULT
  uint8_t  mode;         // 1=AUTO, 0=MANUAL
  uint8_t  flags;        // bit0=led, bit1=floatFull, bit2=relayOn, bit3=waterIn, bit4=fault
  uint8_t  levelPct;     // 0..100
  uint8_t  startPct;     // 5..95
  uint8_t  stopPct;      // 10..100
  uint8_t  faultCode;    // 0=OK, 1=NO_LINK, 2=NO_WATER, 3=NO_FLOW, 4=RETRY_WAIT, 5=FLOAT_FULL (also cfgFlowSec in SET_CFG)
  uint16_t flowPps;      // pulses per second (also cfgMinPps in SET_CFG)
  uint8_t  retryRound;   // 0..5+
  uint8_t  retryTry;     // 0..3
  uint16_t retryWaitSec; // remaining seconds before next dry-run retry
} EspMsg;

Preferences prefs;
esp_now_peer_info_t peerInfo = {};
BLECharacteristic *pTxChar = nullptr;
volatile bool bleConnected = false;

// Shared runtime state
volatile uint8_t  pumpMode = 1;       // 1=AUTO (default), 0=MANUAL
volatile uint8_t  led1State = 0;
volatile uint8_t  led2State = 0;
volatile uint8_t  floatFull = 0;
volatile uint8_t  waterPct = 0;

SoftClock gClk;
PumpScheduler gSched;
uint8_t gRegime = 0, gTargetPct = 0;

volatile uint16_t distCm = 0;
volatile uint8_t  relayOn = 0;
volatile uint8_t  waterIn = 0;
volatile uint16_t flowPps = 0;
volatile uint8_t  faultCode = 0;
volatile uint8_t  prevFaultCode = 0;
volatile uint8_t  retryRound = 0;
volatile uint8_t  retryTry = 0;
volatile uint16_t retryWaitSec = 0;

// Config (NVS with compare-before-write & cooldown)
uint16_t cfgTankH    = 120;
uint16_t cfgOffset   = 15;
uint16_t cfgTankVol  = 1000;
uint8_t  cfgStartPct = 80;
uint8_t  cfgStopPct  = 95;
uint8_t  cfgFlowSec  = 5;
uint8_t  cfgMinPps   = 2;
bool     cfgDirty    = false;
unsigned long lastSaveMs = 0;
unsigned long lastHistMs = 0;
uint8_t  nvsFreeEst  = 255;

volatile int lastRssi = 0;
volatile unsigned long lastPeerMs = 0;
volatile bool peerEverSeen = false;
bool espNowOk = false;

volatile bool dirtyStatus = false;
volatile bool hasPendingCmd = false;
char pendingCmdBuf[192] = {0};

unsigned long lastHbMs = 0;
unsigned long lastSensorMs = 0;
unsigned long lastNotifyMs = 0;

void updateFreeNvsEstimate() {
  prefs.begin("wt_tank", true);
  size_t fe = prefs.freeEntries();
  prefs.end();
  nvsFreeEst = (fe > 255) ? 255 : (uint8_t)fe;
}

void pruneHistoryIfLow() {
  prefs.begin("wt_tank", true);
  size_t fe = prefs.freeEntries();
  prefs.end();
  if (fe < NVS_MIN_FREE) {
    prefs.begin("wt_hist", false);
    prefs.clear();
    prefs.end();
  }
  updateFreeNvsEstimate();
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
  updateFreeNvsEstimate();
}

void loadConfig() {
  prefs.begin("wt_tank", false);
  pumpMode    = prefs.getUChar("mode", 1) ? 1 : 0;
  cfgTankH    = prefs.getUShort("th", 120);
  cfgOffset   = prefs.getUShort("of", 15);
  cfgTankVol  = prefs.getUShort("tv", 1000);
  cfgStartPct = prefs.getUChar("sp", 80);
  cfgStopPct  = prefs.getUChar("ep", 95);
  cfgFlowSec  = prefs.getUChar("fs", 5);
  cfgMinPps   = prefs.getUChar("mp", 2);
  size_t fe   = prefs.freeEntries();
  prefs.end();
  nvsFreeEst = (fe > 255) ? 255 : (uint8_t)fe;
}

// Wear-leveling: only writes keys whose values ACTUALLY changed, with 10s cooldown
void saveConfigIfChanged(bool forceNow) {
  unsigned long now = millis();
  if (!cfgDirty) return;
  if (!forceNow && (now - lastSaveMs < SAVE_COOLDOWN_MS)) return;

  pruneHistoryIfLow();
  prefs.begin("wt_tank", false);
  if (prefs.getUChar("mode", 1) != pumpMode)        prefs.putUChar("mode", pumpMode);
  if (prefs.getUShort("th", 120) != cfgTankH)       prefs.putUShort("th", cfgTankH);
  if (prefs.getUShort("of", 15) != cfgOffset)       prefs.putUShort("of", cfgOffset);
  if (prefs.getUShort("tv", 1000) != cfgTankVol)    prefs.putUShort("tv", cfgTankVol);
  if (prefs.getUChar("sp", 80) != cfgStartPct)      prefs.putUChar("sp", cfgStartPct);
  if (prefs.getUChar("ep", 95) != cfgStopPct)       prefs.putUChar("ep", cfgStopPct);
  if (prefs.getUChar("fs", 5) != cfgFlowSec)        prefs.putUChar("fs", cfgFlowSec);
  if (prefs.getUChar("mp", 2) != cfgMinPps)         prefs.putUChar("mp", cfgMinPps);
  size_t fe = prefs.freeEntries();
  prefs.end();

  nvsFreeEst = (fe > 255) ? 255 : (uint8_t)fe;
  cfgDirty = false;
  lastSaveMs = now;
}

void applyLocalLed(uint8_t v) {
  v = v ? 1 : 0;
  led1State = v;
  digitalWrite(LED_PIN, v ? HIGH : LOW);
}

void sendEspNow(uint8_t cmd, uint8_t ledVal) {
  EspMsg m = {};
  m.sender       = MY_ID;
  m.cmd          = cmd;
  m.mode         = pumpMode;
  m.flags        = (ledVal ? 1 : 0) | (floatFull ? 2 : 0);
  m.levelPct     = waterPct;
  m.startPct     = cfgStartPct;
  m.stopPct      = cfgStopPct;
  m.faultCode    = (cmd == 7) ? cfgFlowSec : 0;
  m.flowPps      = (cmd == 7) ? cfgMinPps : 0;
  m.retryRound   = 0;
  m.retryTry     = 0;
  m.retryWaitSec = 0;
  esp_now_send(broadcastAddr, (uint8_t *)&m, sizeof(m));
}

uint16_t readUltrasonicCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(3);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  unsigned long dur = pulseIn(ECHO_PIN, HIGH, 28000UL);
  if (dur == 0) return distCm;
  uint16_t cm = (uint16_t)(dur * 0.0343f / 2.0f);
  if (cm < 2 || cm > 450) return distCm;
  return cm;
}

void sampleSensors() {
  int fRaw = digitalRead(FLOAT_PIN);
#if FLOAT_ACTIVE_LOW
  floatFull = (fRaw == LOW) ? 1 : 0;
#else
  floatFull = (fRaw == HIGH) ? 1 : 0;
#endif
  uint16_t a = readUltrasonicCm();
  uint16_t b = readUltrasonicCm();
  uint16_t c = readUltrasonicCm();
  uint16_t med = max(min(a, b), min(max(a, b), c));
  distCm = med;
  if (cfgTankH > cfgOffset) {
    float effH = (float)(cfgTankH - cfgOffset);
    float waterH = (float)cfgTankH - (float)distCm;
    int pct = (int)round((waterH / effH) * 100.0f);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    waterPct = (uint8_t)pct;
  }
}

void notifyStatus() {
  if (!bleConnected || !pTxChar) return;
  unsigned long ageSec = peerEverSeen ? (millis() - lastPeerMs) / 1000UL : 999UL;
  unsigned long upSec  = millis() / 1000UL;
  char buf[320];
  snprintf(buf, sizeof(buf),
    "{\"t\":\"s\",\"v\":\"%s\",\"md\":%u,\"l1\":%u,\"l2\":%u,\"en\":%u,\"rssi\":%d,\"age\":%lu,\"up\":%lu,"
    "\"pct\":%u,\"cm\":%u,\"fl\":%u,\"rel\":%u,\"wi\":%u,\"fp\":%u,\"fc\":%u,"
    "\"rr\":%u,\"rt\":%u,\"wt\":%u,\"sp\":%u,\"ep\":%u,\"th\":%u,\"of\":%u,\"tv\":%u,\"fs\":%u,\"mp\":%u,\"nf\":%u}\n",
    FW_VERSION, pumpMode, led1State, led2State, espNowOk ? 1 : 0, (int)lastRssi, ageSec, upSec,
    waterPct, distCm, floatFull, relayOn, waterIn, flowPps, faultCode,
    retryRound, retryTry, retryWaitSec, cfgStartPct, cfgStopPct, cfgTankH, cfgOffset, cfgTankVol, cfgFlowSec, cfgMinPps, nvsFreeEst);
  pTxChar->setValue((uint8_t *)buf, strlen(buf));
  pTxChar->notify();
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
  if (m.sender != 2) return;

  lastPeerMs = millis();
  peerEverSeen = true;

  led2State    = (m.flags & 1) ? 1 : 0;
  relayOn      = (m.flags & 4) ? 1 : 0;
  waterIn      = (m.flags & 8) ? 1 : 0;
  flowPps      = m.flowPps;
  faultCode    = m.faultCode;
  retryRound   = m.retryRound;
  retryTry     = m.retryTry;
  retryWaitSec = m.retryWaitSec;

  if (m.cmd == 3) {
    sendEspNow(4, led1State);
  } else if (m.cmd == 2 || m.cmd == 8) {
    dirtyStatus = true;
  }
}

class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer *s) override { (void)s; bleConnected = true; dirtyStatus = true; }
  void onDisconnect(BLEServer *s) override {
    (void)s;
    bleConnected = false;
    delay(120);
    BLEDevice::startAdvertising();
  }
};

class RxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) override {
    String v = c->getValue();
    size_t n = v.length();
    if (n > 0) {
      if (n >= sizeof(pendingCmdBuf)) n = sizeof(pendingCmdBuf) - 1;
      memcpy(pendingCmdBuf, v.c_str(), n);
      pendingCmdBuf[n] = '\0';
      hasPendingCmd = true;
    }
  }
};

int getJsonInt(const char *s, const char *key, int def) {
  const char *p = strstr(s, key);
  if (!p) return def;
  p = strchr(p, ':');
  if (!p) return def;
  return atoi(p + 1);
}


static bool v330HandleBle(const char *s) {
  if (getJsonInt(s, "\"cmd\"", -1) != 10) return false;
  int h = getJsonInt(s, "\"h\"", -1), m = getJsonInt(s, "\"m\"", -1);
  if (h < 0 || h > 23 || m < 0 || m > 59) return true;
  gClk.set((uint8_t)h, (uint8_t)m);
  return true;
}
void handleBleCommand(const char *s) {
  if (v330HandleBle(s)) return;
  if (strstr(s, "\"led\"")) {
    int target = getJsonInt(s, "\"target\"", 0);
    int val    = getJsonInt(s, "\"val\"", 0) ? 1 : 0;
    if (target == 0 || target == 1) applyLocalLed(val);
    if (target == 0 || target == 2) {
      led2State = val;
      sendEspNow(1, val);
    }
    dirtyStatus = true;
  } else if (strstr(s, "\"mode\"")) {
    uint8_t md = getJsonInt(s, "\"val\"", 1) ? 1 : 0;
    if (md != pumpMode) {
      pumpMode = md;
      cfgDirty = true;
    }
    sendEspNow(5, led1State);
    dirtyStatus = true;
  } else if (strstr(s, "\"relay\"")) {
    int val = getJsonInt(s, "\"val\"", 0) ? 1 : 0;
    sendEspNow(6, val);
    dirtyStatus = true;
  } else if (strstr(s, "\"cfg\"")) {
    uint16_t th = (uint16_t)constrain(getJsonInt(s, "\"th\"", cfgTankH), 20, 600);
    uint16_t of = (uint16_t)constrain(getJsonInt(s, "\"of\"", cfgOffset), 0, 150);
    uint16_t tv = (uint16_t)constrain(getJsonInt(s, "\"tv\"", cfgTankVol), 50, 50000);
    uint8_t  sp = (uint8_t)constrain(getJsonInt(s, "\"sp\"", cfgStartPct), 5, 95);
    uint8_t  ep = (uint8_t)constrain(getJsonInt(s, "\"ep\"", cfgStopPct), 10, 100);
    if (ep <= sp) ep = min(100, sp + 5);
    uint8_t  fs = (uint8_t)constrain(getJsonInt(s, "\"fs\"", cfgFlowSec), 2, 30);
    uint8_t  mp = (uint8_t)constrain(getJsonInt(s, "\"mp\"", cfgMinPps), 1, 100);

    if (th != cfgTankH || of != cfgOffset || tv != cfgTankVol ||
        sp != cfgStartPct || ep != cfgStopPct || fs != cfgFlowSec || mp != cfgMinPps) {
      cfgTankH = th; cfgOffset = of; cfgTankVol = tv;
      cfgStartPct = sp; cfgStopPct = ep; cfgFlowSec = fs; cfgMinPps = mp;
      cfgDirty = true;
    }
    sendEspNow(7, led1State);
    dirtyStatus = true;
  } else if (strstr(s, "\"reset_fault\"")) {
    sendEspNow(9, 0);
    dirtyStatus = true;
  } else if (strstr(s, "\"status\"")) {
    dirtyStatus = true;
  }
}

static_assert(sizeof(EspMsg) == ESPMSG_LEGACY_SIZE, "Unexpected ESP-NOW packet size");

void setup() {
  Serial.begin(115200);
  delay(200);
  loadConfig();

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(FLOAT_PIN, INPUT_PULLUP);
  digitalWrite(TRIG_PIN, LOW);
  sampleSensors();

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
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

  BLEDevice::init(DEV_NAME);
  BLEDevice::setMTU(247);
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new ServerCB());
  BLEService *service = server->createService(SERVICE_UUID);
  pTxChar = service->createCharacteristic(CHAR_TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  pTxChar->addDescriptor(new BLE2902());
  BLECharacteristic *rxChar = service->createCharacteristic(
      CHAR_RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rxChar->setCallbacks(new RxCB());
  service->start();

  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  adv->setMinPreferred(0x06);
  adv->setMaxPreferred(0x12);
  BLEDevice::startAdvertising();

  // Initialize GPIO2 AFTER WiFi/ESP-NOW/BLE are completely up (V2.5.2 fix)
  pinMode(LED_PIN, OUTPUT);
  pinMode(LINK_LED_PIN, OUTPUT);
  digitalWrite(LINK_LED_PIN, LOW);
  for (int i = 0; i < 3; i++) {
    digitalWrite(LED_PIN, HIGH); delay(110);
    digitalWrite(LED_PIN, LOW);  delay(110);
  }
  led1State = 0;
  Serial.println("WaterTank-Tank V3.3.1 READY");
}

void loop() {
  unsigned long now = millis();

  if (now - lastSensorMs >= SENSOR_MS) {
    lastSensorMs = now;
    sampleSensors();
    // Local calculation only; pump still uses the configured thresholds.
    gSched.setNormalTarget(cfgStopPct);
    gSched.update(waterPct, gClk.valid() ? gClk.hour() : 0);
    gRegime = gSched.peakActive() ? 1 : 0;
    gTargetPct = gSched.activeTarget();
  }

  if (now - lastHbMs >= HB_INTERVAL_MS) {
    lastHbMs = now;
    sendEspNow(3, led1State);
  }

  bool prevOk = espNowOk;
  espNowOk = peerEverSeen && (now - lastPeerMs <= LINK_TIMEOUT_MS);
  digitalWrite(LINK_LED_PIN, espNowOk ? HIGH : LOW);
  if (prevOk != espNowOk) dirtyStatus = true;

  if (hasPendingCmd) {
    hasPendingCmd = false;
    handleBleCommand(pendingCmdBuf);
  }

  // Record only critical fault transitions to rolling 10-slot NVS ring buffer
  if (faultCode != prevFaultCode) {
    prevFaultCode = faultCode;
    if (faultCode >= 2) logFaultToRingBuffer(faultCode);
    dirtyStatus = true;
  }

  // Save changed NVS settings only after cooldown (never spams flash!)
  if (cfgDirty) saveConfigIfChanged(false);

  if (dirtyStatus || (bleConnected && now - lastNotifyMs >= NOTIFY_MS)) {
    dirtyStatus = false;
    lastNotifyMs = now;
    notifyStatus();
  }

  delay(10);
}
