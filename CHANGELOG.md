# V0.1.8

Fixes:
- ABORT_NAK after any timed-out CH375 transfer: the chip no longer stays busy retrying NAKs, so the next print job does not hit a busy chip.
- Portal password now also protects /wifi, /save and /scan; state-changing POSTs check Origin/Referer (CSRF).
- RAW and LPR drop a client that sends nothing for 60 s instead of blocking the main loop forever.
- Setup AP runs as AP+STA and retries the saved network every 2 minutes (never during a job), returning to it by itself.
- mDNS and SSDP are restarted after every WiFi reconnect.
- A printer that was switched off is detected via TEST_CONNECT.
- OLED text is Latin (the GFX font has no Cyrillic); in setup mode the OLED shows the AP password.
- OLED burn-in protection: the panel switches off after 5 minutes without any change on screen and turns back on when the content changes.
- JSON from /api/status and /scan is escaped; the dashboard escapes printer strings before innerHTML.
- Setup AP password is unique per board (last 8 hex digits of the MAC) instead of 12345678.

Speed:
- IPP raster is PCL-compressed (method 2, PackBits); white rows are skipped with Raster Y Offset and trailing white bytes are trimmed. Decoded image is bit-identical to V0.1.7 on the CUPS fixture and Ghostscript test pages; a text page is 4-6x smaller.
- PwgRaster buffers output in 1 KB blocks instead of two USB writes per row.
- IPP decodes and drains many rows per loop() pass (25 ms budget) and loop() does not sleep during an IPP job.
- WiFi modem sleep is off.
- PJL status is polled every 10 s instead of 2 s and read up to the trailing form feed.
- The WS2812 LED is only refreshed when its colour changes.

Diagnostics and cleanup:
- [USB] profile line after every job: time writing into the CH375 versus waiting for USB.
- Optional experimental register-based parallel bus, CH375_FAST_BUS (off by default).
- Removed duplicate ch375RdUsbData, empty ch375ResetChip and unused timeouts; no 30 us pause between data bytes of one reply.

# V0.1.7

- Publish V0.1.6 IPP/PWG Raster/PCL 5 code with 600 dpi default and P2015d duplex.
- Correct mDNS Duplex TXT to match IPP capabilities.
- Correct stale 300 dpi/simplex-only documentation and remove outdated binary instructions.
- Document hardware validation scope, limits and bug-fix-only maintenance.
- Credit OpenAI ChatGPT/Codex while retaining existing Claude attribution.
