## V0.2.28 — 2026-12-22 (stable source release)

- Disable unconditional final USB Bulk OUT ZLP on RAW/LPR/IPP (CH375_PRINT_ZLP=0). A/B legacy mode available as CH375_PRINT_ZLP=1 in PrintFinishPolicy.h. Do not remove control transfer status packets or EWS diagnostics.
- Synchronous OUT already completes before return; print finalizer reports current USB success without extra packet. No new job replay. RAW/LPR failed USB jobs excluded from success counters; failed LPR data receive returns nonzero ACK and closes.
- V0.2.27 hardware test: first 600 dpi PCL5 page sent in 56.927 s, next job timed out on first packet (same ESP32 uptime). Startup RESET_ALL alone does not prevent issue. Retain startup reset while isolating finalization. Automatic PJL/USB supplies can be disabled via the existing UI for controlled tests. No changes to compression, bus timing, portal or S3.

- User reports normal printing on HP CP2025 after disabling final ZLP. This is a hardware confirmation of the tested configuration, not proof of universal compatibility; full RAW/LPR/SNMP/BLE and auto-polling regression tests remain unconfirmed.

## V0.2.27 — CH375 startup reset test

- Based on V0.2.25. Send RESET_ALL (0x05) after bus GPIO setup, wait 200 ms, verify CHECK_EXIST with 0x5A and 0xA5, drain at most four pending startup interrupts before enabling USB Host. Retry at limited interval only if startup reset not confirmed. No subsequent automatic controller reset during ordinary printing or polling.
- USB attach settle 100 ms, bus reset 30 ms, restore host delay 100 ms, descriptor settle 300 ms. No changes to fast bus timing, USB data transfer, raster encoders, RAW/LPR/IPP, BLE/SNMP or portal design.
- V0.2.26 SOFT_RESET/CLEAR_HALT acknowledged on CP2025 but did not recover printing. Reverted this test including manual route. Printer also did not print directly from PC without power cycle. Hypothesis: C6 warm restart triggers printer firmware state; not proven. Native startup/IPP tests passed, physical validation pending.

## V0.2.25 — 2026-12-22 (size test overlay)

- Replace PJL stream tokenization and repeated decimal conversions with compact implementations. Share count-only and emitting PackBits code. Preserve printer output.
- Pack the two static portal templates offline; reuse button styles in dynamic pages. Preserve both languages, routes, actions and overall design; keep destructive buttons visually distinct.
- Keep all features, partition scheme, USB timing and compiler settings unchanged. Native tests passed. User V0.2.25 build: flash 1,761,348 B, globals 107,264 B (240,308 B and 4,768 B smaller than V0.2.24). All three RGB 600 dpi encoders printed successfully after printer power cycle; 51.925 s PCL5, 70.538 s PCL XL, 60.677 s PS.

## V0.2.24 — 2026-12-22 (stable source release)

- Port direct cached raster feed, repeat expansion, monochrome conversion, count-only RLE and compact Flate optimizations from S3.
- Share Flate encoder specialization for measuring and replaying; skip release-only profiling operations. No feature or peripheral disabled.
- Keep C6 heap reserve, buffers, 300/600 dpi, Auto PCL 5 priority, CH375_FAST_BUS=3.
- Native equivalence and IPP framing tests passed. WARMW00D hardware bench on HP CP2025, 600 dpi RGB IPP: PCL5 70.684 → 50.869 s, PCL XL 89.160 → 70.222 s, PS 83.860 → 56.242 s. Output sizes unchanged. Flash 2,002,032 → 2,001,656 B; globals 112,048 → 112,032 B. Physical page completion is not tracked; RAW/LPR, SNMP and BLE were not separately re-tested on V0.2.24.

## V0.2.23 — automatic PJL capabilities and SNMP discovery

- Cached memory, trays, printer languages, page count and supplies in SNMP; automatic PJL queries when idle.

## V0.2.22 — 2026-12-20 (stable source release)

