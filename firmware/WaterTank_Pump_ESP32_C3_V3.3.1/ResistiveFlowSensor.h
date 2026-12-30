// ================================================================
//  EAD — bipolar (AC) resistive flow/level probe driver, V3.3.0
//  Two electrodes: one DRIVE pin, one ADC pin.
//  The drive polarity flips every 100 ms  ->  5 Hz net excitation per
//  electrode, zero net DC charge  ->  no electrolysis of the water path.
//  The signed difference of the two polarities cancels electrode
//  polarisation offset and gives |I*Rsense| independent of conductivity
//  drift.
// ================================================================
#pragma once
#include <Arduino.h>

#define FLOW_SAMPLE_PERIOD_MS   100      // flip polarity every 100 ms (5 Hz)
#define FLOW_SETTLE_US          300      // settling before ADC read
#define FLOW_ADC_SAMPLES        4        // median-of-4 per polarity

class ResistiveFlowSensor {
public:
  ResistiveFlowSensor(uint8_t drivePin, uint8_t adcPin)
    : _drive(drivePin), _adc(adcPin), _lastMs(0), _polarity(false),
      _vPos(0), _vNeg(0), _raw(0xFFFF), _quality(0), _cycles(0) {}

  void begin() {
    pinMode(_drive, OUTPUT);
    digitalWrite(_drive, LOW);
    pinMode(_adc, INPUT);
    analogReadResolution(12);
    analogSetPinAttenuation(_adc, ADC_11db);
    _lastMs = millis();
  }

  // call from loop(); returns true when a new sample is available
  bool update() {
    uint32_t now = millis();
    if (now - _lastMs < FLOW_SAMPLE_PERIOD_MS) return false;
    _lastMs = now;

    _polarity = !_polarity;
    int s = _sampleMedian();                 // adc value with current polarity
    if (_polarity) _vPos = s; else _vNeg = s;

    if (_cycles < 2) { _cycles++; return false; }   // wait one full period

    int diff = _vPos - _vNeg;                // offset-free magnitude
    if (diff < 0) diff = -diff;
    diff = constrain(diff, 0, 4095);
    if (_raw != 0xFFFF) {                    // quality from 5-sample spread
      int d = diff - (int)_raw; if (d < 0) d = -d;
      _quality = (uint8_t)constrain(100 - (d * 100) / (diff + 32), 0, 100);
    } else _quality = 100;
    _raw = (uint16_t)diff;
    return true;
  }

  uint16_t raw()     const { return _raw; }        // 0xFFFF until first valid sample
  uint8_t  quality() const { return _quality; }    // 0..100
  bool     polar( )  const { return _polarity; }

private:
  int _sampleMedian() {
    int v[FLOW_ADC_SAMPLES];
    digitalWrite(_drive, _polarity ? HIGH : LOW);
    delayMicroseconds(FLOW_SETTLE_US);
    for (uint8_t i = 0; i < FLOW_ADC_SAMPLES; i++) v[i] = analogRead(_adc);
    // insertion sort (4 elements)
    for (uint8_t i = 1; i < FLOW_ADC_SAMPLES; i++) {
      int k = v[i]; int8_t j = i - 1;
      while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; }
      v[j + 1] = k;
    }
    return (v[1] + v[2]) / 2;
  }

  uint8_t  _drive, _adc;
  uint32_t _lastMs;
  bool     _polarity;
  int      _vPos, _vNeg;
  uint16_t _raw;
  uint8_t  _quality;
  uint8_t  _cycles;
};
