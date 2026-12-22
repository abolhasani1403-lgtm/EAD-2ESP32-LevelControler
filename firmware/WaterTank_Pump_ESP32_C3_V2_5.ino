/*
 * EAD-2ESP32-LevelControler — V2.5 (ESP-NOW ONLY — NO BLE!)
 * Board: WaterTank-Pump (ESP32-C3 / SuperMini / DevKitM-1)
 *
 * Role:
 *   - Dedicated ESP-NOW node (BLE completely removed for 100% radio stability)
 *   - Controlled and monitored via WaterTank-Tank (ESP32-WROOM-32 BLE Gateway)
 *   - Pins: LED_PIN = 8 (SuperMini onboard LED, ACTIVE LOW), LINK_LED_PIN = 4
 */
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>

#define MY_ID           2
#define LED_PIN         8      // Onboard LED on ESP32-C3 SuperMini
#define LED_ACTIVE_LOW  1      // 1 = LOW turns LED ON (SuperMini), 0 = HIGH turns LED ON
#define LINK_LED_PIN    4      // Safe GPIO for optional green ESP-NOW link LED
#define WIFI_CH         1

#define HB_INTERVAL_MS  1000   // Heartbeat every 1s
#define LINK_TIMEOUT_MS 5000   // Lost link if no peer packet > 5s

uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

typedef struct __attribute__((packed)) {
  uint8_t sender;   // 1 = Tank, 2 = Pump
  uint8_t cmd;      // 1 = SET_LED, 2 = STATUS_REPORT, 3 = HB_PING, 4 = HB_ACK
  uint8_t target;   // 0 = Both, 1 = Tank, 2 = Pump
  uint8_t val;      // 0 = OFF, 1 = ON
} EspMsg;

esp_now_peer_info_t peerInfo = {};

volatile uint8_t led2State = 0;
volatile int lastRssi = 0;
volatile unsigned long lastPeerMs = 0;
volatile bool peerEverSeen = false;
bool espNowOk = false;

unsigned long lastHbMs = 0;

void applyLocalLed(uint8_t v) {
  v = v ? 1 : 0;
  led2State = v;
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
  if (m.sender != 1) return; // Accept packets only from Tank (ID=1)

  lastPeerMs = millis();
  peerEverSeen = true;

  if (m.cmd == 3) { // HB_PING -> reply HB_ACK with Pump LED state
    sendEspNow(4, 1, led2State);
  } else if (m.cmd == 1) { // SET_LED command from Tank
    if (m.target == 0 || m.target == MY_ID) {
      applyLocalLed(m.val);
      sendEspNow(2, 1, led2State);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(LINK_LED_PIN, OUTPUT);
  applyLocalLed(0);
  digitalWrite(LINK_LED_PIN, LOW);

  // Pure ESP-NOW mode (NO BLE on ESP32-C3 -> full radio power & stability!)
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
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

  Serial.println("WaterTank-Pump (ESP32-C3) V2.5 READY — ESP-NOW ONLY (NO BLE)");
}

void loop() {
  unsigned long now = millis();

  // Layer 1: Autonomous 1s Heartbeat
  if (now - lastHbMs >= HB_INTERVAL_MS) {
    lastHbMs = now;
    sendEspNow(3, 1, led2State);
  }

  // Layer 2 & 3: Link Health Check + Physical LED + Safety Watchdog
  bool prevOk = espNowOk;
  espNowOk = peerEverSeen && (now - lastPeerMs <= LINK_TIMEOUT_MS);
  digitalWrite(LINK_LED_PIN, espNowOk ? HIGH : LOW);
  if (prevOk != espNowOk) {
    Serial.printf("[LINK] ESP-NOW %s (RSSI=%d dBm)\n",
                  espNowOk ? "ONLINE" : "LOST (SAFE OFF!)", (int)lastRssi);
  }

  delay(10);
}
