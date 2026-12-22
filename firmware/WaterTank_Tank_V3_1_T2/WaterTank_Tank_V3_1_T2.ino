/*
 * EAD-2ESP32-LevelControler — V3.1.T2 (Complete All-in-One Edition)
 * Board: WaterTank-Tank (ESP32-WROOM-32) — Single BLE Gateway + ESP-NOW
 *
 * Pins:
 *   LED_PIN       = 2   (onboard blue LED, initialized AFTER WiFi/BLE + 3-blink confirm)
 *   LINK_LED_PIN  = 25  (green LED for ESP-NOW link health)
 *   TRIG_PIN      = 5   (Ultrasonic TRIG)
 *   ECHO_PIN      = 18  (Ultrasonic ECHO — use 1k/2k divider if sensor is 5V!)
 *   FLOAT_PIN     = 19  (Top safety float switch, INPUT_PULLUP, LOW = FULL)
 *
 * ArduinoDroid Note:
 *   - No default function arguments (prevents -fpermissive prototype clash).
 *   - Compatible with ESP32 Arduino Core 3.x (including 3.3.5).
 */
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <Preferences.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

#define MY_ID            1
#define DEV_NAME         "WaterTank-Tank"
#define FW_VERSION       "3.1.T2"
#define LED_PIN          2
#define LINK_LED_PIN     25
#define TRIG_PIN         5
#define ECHO_PIN         18
#define FLOAT_PIN        19
#define FLOAT_ACTIVE_LOW 1
#define WIFI_CH          1

#define HB_INTERVAL_MS   1000
#define LINK_TIMEOUT_MS  5000
#define SENSOR_MS        500
#define NOTIFY_MS        1200

#define SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define CHAR_RX_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define CHAR_TX_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// Packed 14-byte struct — MUST match WaterTank_Pump_ESP32_C3_V3_1_T2.ino exactly!
typedef struct __attribute__((packed)) {
  uint8_t  sender;       // 1=Tank, 2=Pump
  uint8_t  cmd;          // 1=SET_LED, 2=LED_ACK, 3=HB_PING, 4=HB_ACK, 5=SET_STAGE, 6=SET_RELAY, 7=SET_CFG, 8=PUMP_STAT, 9=RESET_FAULT
  uint8_t  stage;        // 1..5
  uint8_t  flags;        // bit0=led, bit1=floatFull, bit2=relayOn, bit3=waterIn, bit4=fault
  uint8_t  levelPct;     // 0..100
  uint8_t  startPct;     // 5..95
  uint8_t  stopPct;      // 10..100
  uint8_t  faultCode;    // 0=OK, 1=NO_LINK, 2=NO_WATER, 3=NO_FLOW, 4=RETRY_WAIT, 5=FLOAT_FULL (also carries cfgFlowSec in SET_CFG)
  uint16_t flowPps;      // pulses per second (also carries cfgMinPps in SET_CFG)
  uint8_t  retryRound;   // 0..5+
  uint8_t  retryTry;     // 0..3
  uint16_t retryWaitSec; // remaining seconds before next dry-run retry
} EspMsg;

Preferences prefs;
esp_now_peer_info_t peerInfo = {};
BLECharacteristic *pTxChar = nullptr;
volatile bool bleConnected = false;

// Shared state
volatile uint8_t  activeStage = 1;
volatile uint8_t  led1State = 0;
volatile uint8_t  led2State = 0;
volatile uint8_t  floatFull = 0;
volatile uint8_t  waterPct = 0;
volatile uint16_t distCm = 0;
volatile uint8_t  relayOn = 0;
volatile uint8_t  waterIn = 0;
volatile uint16_t flowPps = 0;
volatile uint8_t  faultCode = 0;
volatile uint8_t  retryRound = 0;
volatile uint8_t  retryTry = 0;
volatile uint16_t retryWaitSec = 0;

// Config (persisted in NVS)
uint16_t cfgTankH    = 120;
uint16_t cfgOffset   = 15;
uint16_t cfgTankVol  = 1000;
uint8_t  cfgStartPct = 80;
uint8_t  cfgStopPct  = 95;
uint8_t  cfgFlowSec  = 5;
uint8_t  cfgMinPps   = 2;

volatile int lastRssi = 0;
volatile unsigned long lastPeerMs = 0;
volatile bool peerEverSeen = false;
bool espNowOk = false;

volatile bool dirtyStatus = false;
volatile bool hasPendingCmd = false;
String pendingCmd = "";

unsigned long lastHbMs = 0;
unsigned long lastSensorMs = 0;
unsigned long lastNotifyMs = 0;

void loadConfig() {
  prefs.begin("wt_tank", false);
  activeStage = prefs.getUChar("stage", 1);
  if (activeStage < 1 || activeStage > 5) activeStage = 1;
  cfgTankH    = prefs.getUShort("th", 120);
  cfgOffset   = prefs.getUShort("of", 15);
  cfgTankVol  = prefs.getUShort("tv", 1000);
  cfgStartPct = prefs.getUChar("sp", 80);
  cfgStopPct  = prefs.getUChar("ep", 95);
  cfgFlowSec  = prefs.getUChar("fs", 5);
  cfgMinPps   = prefs.getUChar("mp", 2);
}

