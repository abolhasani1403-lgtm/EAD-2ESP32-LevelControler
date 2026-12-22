# EAD-2ESP32-LevelControler (V3.2.1)

نسخه نهایی کنترل مخزن آب دو-برده (`ESP32-WROOM-32` + `ESP32-C3`) بدون منوی مراحل تست.

## تغییرات نسخه V3.2.1
- اصلاح نام نصب‌شده برنامه اندروید در `strings.xml` و `AndroidManifest.xml` (جایگزینی `V2.1` با `@string/app_name` ← `کنترل مخزن آب V3.2.1`).
- به‌روزرسانی `versionCode 321` و `versionName "3.2.1"` در `build.gradle` و ورکفلوی GitHub Actions.
- حفظ کامل قابلیت‌های نسخه نهایی `V3.2` (کنترل `AUTO/MANUAL`، بافر حلقوی ۱۰تایی خطاها در `NVS`، `SAVE_COOLDOWN_MS = 10000`، مقایسه قبل از نوشتن، پاک‌سازی خودکار فضای کم `NVS` و لاگ حلقوی ۸۰تایی در اپ).
