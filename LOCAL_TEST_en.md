# Testing V0.1.8 on ESP32-C6 + CH375B

Source-only package; no prebuilt firmware is included.

1. Open `esp32-c6-ch375-printserver.ino` with `MobilePrint.h`, `IppCodec.h` and `PwgRaster.h` beside it.
2. Install Arduino-ESP32 3.3.10 and Adafruit NeoPixel 1.15.5. Select ESP32-C6, 4 MB Flash, USB CDC On Boot enabled, No OTA (2MB APP/2MB SPIFFS).
3. Build/upload in Arduino IDE; wire CH375B as shown in README.
4. Join the same network as the phone. Enable Android Default Print Service or Mopria; choose HP P2015 ESP32 or add `ipp://IP:631/ipp/print` manually.
5. Test A4 mono at 600 dpi, then 300 dpi, then a two-page P2015d duplex job with long/short-edge binding.
6. Test RAW 9100 and LPR 515 separately with the vendor Windows driver.
7. After every job Serial prints `[USB] Профиль: …` (USB profile): time spent writing into the CH375 versus waiting for USB. If writing into the CH375 is a large share, try the experimental fast bus: `#define CH375_FAST_BUS 1` above the `#include` lines at the top of the sketch. Compare the profile line and run several large jobs in a row; on any transfer error set it back to 0.

Shared logic was physically validated on S3. The latest C6 version needs hardware testing. Capture 115200-baud Serial logs on failures.

Host tests: `bash tests/run.sh`. IPP diagnostics: `python tools/ipp_smoke.py IP`; `--print` sends a physical page. See README for limits and bug-fix maintenance status.
