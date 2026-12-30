// EAD — software RTC (no hardware clock on ESP32-C3), V3.3.0
// Synchronised from the Android app with the BLE command {"cmd":10,"h":H,"m":M}.
#pragma once
#include <Arduino.h>

class SoftClock {
public:
  SoftClock() : _anchorMs(0), _baseMin(0), _valid(false) {}

  void set(uint8_t h, uint8_t m) {
    _baseMin  = (uint16_t)(((h % 24) * 60u) + (m % 60u));
    _anchorMs = millis();
    _valid    = true;
  }

  bool valid() const { return _valid; }

  uint16_t minutesNow() const {
    if (!_valid) return 0;
    uint32_t el = millis() - _anchorMs;                 // unsigned, safe across wrap
    return (uint16_t)((_baseMin + (uint16_t)(el / 60000u)) % 1440u);
  }
  uint8_t hour()   const { return (uint8_t)(minutesNow() / 60u); }
  uint8_t minute() const { return (uint8_t)(minutesNow() % 60u); }

  // used by the app every 5 min; smooths millis() drift
  void resync(uint8_t h, uint8_t m) { set(h, m); }

private:
  uint32_t _anchorMs;
  uint16_t _baseMin;
  bool     _valid;
};
