# Smart Home / Умный дом — operation and testing

**Installation / Установка:** use ESP32-C6 source release V0.2.22. Arduino-ESP32 3.3.12 includes BLE support; use your existing board settings and a sufficiently large app partition. If flash/heap is insufficient, compile with `PRINTSERVER_BTHOME=0` in SmartHomeBle.h to disable BLE at build time.

**IPP:** open portal → Supplies → Refresh. Query:
    
    python tools/smart_home_smoke.py BOARD_IP --require-markers

**BLE:** on portal → Smart Home enable BTHome BLE, save. On Windows with Bluetooth:
    
    python -m pip install bleak
    python tools/smart_home_smoke.py --ble --seconds 60

Use `--address XX:XX:XX:XX:XX:XX` to filter a board after discovery. A Bluetooth adapter must support BLE scanning. No Home Assistant installation, pairing, printing or toner use is required. The script only reads IPP and broadcast packets. Refresh supplies manually before tests; remove paper to test the paper flag (if the printer reports it), then restore it. Unplug USB to test disconnected state. BLE uses unencrypted standard BTHome V2 service UUID FCD2; anyone within range can read it. Disable when not needed.

BTHome signed count objects (0x59), fixed order: Black, Cyan, Magenta, Yellow, combined Color. -1 = absent/unknown, not zero; rename those generic count entities in Home Assistant if desired. Generic boolean 0x0F = paper empty; problem 0x26; connectivity 0x19; running 0x27 = server transfer, NOT physical print completion. Paper/problem are omitted when USB status is unknown (check connectivity; a receiver may retain its previous values). The beacon uses the short name PS. Remaining page estimates stay in the supplies web API; no fabricated page counters. IPP publishes detected markers only; -2 = unknown; after first refresh indices stay stable during that boot. Marker type is unknown rather than guessing by manufacturer. For first HA setup refresh cartridges before adding IPP; reload integration after new cartridges/model or reboot if entities need rebuilding.

Settings are persistent. IPP supplies enabled by default, BLE and periodic USB refresh disabled. Optional USB refresh every 15–120 min can wake a printer, even when no server job is active. IPP/BLE reads never start USB polling. Stale/unknown values are not presented as zero; cached levels expire after 24 hours. C6 previous cached fields marked stale are exported as unknown.

## Проверка
1. Обновить расходники вручную; выполнить команду IPP с IP платы.
2. Включить BTHome в меню «Умный дом», установить bleak и запустить сканирование.
3. Сравнить значения с порталом; вынуть бумагу, затем вернуть; отключить USB. Необязательно печатать.
4. IPP и BLE не должны вызывать мигание зелёного индикатора сами по себе.
5. Если проверяешь печать, оставить BLE включённым и сравнить скорость с предыдущей версией. Running — статус передачи, не факт выхода листа.
6. Уровни -1 (BLE) / -2 (IPP) неизвестны. Для HP и Canon используются уже существующие USB-парсеры; новые протоколы не добавляют совместимость с неподдерживаемыми USB-принтерами.

Local verification / Проверка на ПК:
    
    python tools/smart_home_smoke.py --selftest
    g++ -std=c++17 -I. tests/smart_native.cpp -o smart_native
    ./smart_native

BLE telemetry was checked on S3 using a PC; the C6 BLE path and Home Assistant integration remain unverified on hardware. BLE may increase flash and internal RAM usage.
