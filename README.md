# EAD-2ESP32-LevelControler (V2.0)

کنترل هوشمند مخزن آب با دو برد **ESP32-WROOM-32** و **ESP32-D1-R32** (ارتباط **ESP-NOW** + **Dual BLE**).

## محتویات بسته V2.0
- پروژه کامل اندروید (`app/`) با **BLE بومی اندروید** (`BluetoothLeScanner` + `BluetoothGatt`) متصل به رابط کاربری WebView آفلاین.
- GitHub Actions آماده (`.github/workflows/build-apk.yml`) برای تولید خودکار APK.
- کدهای اصلاح‌شده بردها در پوشه `firmware/`:
  - `WaterTank_Tank_V2_0.ino` (`ESP32-WROOM-32`)
  - `WaterTank_Pump_V2_0.ino` (`ESP32-D1-R32`)

## اصلاحات کلیدی V2.0 برای ESP32 Core 3.3.5
- تغییر `WiFi.setSleep(false)` به `WiFi.setSleep(true)` برای هم‌زیستی صحیح **BLE + ESP-NOW**.
- قفل کردن کانال وای‌فای روی **Channel 1** روی هر دو برد.
- تنظیم پارامترهای `BLEAdvertising` (`setMinPreferred(0x06)`) برای کشف سریع در اندروید.
