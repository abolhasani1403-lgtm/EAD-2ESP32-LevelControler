// EAD — tank geometry constants (D = 140 cm, H = 160 cm), V3.3.0
#pragma once
#include <math.h>

constexpr float TANK_DIAMETER_M = 1.40f;
constexpr float TANK_HEIGHT_M   = 1.60f;
constexpr float TANK_AREA_M2    = 3.14159265f * (TANK_DIAMETER_M * 0.5f) * (TANK_DIAMETER_M * 0.5f);
constexpr float TANK_VOLUME_L   = TANK_AREA_M2 * TANK_HEIGHT_M * 1000.0f;  // 2463.0 L
constexpr float LITERS_PER_CM   = TANK_AREA_M2 * 10.0f;                    //  15.39 L/cm
constexpr float LITERS_PER_PCT  = TANK_VOLUME_L / 100.0f;                  //  24.63 L/%

static inline float liters_from_cm(float cm)   { return cm * LITERS_PER_CM; }
static inline float liters_from_pct(float pct) { return pct * LITERS_PER_PCT; }
