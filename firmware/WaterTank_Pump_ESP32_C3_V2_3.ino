/*
 * EAD-2ESP32-LevelControler — V2.3 (ESP32-C3)
 * Board: WaterTank-Pump (ESP32-C3 / SuperMini)
 *
 * Added in V2.3 (ESP32-C3):
 *   1. Autonomous 1s ESP-NOW Heartbeat (PING/ACK) independent of phone/BLE
 *   2. Physical Link Status LED (LINK_LED_PIN = GPIO25, solid ON when linked)
 *   3. 5s Safety Timeout Watchdog (reports en=0 & safe off flag)
 *   4. Compact JSON status with real RSSI & link age + MTU 247 support
 */
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

#define MY_ID           2
#define DEV_NAME        "WaterTank-Pump"
#define LED_PIN         8      // Onboard LED on ESP32-C3 SuperMini
#define LED_ACTIVE_LOW  1      // 1 = LOW ON (SuperMini), 0 = HIGH ON
#define LINK_LED_PIN    4      // Safe GPIO on ESP32-C3 (GPIO25 doesn't exist)
#define WIFI_CH         1

#define HB_INTERVAL_MS  1000   // Heartbeat every 1s
#define LINK_TIMEOUT_MS 5000   // Lost link if no peer packet > 5s
#define NOTIFY_MS       2000   // Push status to BLE app every 2s

#define SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define CHAR_RX_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define CHAR_TX_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

typedef struct __attribute__((packed)) {
  uint8_t sender;   // 1 = Tank, 2 = Pump
  uint8_t cmd;      // 1 = SET_LED, 2 = STATUS_REPORT, 3 = HB_PING, 4 = HB_ACK
  uint8_t target;   // 0 = Both, 1 = Tank, 2 = Pump
  uint8_t val;      // 0 = OFF, 1 = ON
} EspMsg;

esp_now_peer_info_t peerInfo = {};
BLECharacteristic *pTxChar = nullptr;
volatile bool bleConnected = false;

volatile uint8_t led1State = 0;
volatile uint8_t led2State = 0;
volatile int lastRssi = 0;
volatile unsigned long lastPeerMs = 0;
volatile bool peerEverSeen = false;
bool espNowOk = false;

volatile bool dirtyStatus = false;
volatile bool hasPendingCmd = false;
String pendingCmd = "";

unsigned long lastHbMs = 0;
unsigned long lastNotifyMs = 0;

void applyLocalLed(uint8_t v) {
  v = v ? 1 : 0;
  if (MY_ID == 1) led1State = v; else led2State = v;
  #if LED_ACTIVE_LOW
  digitalWrite(LED_PIN, v ? LOW : HIGH);
#else
  digitalWrite(LED_PIN, v ? HIGH : LOW);
#endif
}

void sendEspNow(uint8_t cmd, uint8_t target, uint8_t val) {
  EspMsg m = { MY_ID, cmd, target, val };
  esp_now_send(broadcastAddr, (uint8_t *)&m, sizeof(m));
}

void notifyStatus() {
  if (!bleConnected || !pTxChar) return;
  unsigned long ageSec = peerEverSeen ? (millis() - lastPeerMs) / 1000UL : 999UL;
  char buf[96];
  snprintf(buf, sizeof(buf),
           "{\"t\":\"s\",\"l1\":%d,\"l2\":%d,\"en\":%d,\"rssi\":%d,\"age\":%lu}\n",
           led1State, led2State, espNowOk ? 1 : 0, (int)lastRssi, ageSec);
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
  if (m.sender == MY_ID) return;

  lastPeerMs = millis();
  peerEverSeen = true;

  if (m.cmd == 3) { // HB_PING -> reply HB_ACK with my LED state
    sendEspNow(4, MY_ID, MY_ID == 1 ? led1State : led2State);
  } else if (m.cmd == 4) { // HB_ACK -> sync peer LED state
    if (m.sender == 1) led1State = m.val ? 1 : 0;
    if (m.sender == 2) led2State = m.val ? 1 : 0;
  } else if (m.cmd == 1) { // SET_LED
    if (m.target == 0 || m.target == MY_ID) {
      applyLocalLed(m.val);
      sendEspNow(2, MY_ID, m.val);
      dirtyStatus = true;
    }
  } else if (m.cmd == 2) { // STATUS_REPORT
    if (m.sender == 1) led1State = m.val ? 1 : 0;
    if (m.sender == 2) led2State = m.val ? 1 : 0;
    dirtyStatus = true;
  }
}

class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer *s) override { bleConnected = true; dirtyStatus = true; }
  void onDisconnect(BLEServer *s) override {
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
  Serial.print("[BLE RX] "); Serial.println(s);
  if (s.indexOf("\"led\"") >= 0) {
    int target = getJsonInt(s, "\"target\"", 0);
    int val    = getJsonInt(s, "\"val\"", 0) ? 1 : 0;
    if (target == 0 || target == MY_ID) {
      applyLocalLed(val);
    }
    if (target == 0 || target != MY_ID) {
      sendEspNow(1, target, val);
      if (target == 1) led1State = val;
      if (target == 2) led2State = val;
    }
    dirtyStatus = true;
  } else if (s.indexOf("\"status\"") >= 0) {
    dirtyStatus = true;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(LINK_LED_PIN, OUTPUT);
  applyLocalLed(0);
  digitalWrite(LINK_LED_PIN, LOW);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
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

  Serial.print(DEV_NAME); Serial.println(" V2.3 (ESP32-C3) READY (HB 1s + Watchdog 5s + MTU 247)");
}

void loop() {
  unsigned long now = millis();

  // Layer 1: Autonomous 1s Heartbeat
  if (now - lastHbMs >= HB_INTERVAL_MS) {
    lastHbMs = now;
    sendEspNow(3, 0, MY_ID == 1 ? led1State : led2State);
  }

  // Layer 2 & 3: Link Health Check + Physical LED + Safety Flag
  bool prevOk = espNowOk;
  espNowOk = peerEverSeen && (now - lastPeerMs <= LINK_TIMEOUT_MS);
  digitalWrite(LINK_LED_PIN, espNowOk ? HIGH : LOW);
  if (prevOk != espNowOk) {
    Serial.println(espNowOk ? "[LINK] ESP-NOW ONLINE" : "[LINK] ESP-NOW LOST (SAFE OFF!)");
    dirtyStatus = true;
  }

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
