// Standalone bench test. Disconnect all peripherals before upload.
#include <Arduino.h>
#if !defined(CONFIG_IDF_TARGET_ESP32C3)
#error Select ESP32C3 Dev Module
#endif
void setup() {
  Serial.begin(115200);
  pinMode(6, OUTPUT);
  pinMode(7, OUTPUT);
}
void loop() {
  static bool high6 = true;
  digitalWrite(6, high6 ? HIGH : LOW);
  digitalWrite(7, high6 ? LOW : HIGH);
  Serial.printf("C3 TEST ms=%lu GPIO6=%d GPIO7=%d\n", (unsigned long)millis(), high6, !high6);
  high6 = !high6;
  delay(3000);
}