void saveConfig() {
  prefs.putUChar("stage", activeStage);
  prefs.putUShort("th", cfgTankH);
  prefs.putUShort("of", cfgOffset);
  prefs.putUShort("tv", cfgTankVol);
  prefs.putUChar("sp", cfgStartPct);
  prefs.putUChar("ep", cfgStopPct);
  prefs.putUChar("fs", cfgFlowSec);
  prefs.putUChar("mp", cfgMinPps);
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
  m.stage        = activeStage;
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
  // 3-sample median filter for ultrasonic stability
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
  char buf[245];
  snprintf(buf, sizeof(buf),
    "{\"t\":\"s\",\"v\":\"%s\",\"st\":%u,\"l1\":%u,\"l2\":%u,\"en\":%u,\"rssi\":%d,\"age\":%lu,\"up\":%lu,"
    "\"pct\":%u,\"cm\":%u,\"fl\":%u,\"rel\":%u,\"wi\":%u,\"fp\":%u,\"fc\":%u,"
    "\"rr\":%u,\"rt\":%u,\"wt\":%u,\"sp\":%u,\"ep\":%u,\"th\":%u,\"of\":%u,\"tv\":%u,\"fs\":%u,\"mp\":%u}\n",
    FW_VERSION, activeStage, led1State, led2State, espNowOk ? 1 : 0, (int)lastRssi, ageSec, upSec,
    waterPct, distCm, floatFull, relayOn, waterIn, flowPps, faultCode,
    retryRound, retryTry, retryWaitSec, cfgStartPct, cfgStopPct, cfgTankH, cfgOffset, cfgTankVol, cfgFlowSec, cfgMinPps);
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
    if (v.length() > 0) { pendingCmd = v; hasPendingCmd = true; }
  }
};

int getJsonInt(const String &s, const char *key, int def) {
  int i = s.indexOf(key);
  if (i < 0) return def;
  i = s.indexOf(':', i);
  if (i < 0) return def;
  return s.substring(i + 1).toInt();
}

void handleBleCommand(const String &s) {
  if (s.indexOf("\"led\"") >= 0) {
    int target = getJsonInt(s, "\"target\"", 0);
    int val    = getJsonInt(s, "\"val\"", 0) ? 1 : 0;
    if (target == 0 || target == 1) applyLocalLed(val);
    if (target == 0 || target == 2) {
      led2State = val;
      sendEspNow(1, val);
    }
    dirtyStatus = true;
  } else if (s.indexOf("\"stage\"") >= 0) {
    int st = getJsonInt(s, "\"val\"", 1);
    if (st >= 1 && st <= 5) {
      activeStage = (uint8_t)st;
      saveConfig();
      sendEspNow(5, led1State);
      dirtyStatus = true;
    }
  } else if (s.indexOf("\"relay\"") >= 0) {
    int val = getJsonInt(s, "\"val\"", 0) ? 1 : 0;
    sendEspNow(6, val);
    dirtyStatus = true;
  } else if (s.indexOf("\"cfg\"") >= 0) {
    cfgTankH    = (uint16_t)constrain(getJsonInt(s, "\"th\"", cfgTankH), 20, 600);
    cfgOffset   = (uint16_t)constrain(getJsonInt(s, "\"of\"", cfgOffset), 0, 150);
    cfgTankVol  = (uint16_t)constrain(getJsonInt(s, "\"tv\"", cfgTankVol), 50, 50000);
    cfgStartPct = (uint8_t)constrain(getJsonInt(s, "\"sp\"", cfgStartPct), 5, 95);
    cfgStopPct  = (uint8_t)constrain(getJsonInt(s, "\"ep\"", cfgStopPct), 10, 100);
    if (cfgStopPct <= cfgStartPct) cfgStopPct = min(100, cfgStartPct + 5);
    cfgFlowSec  = (uint8_t)constrain(getJsonInt(s, "\"fs\"", cfgFlowSec), 2, 30);
    cfgMinPps   = (uint8_t)constrain(getJsonInt(s, "\"mp\"", cfgMinPps), 1, 100);
    saveConfig();
    sendEspNow(7, led1State);
    dirtyStatus = true;
  } else if (s.indexOf("\"reset_fault\"") >= 0) {
    sendEspNow(9, 0);
    dirtyStatus = true;
  } else if (s.indexOf("\"status\"") >= 0) {
    dirtyStatus = true;
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  loadConfig();

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(FLOAT_PIN, INPUT_PULLUP);
  digitalWrite(TRIG_PIN, LOW);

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
  Serial.println("WaterTank-Tank V3.1.T2 READY");
}

void loop() {
  unsigned long now = millis();

  if (now - lastSensorMs >= SENSOR_MS) {
    lastSensorMs = now;
    sampleSensors();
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
    String cmd = pendingCmd;
    handleBleCommand(cmd);
  }

  if (dirtyStatus || (bleConnected && now - lastNotifyMs >= NOTIFY_MS)) {
    dirtyStatus = false;
    lastNotifyMs = now;
    notifyStatus();
  }

  delay(10);
}
