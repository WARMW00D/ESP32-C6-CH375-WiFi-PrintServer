# CH375_FAST_BUS=3 — bench test (V0.2.12)

Mode 3 is the default in V0.2.12. Modes 0–2 remain available for compatibility.

Hardware test reported by WARMW00D: 70.23 s for the same color PDF versus
73.82 s with mode 2, 332 versus 358 µs per packet for CH375 writes, and
three supplies reads returning all four levels in 393–394 ms.

## Changes

- Direct GPIO register strobes and bit extraction for burst writes and reads.
- Minimum software waits (rounded up to CPU cycles): 250 ns data setup and
  RD/WR low, 800 ns between data strobes, 2 µs command turnaround.
- GET_STATUS and RD_USB_DATA first result: 5 µs instead of 30 µs.
- SET_ENDP6/7 after argument: 6 µs instead of 10 µs.
- Other command response waits, USB NAK handling and timeouts are unchanged.
- 64-byte CH375 hardware buffers and USB full-speed operation are unchanged.

The waits are based on CH375DS1 section 7. Hardware transfer and supplies reads have been tested on one printer.
Electrical timing and compatibility with other wiring and printer models
are not guaranteed.

## Test procedure

1. Build/upload in Arduino IDE with the same options as version 0.2.11.
2. Check serial startup: CH375_FAST_BUS=3, chip version, USB enumeration,
   IEEE1284 Device ID and GET_PORT_STATUS. Verify supplies refresh.
3. Print the same single-page test as before, with the same printer, Wi-Fi
   and resolution:
   ```bat
   python tools/airprint_pdf.py 192.168.246.33 test.pdf --color --dpi 600
   python tools/printer_language_smoke.py 192.168.246.33 --language pcl5 --physical
   ```
4. Compare total time and the final USB profile (write and USB wait µs/packet).
   Earlier mode 2 baseline: about 74–75 s for the color PDF and ~357–361 µs
   per packet for CH375 writes. Retest on a warmed-up printer.
5. Check the printed page for missing lines/color corruption and repeat.
6. If enumeration, supplies or printing fails, set CH375_FAST_BUS to 2
   in the sketch and rebuild. No other changes are needed.

For more detailed logs, set PRINTSERVER_DEBUG=1; keep it at 0 for timing
comparisons. The final USB profile is available with normal logs.

Host GPIO simulation: `python3 tests/test_ch375_bus.py` (g++ required).
This checks command/data order, complete and truncated reads, ZLP and mode
selection, not real hardware or electrical timing.
