# Final C6 encoder test / Финальный тест C6 — V0.2.22

Stable source release; no binary. / Стабильная версия исходников, без бинарника.

- Auto: PCL 5 → PCL XL → PostScript, based on the printer IEEE 1284 Device ID.
- PCL XL: Raw/RLE/DeltaRow and white-area cropping; 32 KiB band, then 16 KiB, then legacy class 1.1.
- PCL 5: continuous full-width RGB with adaptive Mode 0/2/3; cropped mono bands (32 or 16 KiB), legacy streaming fallback.
- PS: adaptive Flate (Level 3) or RLE, white-area cropping; max 65520-byte raster band + 4096-byte hash, then 32/16 KiB bands plus hash, or legacy Level 2 streaming. Existing delta seed reused for compressed output; oversized winning Flate streams are replayed.
- Dynamic allocations checked against free internal RAM and largest contiguous block, preserving 48 KiB at allocation time. This is a conservative reserve, not a guarantee of future heap availability.
- No JPEG encoder. No changes to RAW/LPR or CH375_FAST_BUS=3.

Выберите по очереди PCL XL, PCL 5, PostScript в настройках AirPrint / IPP. Используйте тот же файл, цветность и разрешение для каждого языка:

```cmd
python tools/airprint_pdf.py 192.168.246.33 test.pdf --color --dpi 600
```

Record / Запишите:
- `[IPP] Raster input=...` (bytes, job time);
- `[IPP] PCL XL ...`, `[IPP] PCL5 ...` or `[IPP] PS ...` (buffer is bytes allocated for bands, 0 indicates streaming);
- `[USB] Профиль`, physical print and visual quality.

Check monochrome and repeat a job after changing languages. Check supplies after printing. IPP completion is USB transfer completion, not physical completion.

Compile-time compatibility switches: `MOBILE_PRINT_XL_ADAPTIVE=0`, `MOBILE_PRINT_PS_FLATE=0` (Level 2), `MOBILE_PRINT_PS_BANDS=0`, `MOBILE_PRINT_PCL5_BANDS=0`. Set before including PwgRaster.h or via build flags.

Host tests (Python 3 + g++): `tests/other_roundtrip.py`, `tests/pclxl_roundtrip.py`, `tests/deflate_roundtrip.py`, `tests/c6_heap_fallback.py`. V0.2.21 IPP transfers were verified on hardware by WARMW00D; V0.2.22 changes only the Auto priority. V0.2.22 Auto selection was confirmed by WARMW00D. Full firmware build not independently reproduced in this workspace.

C6 features are frozen; future additions go to S3 only. / После проверки C6 — только исправление ошибок, новые функции только для S3.

## V0.2.21 hardware measurements / Результаты

| Language | Bytes | Job (USB completion) | Band buffer |
|---|---:|---:|---:|
| PCL 5 | 3223643 | 70.684 s | 0 |
| PCL XL | 5313142 | 89.160 s | 32768 |
| PostScript | 2574889 | 83.860 s | 69616 |

Same 600 dpi RGB URF input (3387049 bytes). RAW printing also succeeded after printer restart. Earlier first-packet USB stalls affected IPP and RAW and were cleared by restarting the printer; cause not verified. USB transport is unchanged.

For V0.2.22 select Auto and check the reported language before printing.
