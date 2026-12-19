# HP EWS — C6 / CH375B V0.2.16 diagnostics

The default manual Refresh now uses info_ssp.xml with HPLIP LF-only
HTTP/1.0 and User-Agent:hplip. SSP cartridge blocks are direct children
of SuppliesStatusPage; all fully received numeric fields are parsed even
when the XML trailer is truncated. If no valid numbers are returned,
the older Device Status LF request is tried. Existing ZLP backoff is
unchanged; after all eight CMYK values arrive, wait only 300 ms without
payload. The partial flag remains true when the XML trailer is missing,
but the portal reports that all CMYK readings were received.

Manual diagnostics retain SSP, Device Status LF and CRLF for comparison.
Range was ignored by the tested printer (HTTP 200 rather than 206); its
probe has been removed. No fragments of dynamic XML are merged.
Per-field RAM cache, USB generation invalidation, print functionality
and mode CH375_FAST_BUS=3 are unchanged. S3 is not changed.

## Проверка
1. Прошить C6 и открыть «Расходные материалы».
2. Нажать «Обновить» 2–3 раза. Проверить четыре процента и четыре
   оценки страниц; ожидается около 0,5 с вместо 5 с, если все поля
   получены сразу.
3. Напечатать документ; после выхода листа повторить опрос.
4. При необходимости включить PRINTSERVER_DEBUG=1 и сохранить строки [Supplies], включая EWS IN и percent/pages.
   Ожидается percent=4, pages=4, stop=all CMYK fields; idle либо XML end.
5. Если нужно сравнение, открыть «Диагностика EWS» и проверить
   Device Status (LF) и CRLF. Они не меняют кэш.

CLI:
  python tools/supply_smoke.py 192.168.246.33
  python tools/supply_smoke.py 192.168.246.33 --probe device

V0.2.15 проверена на CH375B: SSP возвращал 3584 байта, все четыре
процента и оценки страниц за 524–531 мс даже после обновления прошивки
принтера до 20140702. В V0.2.16 подробный лог выключен по умолчанию;
новая защита от одиночного сбоя TEST_CONNECT проверена программно.
