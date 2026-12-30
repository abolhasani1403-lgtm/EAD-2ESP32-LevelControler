# EAD Level Controller V3.3.1

## Firmware Hotfix Release

Previous Version: V3.3.0
Current Version: V3.3.1

## Hardware

- Tank: ESP32-WROOM-32
- Pump: ESP32-C3 SuperMini
- Communication: ESP-NOW + BLE
- Serial Baud Rate: 115200

## Changes

- Corrected malformed setup declarations
- Corrected scheduler initialization
- Updated firmware version
- Added automated ESP32 CI workflow
- Preserved previous firmware sources

## Firmware Directories

### Tank
firmware/WaterTank_Tank_V3.3.1/

### Pump
firmware/WaterTank_Pump_ESP32_C3_V3.3.1/

## Protocol

ESP-NOW: 14-byte packet
Backward compatibility retained by design.

## Build Status

Compilation verification pending.
Hardware validation required.

## Android Application

No changes in this release.
