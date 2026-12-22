# EAD-2ESP32-LevelControler (V3.2.1)

نسخه نهایی کنترل مخزن آب دو-برده به همراه **دو جفت فریمور کاملاً مجزا** برای دسترسی آسان در گیت‌هاب (اپ اندروید با هر دو جفت سازگار است):

## جفت ۱: `C3 + WROOM-32` (`firmware/Pair1_C3_WROOM/`)
- برد تانک: `WaterTank_Tank_WROOM_V3_2_1/WaterTank_Tank_WROOM_V3_2_1.ino`
- برد پمپ: `WaterTank_Pump_C3_for_WROOM_V3_2_1/WaterTank_Pump_C3_for_WROOM_V3_2_1.ino`

## جفت ۲ (تست جایگزین): `C3 + ESP32-D1-R32` (`firmware/Pair2_C3_D1_R32/`)
- برد تانک: `WaterTank_Tank_D1_R32_V3_2_1/WaterTank_Tank_D1_R32_V3_2_1.ino`
- برد پمپ: `WaterTank_Pump_C3_for_D1_R32_V3_2_1/WaterTank_Pump_C3_for_D1_R32_V3_2_1.ino`

## پایه‌های برد تانک (یکسان در WROOM-32 و D1-R32)
- `LED_PIN = 2` (مقداردهی بعد از WiFi/BLE + ۳ چشمک)
- `LINK_LED_PIN = 25`
- `TRIG_PIN = 5` / `ECHO_PIN = 18`
- `FLOAT_PIN = 19` (`INPUT_PULLUP`, LOW = پر)

## پایه‌های برد پمپ (`ESP32-C3` — بدون BLE)
- `LED_PIN = 10` (Active HIGH)
- `LINK_LED_PIN = 4`
- `RELAY_PIN = 5`
- `WATER_IN_PIN = 6` (`INPUT_PULLUP`, LOW = آب موجود)
- `FLOW_PIN = 7` (Interrupt RISING)
