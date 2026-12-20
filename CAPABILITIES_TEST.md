# Printer capabilities / Возможности принтера — V0.2.23

1. Flash the C6 sketch. Wait until USB enumeration and GET_PORT_STATUS report ready.
2. Open `http://<server>/capabilities` (also linked from Dashboard and AirPrint / IPP).
3. Wait until the physical printer finishes all pages. Start with INFO ID, CONFIG, MEMORY, PAGECOUNT, STATUS, individually. VARIABLES and USTATUS are optional (long replies).
4. Save the raw replies via RAW buttons, or copy text and serial logs. Repeat with another compatible bidirectional PJL device. Results are not hard-coded for particular printer models.
5. Refresh supplies manually on /supplies; check ordinary printing afterwards. If a query times out, stop issuing queries, check ordinary printing and reconnect the printer if needed.
6. Reconnect a different printer; previous device's results are invalidated.

RU: Прошейте C6; дождитесь готовности USB. В меню «Возможности принтера» опрашивайте по одной команде, после окончания физической печати. Начните с ID, CONFIG, MEMORY, PAGECOUNT, STATUS. Пришлите ответы RAW/Serial. VARIABLES и USTATUS необязательны. При таймауте не продолжайте опросы, сначала проверьте печать. Обновите расходники в их меню. Повторите с другим принтером. Не меняет настройки принтера; может разбудить его.

Only fixed read-only INFO commands are permitted, for devices declaring PJL with Bulk IN. Replies are bounded to 4096 bytes/category; only matched FF-terminated PAGECOUNT is accepted for SNMP. Partial responses are retained for diagnosis. SNMP reads cached data only:
- .1.3.6.1.2.1.25.2.2.0: declared IEEE1284 MEM in KiB
- .1.3.6.1.2.1.43.15.1.1: PCL, PCL XL, PS as declared (no invented revisions)
- .1.3.6.1.2.1.43.10.2.1.4.1.1: verified PJL page counter
- .1.3.6.1.2.1.43.11.1.1: known supplies as percent, and .43.12.1.1 color labels.
- Unknown trays, media paths, vendor OIDs and resource details are not invented. CONFIG is parsed for tray names, memory, paper and language lists. Automatic deferred page count / compatible supplies queries on relevant SNMP requests.
- Supply values use the fresh cache; relevant SNMP requests may schedule a bounded deferred USB refresh.

Native C++ test: `g++ -std=c++17 -I . tests/capabilities_native.cpp -o capabilities_test && ./capabilities_test`.
Full Arduino build and physical validation of this C6 port are pending.

## Automatic discovery

- Default enabled; switch off via /capabilities. Initial PJL reads start at least 5 seconds after USB attach, one category per main loop. A failed automatic PJL query stops the sequence; manual remains available.
- SNMP GET/GETNEXT for standard marker/supply groups can schedule a refresh outside the response handler. Page count interval 60 seconds, supplies 5 minutes. Known values served from cache. After queued printing, wait 10 seconds before auto management; actual paper exit is not tracked.
- Resolution, paper and duplex are parsed for the portal; no invented per-tray dimensions, physical capacity, vendor OIDs or directional resolution. Auto duplex uses declared PJL capability, manual override preserved.
- Test: `python tools/snmp_capabilities_smoke.py 192.168.246.33 --repeat 2` after enumeration, then verify ordinary printing and repeat after hot swap.
- On CP2025: 2 input trays, 1 output, 22 formats, 600 dpi, no declared duplex. P2015d: 2 inputs, 1 output, 19 formats, 300/600/1200 dpi, declared duplex even if default OFF.
