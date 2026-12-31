#pragma once
#include "Config.h"
// V5.0 wire format. Unauthenticated broadcast: one pair per test ID.
struct Packet {
  uint32_t id, role, session, seq, echoSession, echoSeq, level, request;
};
static_assert(sizeof(Packet)==32, "Unexpected packet layout");
static Packet peer{};
static uint32_t bootId, seq, ackSeq;
static bool ready, request, linked;
