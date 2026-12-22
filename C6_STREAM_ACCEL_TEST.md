# C6 V0.2.24 — measured performance and size audit

Распаковать с заменой файлов поверх V0.2.23 из репозитория WARMW00D/ESP32-C6-CH375-WiFi-PrintServer. Архив содержит весь скетч и его заголовки, обновлённые документы и тесты; прежние картинки, PDF и прочие документы остаются в рабочей копии. Не удалять существующие файлы.

## Изменения
- PCL5 / PCL XL / PS: прямое чтение литеральных блоков из существующего 4 КиБ входного буфера, быстрое разворачивание повторов, упаковка монохромных строк без временных буферов.
- PS: подсчёт PackBits без вывода; перенос экономного варианта Flate (без новой таблицы Хаффмана, без дополнительной RAM); один экземпляр Flate для подсчёта/вывода.
- PCL5: не копируем строку обратно в seed, если она идентична.
- Только при PRINTSERVER_DEBUG=1 собираются внутренние замеры RX и drain. SNMP callback сохранён: он не является чистой диагностикой.
- Не изменены CH375_FAST_BUS=3, RAM reserve, размеры USB/IP-буферов, BLE, SNMP, PJL, RAW/LPR, OLED, портал, приоритет PCL5, поддержка 300/600 dpi.
- S3 dual-core/PSRAM/1200 dpi и увеличение DMA-блоков не переносились. Отдельная библиотека StreamAccel не требуется.

## Проверка
Arduino IDE: сначала тот же профиль платы и схема разделов для сравнения размера с V0.2.23. Если места мало и OTA не используется, можно выбрать Huge APP (3 MB No OTA/1 MB SPIFFS), если доступно для выбранной платы. Смена схемы может затронуть сохранённые настройки при несовпадении разделов; предварительно сохранить конфигурацию. Не включать Erase All Flash без необходимости. Это увеличит раздел приложения, но не уменьшит код.

Для каждого PCL 5, PCL XL, PostScript:
```
python tools/airprint_pdf.py 192.168.246.33 test.pdf --color --dpi 600
python tools/airprint_pdf.py 192.168.246.33 test.pdf --dpi 600
```
Сравнить время, выходные байты, визуально качество; проверить RAW/LPR, SNMP и BLE. Для A/B использовать исходники V0.2.23. Флаг MOBILE_PRINT_STREAM_ACCEL=0 возвращает прежние растровые алгоритмы для диагностики, но не отменяет объединение Flate и удаление ненужных отладочных замеров.

Host A/B: `python tests/stream_accel_roundtrip.py` (g++, Python, ASan/UBSan). Проверка IPP: `g++ -std=c++17 -O2 -I. -Itests/shim tests/ipp_stream_native.cpp -o ipp_stream_native`; запуск с URF/PWG fixture, dpi, MIME. Пример генерации: `PYTHONPATH=tests python -c "from pclxl_roundtrip import fixture; from pathlib import Path; fixture(Path('test.urf'),600,True,False,'urf',stress=True)"`; `./ipp_stream_native test.urf 600 image/urf`.

## Анализ размера
На ПК (x86-64, GCC -Os, идентичный IPP harness) text: 74522 -> 74208 bytes; bss: 55960 -> 55928 bytes. Это только ориентир, не размер ESP32-C6. Для фактического анализа нужен .map + .elf и полный verbose compile log Arduino IDE, от той же схемы разделов и версии Arduino core. В PowerShell:
```powershell
Get-ChildItem "$env:LOCALAPPDATA\Temp\arduino\sketches" -Recurse -File -Include *.elf,*.map |
  Sort-Object LastWriteTime -Descending |
  Select-Object -First 8 FullName,Length
```
Если путь другой — взять его из verbose compile log. Нужны оба файла одной сборки. Не нужно удалять библиотеки вручную: -ffunction-sections/-fdata-sections/--gc-sections удаляют обычный невостребованный код при линковке, но косвенно достижимые символы (виртуальные методы, callback, глобальные конструкторы) могут оставаться. Карта показывает, кто затребовал каждый архивный объект. Отдельно проверим длительную компиляцию — лог поможет увидеть, компилируется ли core или библиотеки повторно.

## Hardware results — 2026-12-22

HP CP2025, same one-page color 600 dpi URF (3,387,049 B); measurements end at USB transfer completion, not physical sheet exit.

| Language | Previous (s) | V0.2.24 (s) | Output bytes, unchanged |
|---|---:|---:|---:|
| PCL 5 | 70.684 | 50.869 | 3,223,643 |
| PCL XL | 89.160 | 70.222 | 5,313,142 |
| PostScript | 83.860 | 56.242 | 2,574,889 |

Arduino build reported by WARMW00D: 2,001,656 / 2,031,616 B flash (−376 B), 112,032 B global RAM (−16 B). All three IPP transfers returned successful-ok. Separate RAW/LPR, BLE and SNMP regression tests on this version have not been reported. No prebuilt binary shipped.

