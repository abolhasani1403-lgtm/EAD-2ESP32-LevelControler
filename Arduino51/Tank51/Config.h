#pragma once
#include <Arduino.h>
// USB bench only. This pin indicates LINK, never connect a relay.
constexpr int led = 2;
constexpr uint32_t boardRole = 1; // Tank=1, Pump=0
// Keep these settings identical on both boards.
constexpr uint32_t testID = 0x50EA2701;
constexpr uint8_t channelNumber = 1;
constexpr uint32_t heartbeatMs = 1000;
constexpr uint32_t timeoutMs = 3000;
constexpr uint32_t maxPacketAgeMs = 1000;
constexpr uint32_t recoveryGapMs = 1600;
constexpr unsigned requiredAcks = 3;
constexpr unsigned initialLevel = 94, startLevel = 95;
