# USB supplies diagnostics / Диагностика расходников

1. Compile/upload the whole sketch (all adjacent headers); use the existing board settings.
2. Connect printer. Check serial output for all USB interfaces; look for class FF/01/01 (HP EWS) with Bulk OUT and Bulk IN, or printer class 07/01/02 (Canon IVEC in IEEE1284 CMD).
3. Open http://BOARD_IP/supplies, click Refresh once while idle. Save raw reply, interface list and Serial output. Or run `python tools/supply_smoke.py BOARD_IP` (add `--auth` for portal authentication).
4. Verify displayed levels against printer display / actual supplies status. Unknown/unsupported = unknown, never assume 0%. Try refresh again and then a regular print job.
5. The manual HP request is HTTP GET /hp/device/info_device_status.xml via separate USB interface; do not send HTTP to the printing endpoint. Canon: read its unsolicited IVEC GetStatusResponse via printer Bulk IN, with no BJL/PJL commands. No background polling; do not probe during a print job. If timeout or no data, report the raw response and interface list.

This is a test of cartridge status only. PCL5/PCL XL/PS print encoders and RAW/LPR remain unchanged. No Canon BJL raster encoder, automatic supplies polling, OLED/IPP/SNMP cartridge reporting yet. Canon protocol reference: [ngxson/esp32-usb-to-airprint](https://github.com/ngxson/esp32-usb-to-airprint) (MIT), src/usb_printer.c and components/printers/canon_pixma.c. HP protocol reference: [HPLIP](https://github.com/deepin-community/hplip) base/status.py, base/device.py and io/hpmud/musb.c. Implementation is independently written; no driver source copied.

Host test: `g++ -std=c++11 -Wall -Wextra tests/test_supply.cpp -o /tmp/test_supply && /tmp/test_supply`. Hardware and target Arduino compilation pending. Canon hardware is unavailable.

## По-русски

Откройте портал → «Расходники», нажмите «Обновить». Ничего печатать не надо.
Пришлите список USB-интерфейсов, результат запроса, сырой ответ и сравнение с показаниями самого принтера. Если ответ отсутствует, проверим альтернативный механизм. Не запускайте опрос во время печати. По завершении проверьте, что обычная печать сохранилась.

HP EWS: complete individual cartridge fields are retained even if the HTTP header or XML trailer is truncated. Partial replies are labeled; PagesRemaining is a printer-side estimate, not guaranteed page yield.

Production source: S3 EWS tested on a physical HP printer in v1.3.12 (all four levels; XML trailer missing). Current release uses a shortened 300 ms idle wait only after all four CMYK percentages and page estimates are present. CH375B uses 64-byte USB packet transfers; its supplies path and Canon IVEC remain hardware-unverified.
