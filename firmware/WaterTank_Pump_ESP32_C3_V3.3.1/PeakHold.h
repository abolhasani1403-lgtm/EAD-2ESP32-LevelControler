// ================================================================
//  EAD — pump scheduler with PEAKHOLD regime, V3.3.0
//  Peak window: keep tank at 97 % while honouring the
//  protection limits minRun = 30 s and minOff = 120 s.
// ================================================================
#pragma once
#include <Arduino.h>

struct PeakHoldConfig {
  uint8_t  peakTargetPct = 97;     // ceiling during peak hours
  uint8_t  hysteresisPct = 3;      // start at target - 3 %
  uint32_t minRunMs      = 30000;  // 30 s
  uint32_t minOffMs      = 120000; // 120 s
  uint8_t  peakStartHour = 14;     // inclusive
  uint8_t  peakEndHour   = 20;     // exclusive
};

class PumpScheduler {
public:
  explicit PumpScheduler(const PeakHoldConfig &cfg = PeakHoldConfig()) : _cfg(cfg) {}

  void begin(bool initial) { _on = initial; _everOn = true; _tChange = millis(); }
  bool isOn() const { return _on; }

  static bool inPeakWindow(const PeakHoldConfig &c, uint8_t h) {
    return (c.peakStartHour <= c.peakEndHour)
      ? (h >= c.peakStartHour && h < c.peakEndHour)
      : (h >= c.peakStartHour || h < c.peakEndHour);   // wrap-around night window
  }

  // levelPct : measured level, hour : software clock hour (SoftClock::hour())
  // returns the desired pump state (true = run)
  bool update(float levelPct, uint8_t hour) {
    uint32_t now = millis();
    _peak = inPeakWindow(_cfg, hour);
    uint8_t target = _peak ? _cfg.peakTargetPct : (uint8_t)constrain(_normalTarget, 0, 100);
    _target = target;

    const float startAt = (float)target - (float)_cfg.hysteresisPct;
    const float stopAt  = (float)target;

    if (_on) {
      if (levelPct >= stopAt  && now - _tChange >= _cfg.minRunMs)  { _on = false; _tChange = now; }
    } else {
      if (levelPct <= startAt && now - _tChange >= _cfg.minOffMs)  { _on = true;  _tChange = now; }
    }
    return _on;
  }

  void setNormalTarget(uint8_t pct)   { _normalTarget = pct; }
  void forceOff()                     { if (_on) { _on = false; _tChange = millis(); } }
  bool peakActive() const             { return _peak; }
  uint8_t activeTarget() const        { return _target; }

private:
  PeakHoldConfig _cfg;
  bool     _on = false, _peak = false, _everOn = false;
  uint32_t _tChange = 0;
  uint8_t  _normalTarget = 90;
  uint8_t  _target = 90;
};