- Auto prefers PCL 5 → PCL XL → PostScript according to IEEE 1284 declarations. User benchmarks on V0.2.21: PCL 5 70.7 s, PCL XL 89.2 s, PS 83.9 s (600 dpi color IPP, USB transfer completion).
- No changes to the encoders or USB transport. Keep CH375_FAST_BUS=3. Manual overrides remain available.
- Update bilingual labels and documentation, add version consistency check. Auto selection of PCL 5 confirmed on hardware by WARMW00D. Publish tested source; freeze C6 features. Future features target S3 only.

## V0.2.21 (final C6 encoder test)

- Port lossless PCL 5, PCL XL and PostScript optimizations. No JPEG.
- Bound on-demand image-band allocations, preserve a 48 KiB heap reserve, fall back to smaller bands or the legacy streaming encoder.
- Keep PCL XL → PCL 5 → PostScript Auto priority and CH375_FAST_BUS=3. RAW/LPR transport unchanged.
- Add native pixel round-trip and simulated allocation-failure tests. C6 feature freeze after physical validation; future features target S3.

## V0.2.17

- Update Windows setup guidance in both portal languages: SNMP enabled, public community, device index 1, model-appropriate driver. Refresh dashboard previews and README instructions. No printing or USB transport changes.

## V0.2.16

- Promote the hardware-tested HP SSP-first manual supplies path to production. All four toner percentages and page estimates were received in about 0.53 s even with a truncated XML trailer; retain the partial flag and per-field cache freshness.
- Keep CH375_FAST_BUS=3 by default; keep verbose EWS packet and reply logging optional via PRINTSERVER_DEBUG.
- Require two consecutive TEST_CONNECT disconnect indications before resetting printer state; GET_PORT_STATUS failure remains unknown, not a disconnect. This change is host-tested only.
- Canon IVEC remains unverified on physical Canon hardware. Printing encoders are unchanged.

## V0.2.15 (test)

- HP EWS: prefer HPLIP LF info_ssp.xml; parse direct cartridge blocks from SuppliesStatusPage. Fall back to Device Status when no valid values were returned. Short idle after all eight CMYK fields. Keep partial XML flag and mark complete readings separately.
- Replace unsupported Range probe with direct Device Status LF comparison.

## V0.2.14 (test)

- HP EWS: HPLIP-compatible request, explicit SSP/CRLF and HTTP Range probes, per-field in-memory cache with freshness and age. No automatic range merging.

## V0.2.13 (test)

- HP EWS: standard CRLF request and Connection: close, legacy request A/B option, bounded ZLP backoff, reply boundary diagnostics.

## V0.2.12

- Default to hardware-tested CH375_FAST_BUS=3, with faster read/write strobes and command-specific response waits. Modes 0–2 remain available.
- Reported color PDF transfer: 70.23 s versus 73.82 s in mode 2; CH375 write time: 332 versus 358 µs/packet. Three supplies reads returned all four levels in 393–394 ms.
- Add host GPIO transport tests and benchmark instructions.

## V0.2.11

- USB supplies diagnostics (HP EWS / Canon IVEC), CMYK bars, portal language integration and bounded idle wait. CH375B/Canon hardware verification pending.

## V0.2.10 (test)

- Localize AirPrint and supplies pages using the dashboard language; CMYK cartridge progress colors.

## V0.2.9 (test)

- Recover complete HP cartridge records from truncated USB EWS responses; display estimated pages remaining.

## V0.2.8 (test)

- Manual supplies diagnostics, full USB configuration descriptor, independent HP EWS endpoints, Canon IVEC back-channel parsing. No background supplies polling. Hardware verification pending.

## V0.2.7

- Streaming PCL 5 / PCL XL / PostScript backends for IPP and AirPrint, Auto in priority order, manual override for any printer. RAW/LPR unchanged. Host tests passed; C6 device built and all three IPP color encoders physically verified at 600 dpi by WARMW00D.

