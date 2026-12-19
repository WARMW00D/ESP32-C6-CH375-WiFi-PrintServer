# USB supplies diagnostics / Диагностика расходников

1. Compile/upload the whole sketch (all adjacent headers); use the existing board settings.
2. Connect printer. Check serial output for all USB interfaces; look for class FF/01/01 (HP EWS) with Bulk OUT and Bulk IN, or printer class 07/01/02 (Canon IVEC in IEEE1284 CMD).
3. Open http://BOARD_IP/supplies, click Refresh once while idle. Save raw reply, interface list and Serial output. Or run `python tools/supply_smoke.py BOARD_IP` (add `--auth` for portal authentication).
4. Verify displayed levels against printer display / actual supplies status. Unknown/unsupported = unknown, never assume 0%. Try refresh again and then a regular print job.
5. The preferred manual HP request is HTTP GET /hp/device/info_ssp.xml (fallback: info_device_status.xml when no valid numbers arrive) via separate USB interface; do not send HTTP to the printing endpoint. Canon: read its unsolicited IVEC GetStatusResponse via printer Bulk IN, with no BJL/PJL commands. No background polling; do not probe during a print job. If timeout or no data, report the raw response and interface list.

This is a test of cartridge status only. PCL5/PCL XL/PS print encoders and RAW/LPR remain unchanged. No Canon BJL raster encoder, automatic supplies polling, OLED/IPP/SNMP cartridge reporting yet. Canon protocol reference: [ngxson/esp32-usb-to-airprint](https://github.com/ngxson/esp32-usb-to-airprint) (MIT), src/usb_printer.c and components/printers/canon_pixma.c. HP protocol reference: [HPLIP](https://github.com/deepin-community/hplip) base/status.py, base/device.py and io/hpmud/musb.c. Implementation is independently written; no driver source copied.

Host test: `g++ -std=c++11 -Wall -Wextra tests/test_supply.cpp -o /tmp/test_supply && /tmp/test_supply`. Canon hardware is unavailable. The new production source has not been independently compiled for Arduino.

## По-русски

Откройте портал → «Расходники», нажмите «Обновить». Ничего печатать не надо.
Пришлите список USB-интерфейсов, результат запроса, сырой ответ и сравнение с показаниями самого принтера. Если ответ отсутствует, проверим альтернативный механизм. Не запускайте опрос во время печати. По завершении проверьте, что обычная печать сохранилась.

HP EWS: complete individual cartridge fields are retained even if the HTTP header or XML trailer is truncated. Partial replies are labeled; PagesRemaining is a printer-side estimate, not guaranteed page yield.

Production source: CH375B EWS was tested in V0.2.15 on an HP USB printer with firmware 20081216 and 20140702. SSP delivered all eight CMYK fields despite a truncated XML trailer; on 20140702 the request took 524–531 ms. The 300 ms idle wait applies only after all eight values are available. Detailed EWS logs require PRINTSERVER_DEBUG=1; raw replies and manual probes remain in the portal. Canon IVEC remains hardware-unverified.
