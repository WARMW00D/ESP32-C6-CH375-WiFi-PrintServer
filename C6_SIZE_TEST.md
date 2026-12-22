# V0.2.25 — size test / тест уменьшения прошивки

Распаковать с заменой поверх проверенной V0.2.24. Это overlay, а не полная копия репозитория: старые картинки и документы не удалять.

- Убран тяжёлый std::istringstream из PJL. Сохранены токены, лимит 2048 и ASCII whitespace.
- Общие преобразования целых чисел в десятичные строки; скорость RAW рассчитывается в десятых долях КиБ/с без float.
- У PackBits общий код подсчёта и вывода. Диагностический A/B переключатель MOBILE_PRINT_COMPACT_PACKBITS=0 возвращает отдельные инстанциации, не отключая сжатие.
- Два статических HTML-шаблона упаковываются при подготовке исходников (не при Arduino build). Суммарно 24575 → 12207 байт данных; экономия 12368 B относительно новых неупакованных шаблонов, до учёта декодера и прочего кода. HTTP выдаёт исходный HTML, не требует gzip или новой Arduino-библиотеки. Временно выделяется буфер одной страницы, освобождается сразу после отправки.
- Внешний вид, содержание, RU/EN, все маршруты и действия сохранены. Обычные кнопки приведены к единому синему стилю; кнопки сброса и переключения языка оставлены красными. CSS четырёх динамических страниц объединён.
- Никаких изменений в функциях печати, SNMP, PJL, BLE, CH375_FAST_BUS=3, RAM reserve, компиляторе или схеме разделов. S3 не меняется.

## Сборка / build

Собрать тем же профилем Arduino IDE, что и V0.2.24 (No FS / no_ota), с теми же версиями ядра и библиотек. V0.2.24: flash 2,001,656 / 2,031,616 B; globals 112,032 B. Фактический результат V0.2.25 неизвестен до сборки на RISC-V.

Для анализа размера включить verbose compilation в Arduino IDE. Сохранить соответствующие .elf, .map и лог. В PowerShell из папки проекта:
```powershell
powershell -ExecutionPolicy Bypass -File tools/build_audit.ps1
```
При нескольких Arduino toolchains передать -ToolDir (точный bin из лога), -Elf и -Map. Инструмент только читает ELF; не меняет параметры сборки. Оценивать -Os/-Oz и LTO отдельными сборками, не изменять глобальные platform.txt или sdkconfig без сравнения. Использование ROM-функций проверяется по карте линковки, без жёстких адресов и зависимости от недокументированного ABI. Никаких изменений флагов в этой версии.

## Проверка на принтере / hardware regression

Сохранить размер из Arduino IDE, проверить портал RU/EN, Wi-Fi, пароль, AirPrint, расходники, возможности принтера, Smart Home. Для каждого языка PCL5, PCL XL, PS:
```
python tools/airprint_pdf.py BOARD_IP test.pdf --color --dpi 600
```
Контрольный результат 0.2.24: 3,223,643 / 5,313,142 / 2,574,889 B соответственно. Проверить обычную RAW/LPR, SNMP и BLE. Замер времени относится к передаче USB, не выходу листа.

## Изменение портала / regenerating static templates

Редактировать portal/dashboard.html, portal/wifi.html, сохранить UTF-8. После правок или изменения FirmwareVersion.h:
```
python tools/pack_portal.py
python tools/pack_portal.py --check
```
PortalAssets.h хранится в проекте, Python во время компиляции Arduino не нужен. Native checks from the sketch root:
```
g++ -std=c++17 -I. tests/portal_packed_native.cpp -o portal_test
./portal_test
g++ -std=c++17 -I. tests/compact_native.cpp -o compact_test
./compact_test
python tests/stream_accel_roundtrip.py
```
Native x86 tests: 12 exact output comparisons against 0.2.24, all three encoders at 300 and 600 dpi, PWG/URF; stream regression, IPP framing/cancel, PJL tokenization, integer formatting, asset decoding. The target Arduino build and physical portal/printing still need verification.

Host compiler experiment (GCC 14.2, identical final raster harness, x86-64; text section only): -Os 26762 B; -Oz 26364 B; -Os -flto 26028 B. These are PC measurements, not firmware predictions; no toolchain flags were changed. Playwright browser executable unavailable in this environment; portal template reconstruction was tested byte-for-byte, not a physical or rendered UI test.

## Результат на C6 — 2026-12-22
Сборка V0.2.25: 1 761 348 / 2 031 616 Б flash (86%), 107 264 Б глобальных переменных. Относительно V0.2.24: минус 240 308 Б flash и 4 768 Б глобальных переменных. IPP 600 dpi RGB: PCL5 51.925 с, PCL XL 70.538 с, PostScript 60.677 с; объёмы выходных данных совпадают с V0.2.24. Пользователь отметил небольшое ускорение компиляции; стиль кнопок принят. Замеры не относятся к финальной сборке V0.2.28.
