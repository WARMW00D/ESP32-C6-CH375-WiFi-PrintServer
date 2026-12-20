# Windows IPP discovery test
Extract over the previous project. Source overlay only.
Windows probes POST /ipp/printer on TCP 631. The firmware now accepts that path and /ipp/printer/ for HTTP/1.0 and HTTP/1.1, alongside the existing /ipp/print. The canonical advertised URI remains /ipp/print; no additional logical printer.
Run: python tools/ipp_windows_smoke.py BOARD_IP
The test sends Get-Printer-Attributes only, without printing. Both valid paths must return HTTP 200 and IPP success; an unknown path remains 404.
SNMP behavior unchanged; unsupported OIDs return errors, not invented hardware information.
RU: Распаковать поверх предыдущей версии. Проверить установку по TCP/IP после прошивки. Автообнаружение Windows использует /ipp/printer; канонический /ipp/print сохранён. Компиляция и тест на плате ещё не выполнены.
