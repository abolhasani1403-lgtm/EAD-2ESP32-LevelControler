// ================================================================
//  EAD WaterTank LevelController  —  EspMsgV330.h   (V3.3.0)
//  Wire-compatible extension of the legacy 14-byte EspMsg to 20 bytes.
//  Drop this file next to your .ino sketch (Arduino: sketch folder,
//  or add a "common" folder and #include "common/EspMsgV330.h").
// ================================================================
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>

#define ESPMSG_LEGACY_SIZE   14
#define ESPMSG_V330_SIZE     20
#define ESPMSG_TRAILER_SIZE  6

#define REGIME_NORMAL     0
#define REGIME_PEAKHOLD   1
#define REGIME_NIGHT      2
#define REGIME_MANUAL     3
#define REGIME_FAULT      4

#define FLOW_ADC_INVALID  0xFFFFu

// ---- Trailer carried at byte offset 14..19 of the 20-byte packet ----
typedef struct {
  uint8_t  regime;      // REGIME_* value
  uint8_t  clockH;      // 0..23  (software RTC, set by cmd=10)
  uint8_t  clockM;      // 0..59
  uint8_t  targetPct;   // dynamic target, 97 in PEKHOLD else set-point
  uint16_t flowAdcRaw;  // resistive flow sensor, 12-bit, 0xFFFF = invalid
} EspMsgTrailer;

static inline void trailer_default(EspMsgTrailer *t) {
  t->regime     = REGIME_NORMAL;
  t->clockH     = 0;
  t->clockM     = 0;
  t->targetPct  = 0;
  t->flowAdcRaw = FLOW_ADC_INVALID;
}

// Build a 20-byte wire buffer: legacy[14] copied verbatim, trailer appended.
static inline size_t espmsg_v330_pack(const uint8_t legacy[ESPMSG_LEGACY_SIZE],
                                      const EspMsgTrailer *t,
                                      uint8_t out[ESPMSG_V330_SIZE]) {
  memcpy(out, legacy, ESPMSG_LEGACY_SIZE);
  out[14] = t->regime;
  out[15] = t->clockH;
  out[16] = t->clockM;
  out[17] = t->targetPct;
  out[18] = (uint8_t)(t->flowAdcRaw & 0xFF);
  out[19] = (uint8_t)(t->flowAdcRaw >> 8);
  return ESPMSG_V330_SIZE;
}

// Parse an incoming packet of ANY length (14 = old firmware, 20 = V3.3.0).
static inline bool espmsg_v330_unpack(const uint8_t *in, size_t len,
                                      uint8_t legacyOut[ESPMSG_LEGACY_SIZE],
                                      EspMsgTrailer *t) {
  if (len < ESPMSG_LEGACY_SIZE) { trailer_default(t); return false; }
  memcpy(legacyOut, in, ESPMSG_LEGACY_SIZE);
  trailer_default(t);
  if (len >= ESPMSG_V330_SIZE) {
    t->regime     = in[14];
    t->clockH     = in[15];
    t->clockM     = in[16];
    t->targetPct  = in[17];
    t->flowAdcRaw = (uint16_t)in[18] | ((uint16_t)in[19] << 8);
    return true;
  }
  return false;   // legacy peer: trailer stays at defaults
}

static inline void trailer_clock_str(const EspMsgTrailer *t, char *buf, size_t n) {
  snprintf(buf, n, "%02u:%02u", (unsigned)t->clockH, (unsigned)t->clockM);
}