## V0.2.6

- Passive IEEE 1284 printer language detection, portal and API diagnostics. Existing printing paths unchanged.

## V0.2.5
- Promote tested AirPrint/IPP, USB identity, SNMP discovery and adaptive RGB compression to main.
- CH375_FAST_BUS=2 by default; keep 0/1 compatibility modes.
- PRINTSERVER_DEBUG=0 by default; opt-in full trace.
- English test PDF and Windows IPP / manual compatible manufacturer driver RAW setup in both READMEs.
- Earlier C6 test builds hardware-tested by WARMW00D; release-specific target build pending.

## V0.2.4 (experimental)
- Advertise real IEEE1284 model as IPP DNS-SD instance; keep hostname.
- Expand SNMP system and RAW channel OIDs, support GETBULK and query trace.
- Native Windows driver selection pending real network testing.

## V0.2.3 (experimental)
- USB device ID, read-only SNMP discovery and IPP identity.
- Buffered IPP socket reads, identical RGB row fast path and profiling.
- Opt-in CH375_FAST_BUS=2 burst writing; proven mode 1 default.
- Source/host validation only; device and Windows testing pending.

## V0.2.2 (experimental)
- Enable CH375_FAST_BUS by default; retain existing bus timing.
- Adaptive PCL Mode 2/3 color raster and USB/IPP transfer statistics.
- Host regression and color raster byte comparison passed; target compilation and physical test pending.

# V0.2.1 (experimental)

- Replace automatic PJL bulk queries with USB Printer Class GET_PORT_STATUS via CH375 EP0; manual PJL diagnostic in portal.
- Physical testing pending.

# V0.2.0 (experimental)

- Port AirPrint from S3: URF W8/SRGB24, Bonjour universal subtype, PCL5 RGB/mono, profile settings, PDF-to-URF PC test tool.
- Avoid deleting absent mDNS service on startup. CP2025 PJL 10003/10023 are normal working states.
- Shared host tests passed; CH375 firmware build and hardware tests pending. No BLE.

# V0.1.12

Fixes:
- @PJL INFO ID probe: longer answer window (6 s total, 1 s per USB read) — HP CP2025 answers INFO ID slowly, and a too-eager read left the reply in the printer buffer, where the next STATUS poll picked it up.
- STATUS polling now silently skips a non-STATUS reply (a leftover from another PJL query) instead of flashing a phantom "problem" state for one cycle. Same fix in the ESP32-S3 sketch.

# V0.1.11

Fixes:
- Printers without a USB Product string (e.g. HP CP2025, iProduct=0) now get their model name from @PJL INFO ID (up to 3 attempts after enumeration, only while the model field is empty).
- Dashboard: the printer card now shows the serial number row (the /api/status field existed, the row did not).

# V0.1.10

Fixes:
- String descriptor reads now negotiate the language ID with the device (string descriptor 0 first, en-US preferred, otherwise the first supported LANGID) before requesting Manufacturer/Product/Serial. Localized firmwares (e.g. Russian HP CP2025, PJL DISPLAY="ГОТОВ") may not offer en-US and legitimately STALL a request with an unsupported LANGID — this made V0.1.9 fall back to the VID/PID table on hardware.
- One-line [USB] log after enumeration: LANGID and the three device strings, so string-read problems are visible in the Serial log instead of showing up as an empty model in the portal.

# V0.1.9

Fixes:
- Printer identification now works for any USB printer, not just the HP P2015: Manufacturer/Product/SerialNumber string descriptors are read via a manual control transfer (SETUP token, IN data stage, zero-length status OUT) — the same GET_DESCRIPTOR(STRING) request a full USB host stack issues. The CH375 GET_DESCR command only supports device (1) and configuration (2) descriptors, so the old code fell back to a hardcoded VID/PID table that knew only the HP P2015, and other printers (e.g. HP CP2025, which prints fine) showed up unidentified in the portal.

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
