# ESP32-C6-CH375-PrintServer

See [C6_LOSSLESS_TEST.md](C6_LOSSLESS_TEST.md) for the final C6 lossless test, memory limits and fallback. Future feature development targets ESP32-S3 only.

## Version — V0.2.28

**Stable source release:** disable unconditional final USB Bulk OUT ZLP for IPP, RAW and LPR (CH375_PRINT_ZLP=0). WARMW00D reports normal printing on HP CP2025 after this change. The optional legacy value 1 is available for compatibility testing. Control-transfer and EWS behavior is unchanged. [Details](C6_NO_ZLP_TEST.md).

**CH375 startup:** RESET_ALL before enumeration and conservative attach/reset delays retained from V0.2.27. Startup reset alone did not resolve the second-job hang; the unsuccessful V0.2.26 Printer Class SOFT_RESET experiment is not included. [Details](C6_CH375_STARTUP_TEST.md).

**Firmware size:** compact PJL parser, numeric formatting, shared RLE, packed bilingual portal templates and unified regular buttons. All features retained. User build V0.2.25: flash 1,761,348 B (86% of 2,031,616 B), globals 107,264 B; 240,308 B less flash than V0.2.24. All three 600 dpi RGB encoders tested on V0.2.25. Final V0.2.28 size and full peripheral regression tests not independently verified. [Size audit](C6_SIZE_TEST.md).

**Previous stable source release:** V0.2.24 ports memory-neutral S3 raster improvements, removes release-only profiling work, and shares the Flate encoder. [Benchmarks](C6_STREAM_ACCEL_TEST.md).

SNMP discovery: PJL capabilities are queried 5 seconds after USB attach; cached memory, trays, languages, page count and available supplies are exposed to Windows. Disable automatic queries in Printer capabilities. Unknown values are not fabricated. New CH375B implementation is not yet hardware-validated. [PJL/SNMP](CAPABILITIES_TEST.md).

PCL 5 is preferred in Auto because it was faster and required no extra RGB band buffer on the tested C6 configuration. Other supported languages remain available.

See [SMART_HOME_TEST.md](SMART_HOME_TEST.md). IPP exposes cached supplies and status; BTHome v2 and USB automatic refresh are opt-in in Smart Home.


**HP supplies:** manual EWS reads via CH375B are hardware-tested. SSP is preferred, with Device Status fallback and stale-field labels. [Diagnostics](EWS_TEST.md).

> **Quiet diagnostics:** USB GET_PORT_STATUS; separate automatic PJL capabilities queries can be disabled. Manual PJL available in AirPrint/IPP settings. [Test instructions](AIRPRINT_TEST.md).

🇬🇧 English | [🇷🇺 Русский](README_ru.md)

## Status — V0.2.28

[Mode 3 benchmark and compatibility checks](FAST_BUS_TEST.md).

Color and monochrome IPP/AirPrint raster printing on a USB printer, quiet status, and Windows IPP printing have been tested by WARMW00D on earlier test builds. Adaptive lossless PCL Mode 2/3, real USB identity and fast CH375 parallel burst writing are included. V0.2.21 successfully transferred 600 dpi color IPP jobs in all three languages and RAW jobs; V0.2.22 Auto selection of PCL 5 was confirmed. V0.2.24 was built and tested by WARMW00D on a C6 + CH375B with HP CP2025: all three 600 dpi RGB IPP jobs completed USB transfer; flash 2,001,656 B, global variables 112,032 B. RAW/LPR, BLE and SNMP were not separately re-tested on this release. No prebuilt binary. [Benchmark results](C6_LOSSLESS_TEST.md). Future features target S3 only. [PC testing instructions](AIRPRINT_TEST.md).

### Limitations

- ESP32-C6 requires an external CH375B; its USB Serial/JTAG peripheral is not a printer USB Host. CH375 uses full-speed USB and 64-byte endpoint buffers; throughput depends on the bus, firmware and printer.
- RAW/LPR forward the vendor driver's bytes unchanged. Other vendors depend on USB Printer Class compatibility and drivers capable of sending jobs through a network port.
- IPP converts PWG Raster/URF into PCL 5, PCL XL or PostScript (Level 3 for Flate; Level 2 compatibility option): A4, mono/RGB, 300/600 dpi, one copy, one active job. No native PDF interpreter.
- CAPT and other proprietary host-based protocols are not converted; operation through a plain RAW/LPR bridge is not guaranteed.
- AirPrint/URF is supported (not Apple-certified); Windows IPP automatic setup is tested; automatic OEM driver selection, WSD and Bluetooth printing are not guaranteed/implemented. ESP32-C6 supports BLE but not Classic Bluetooth/SPP.
- No large-job spooling or full print queue. RAW/LPR block the main loop during transfer; cancellation cannot retract pages already sent.
- IPP completion means USB transfer completion, not confirmed physical output. PJL status requires a compatible printer.
- RAW/LPR/IPP ports are not protected by the web portal password; use a trusted LAN.
- This release contains sources. Old binaries are excluded; build the current sources in Arduino IDE.


Turn a plain USB printer into a WiFi network printer using an ESP32-C6
Super Mini paired with a **CH375B** external USB Host controller chip —
no Raspberry Pi, no dedicated PC required.

The ESP32-C6 has no native USB Host peripheral, so this project drives
the printer through a CH375B chip talking to the ESP32-C6 over a fast
**8-bit parallel bus** (not the much slower UART/serial mode CH375B also
supports). The board exposes the printer on your local network as a
standard **Raw/JetDirect (port 9100)** and **LPR/LPD (port 515)** printer
— the same protocols real network printers and print servers use. Any
computer on the network (Windows, macOS, Linux) can add it as a normal
TCP/IP printer, install the manufacturer's driver, and print to it
wirelessly.

Built and tested against, for example, an **HP LaserJet P2015**, but
should work with any printer exposing a standard bidirectional USB
Printer Class (07/01) interface.

## Apple AirPrint (iPhone, iPad and Mac)

The ESP32 exposes a driverless IPP print endpoint with Bonjour (mDNS) discovery and the AirPrint URF raster format. It advertises `_ipp._tcp` with the `_universal` subtype when AirPrint is enabled. The USB printer does not need its own Wi-Fi or AirPrint implementation.

**Setup**

1. Connect the USB printer to the print server and connect the Apple device to the same Wi-Fi/LAN.
2. Open the print server web portal → **AirPrint / IPP** (`http://BOARD_IP/airprint`).
3. Enable **AirPrint (URF / Bonjour)**. Set **Output language → Auto** or choose PCL 5, PCL XL, or PostScript supported by your printer. Set color and duplex according to the actual printer, then save.
4. On iPhone/iPad, open a document or photo, choose **Share → Print → Printer**, then select the detected printer model. On macOS, use **System Settings → Printers & Scanners → Add Printer** and select AirPrint if offered. No printer-specific driver is required for the AirPrint path.

The endpoint is `ipp://BOARD_IP:631/ipp/print`. Input formats are `image/urf` (when enabled) and `image/pwg-raster`. The client renders the document; the ESP32 streams PCL 5, PCL XL (PCL 6) or PostScript (Level 2+) to the USB printer. A4 300/600 dpi, monochrome and RGB color are available subject to the selected printer capabilities. No native PDF/JPEG interpreter, Apple certification, or universal compatibility is claimed.

**Verification without an iPhone:** from the sketch directory, substitute the board IP:

```powershell
python -m pip install zeroconf pymupdf
python tools/airprint_smoke.py --discover
python tools/airprint_smoke.py BOARD_IP
python tools/airprint_pdf.py BOARD_IP test.pdf --color --dpi 600
```

The URF protocol, Bonjour discovery, monochrome/color output and streaming were tested using PC scripts and a physical USB printer on earlier test builds. Apple iOS/iPadOS/macOS printing itself has **not yet been verified on Apple hardware**. See [AIRPRINT_TEST.md](AIRPRINT_TEST.md) for troubleshooting and detailed limitations.

## Android printing (IPP)

The new endpoint `ipp://BOARD_IP:631/ipp/print` accepts **PWG Raster** and
converts scanlines into PCL 5, PCL XL or PostScript according to the USB command set or manual setting. It advertises
`_ipp._tcp` via mDNS. Printing via Android Default Print Service and HP Print Service Plugin
has been verified; no Mopria or IPP Everywhere certification is claimed.

Current scope: **A4 portrait, 600 dpi default (300 supported), monochrome or RGB, simplex or supported duplex, one copy, one active job**,
including multi-page documents. Supported PWG types are `black_1`,
`sgray_1`, `sgray_8` and `srgb_8` (color profile), with ordered dithering for gray and 6.35 mm margins.

Connect the phone to the same Wi-Fi network or the ESP32 access point,
enable Android Default Print Service or Mopria, and select the detected USB printer model.
Add the board's IP manually if discovery fails. Start with
[test.pdf](test.pdf); see [LOCAL_TEST_en.md](LOCAL_TEST_en.md).

IPP owns USB while a job is active, preventing RAW/LPR/PJL interleaving.
IPP status/cancel sockets are serviced between raster rows. Existing RAW/LPR
handlers still block the main loop during their jobs; individual USB row
writes and the final flush can wait for the printer.

**AirPrint is supported (not Apple-certified); Bluetooth printing and native PDF/JPEG input are not implemented.** BLE is for telemetry only. The Android print service must rasterize PDFs. Cancellation
cannot retract pages already sent or printed. A completed IPP job means the
USB transfer succeeded, not that physical paper output was confirmed.
The portal password does not protect port 631.

## Supplies diagnostics

**USB supplies status:** HP EWS XML returned all four toner percentages and page estimates on a physical USB printer using CH375B (test V0.2.15: about 0.53 s). Canon PIXMA IVEC parser support is unverified on hardware; no Canon BJL/CAPT converter is included. The portal uses its selected UI language and color-coded bars; estimated remaining pages are shown when reported by the printer. Complete CMYK readings are reported as successful even when the XML trailer is missing; the raw response and partial flag remain available. Missing fields are unknown or explicitly marked as cached. Cached supplies are exposed via IPP and optional BTHome BLE; SNMP exposes available cached toner levels.

Open /supplies or the Supplies link on the dashboard. Manual refresh reads USB only when no print job is active. HP EWS XML prefers `info_ssp.xml` with HPLIP LF requests and falls back to Device Status when no valid numbers arrive. It uses a separate vendor-specific interface FF/01/01; Canon IVEC reads the printer bulk IN without sending a command (protocol approach from [ngxson/esp32-usb-to-airprint](https://github.com/ngxson/esp32-usb-to-airprint), MIT). Background supply polling is off by default and can be enabled in Smart Home. Unknown values remain unknown. This is diagnostic support only: Canon BJL raster printing is not implemented. See [SUPPLIES_TEST.md](SUPPLIES_TEST.md).

Menu previews reconstructed from the firmware UI (example data, not live device screenshots):

![AirPrint / IPP](Portal-airprint-EN-preview.png)

![Supplies](Portal-supplies-EN-preview.png)

## Smart Home: IPP and BTHome v2

The print server can act as a printer-status sensor without a custom Home Assistant component or MQTT broker. It supports two independent interfaces:

| Data | IPP over Wi-Fi | BTHome v2 BLE |
|---|---|---|
| Printer state / job transfer | Printer state and reason attributes | Connectivity, running |
| Paper empty / problem | Printer state reasons when USB status is known | Paper empty, problem |
| Toner or ink level | Detected IPP markers (0–100%) | Black, Cyan, Magenta, Yellow, combined Color |
| Estimated pages remaining | Web portal and JSON API only | Web portal and JSON API only |

Available measurements depend on the USB printer and its diagnostic protocol. Job transfer is not physical page completion.

### Configure the print server

1. Open `http://BOARD_IP/supplies` and click **Refresh** to populate the cartridge cache.
2. Open **Smart Home** (`http://BOARD_IP/smart-home`). IPP supplies reporting is enabled by default.
3. Enable **BTHome BLE** if desired. Set the BLE data refresh interval (5–60 seconds, default 10).
4. Stay with manual USB refresh (0 minutes, default) or choose automatic refresh every 15–120 minutes. Auto refresh runs only when the server is idle and the printer reports ready; it may wake the printer. Save the settings.

IPP and BLE read cached measurements, not the USB printer directly. Cached levels expire after 24 hours; stale and unavailable readings remain unknown. IPP uses -2, BLE uses -1 for unknown toner levels. BLE omits paper/problem fields when USB status is unknown; receivers may retain the last reading. Check connectivity before using those values.

### Home Assistant over Wi-Fi

In **Settings → Devices & services**, accept the discovered printer or add the [Internet Printing Protocol (IPP)](https://www.home-assistant.io/integrations/ipp/) integration manually. Use the board's IP address, port 631 and resource `/ipp/print` (URI `ipp://BOARD_IP:631/ipp/print`). Refresh cartridges before setup so marker entities can be discovered. The server does not supply a lifetime page counter; remaining-page estimates are available in the portal and `/api/supplies`.

### Home Assistant over BLE

Enable the [Bluetooth integration](https://www.home-assistant.io/integrations/bluetooth/) using a compatible adapter or Bluetooth proxy within range, then accept the discovered [BTHome](https://www.home-assistant.io/integrations/bthome/) device (short advertised name `PS`, service UUID `FCD2`). The toner values are generic signed count objects (0x59), transmitted in fixed order Black, Cyan, Magenta, Yellow, Color. Rename the corresponding entities to match that order if needed. Unknown (-1) is not an empty cartridge.

Advertisements are non-connectable and unencrypted; anyone within BLE range can read them. No pairing or bindkey is required. BLE is telemetry only, not a way to send print jobs. Disable BLE when not needed.

### Check from a computer without Home Assistant

```bash
python tools/smart_home_smoke.py BOARD_IP --require-markers
python -m pip install bleak
python tools/smart_home_smoke.py --ble --seconds 60
```

A BLE-capable adapter is needed for the second check. Remove/reinsert paper to verify the paper-empty and problem flags, and compare levels with the portal. Example output (values depend on the printer):

```text
Connected=True, Paper empty=False, Problem=False, Sending job=False,
Black=27, Cyan=45, Magenta=56, Yellow=61, Color=unknown
```

BLE telemetry was verified by WARMW00D on ESP32-S3 using a Windows PC. C6 BLE hardware and Home Assistant integration remain unverified. See [SMART_HOME_TEST.md](SMART_HOME_TEST.md) for packet details and verification.

## Printer languages (USB diagnostics)

The portal shows the printer's own IEEE 1284 command set (CMD/COMMAND SET) on the dashboard and the AirPrint / IPP settings page. The API `/api/status` also exposes `languages`, `pcl5Declaration`, `pclXLDeclared` and `postscriptDeclared`. This is a passive reading of the USB identity already retrieved at enumeration, with no additional PJL query or print job.

Auto uses **PCL 5 → PCL XL → PostScript**, from IEEE 1284 CMD/COMMAND SET. Bare PCL is a legacy PCL 5 candidate (its version is unspecified). If no suitable token exists, IPP reports unavailable until manual selection. An example declared command set is `CMD:PJL,PML,PCLXL,POSTSCRIPT,PCL;`; this triggers PCL 5. USB declarations do not guarantee physical compatibility.

To verify PCL XL and PostScript printing, create separate Windows Standard TCP/IP RAW 9100 queues with the matching manufacturer's PCL 6 / PS drivers and print a test page. Do not replace the Microsoft IPP Class Driver in an existing IPP queue.

Read the current printer identity without reflashing: `python tools/printer_languages.py BOARD_IP` (add `--auth` if the portal is password-protected).



### IPP output language

On the AirPrint / IPP settings page select Auto, PCL 5, PCL XL or PostScript independently of printer manufacturer. The selected language is shown on that page, in `/api/status` (`ippOutputLanguage`, `ippLanguageSetting`) and in the job log. Choose color/duplex manually when autodetection is incomplete. Auto does not perform test printing; unsupported/unknown languages stop IPP jobs without sending printer data.

PCL 5: continuous RGB raster, adaptive Mode 0/2/3; cropped monochrome bands when memory permits. PCL XL class 2.1 chooses Raw, RLE or DeltaRow for bounded image bands, cropping white margins and skipping white rows (class 1.1 fallback), PostScript uses cropped bands with adaptive Flate or RunLengthDecode/ASCII85 (legacy fallback when memory is insufficient). All stream rows with bounded memory. PCL XL jobs must use a consistent resolution; C6 0.2.7 was built and physically tested by WARMW00D on a USB color laser printer: all three IPP output languages produced matching color pages at 600 dpi. Other devices, duplex and Apple clients still require validation. PCL XL and PS may be substantially slower than PCL 5 for color images. RAW 9100 / LPR 515 are unchanged.

To test a new encoder, select its language in the portal and run `python tools/airprint_pdf.py BOARD_IP test.pdf --dpi 600`; add `--color` for RGB. Repeat for each language. The native RAW test `tools/printer_language_smoke.py` verifies printer language support but does not exercise IPP encoders. Host tests: `bash tests/run.sh` and `bash tests/run_raster_languages.sh` (Ghostscript optional for PS interpreter check).

## Windows printing — automatic IPP or manufacturer driver

**Driverless IPP (for compatible printers)**

1. Connect the USB printer and the PC to the same trusted LAN.
2. In Windows Settings → Printers & scanners → Add device, select the USB printer's detected model. The mDNS hostname of the bridge is unchanged.
3. Windows may take some time to install **Microsoft IPP Class Driver**. The printer properties may show that driver as the model; this is normal. Color, A4 and 300/600 dpi come from IPP capabilities.
4. Print the bundled [test.pdf](test.pdf). PWG Raster / URF are converted to the configured native printer language. No printer-specific driver is required for this mode, but the printer must accept the emitted raster commands. Host-based proprietary or unsupported printer languages still require a matching driver via RAW/LPR.

**Manufacturer's printer driver (optional, RAW port 9100)**

Windows may identify a Standard TCP/IP port as **Generic Network Card**, even though the bridge exposes the real USB IEEE 1284 model via SNMP. Wait for the PJL capability cache to populate, then use the automatically detected settings if available. If Windows cannot select the driver, choose the driver matching your printer manually:

1. Add a printer manually using its TCP/IP address → TCP/IP Device; use the bridge IP.
2. Select Standard TCP/IP Port, protocol **RAW**, port **9100**. Generic Network Card is acceptable.
3. Choose the **manufacturer and exact printer model** (or a compatible driver recommended by the manufacturer). If the driver is missing, install a compatible signed driver from Windows Update or the printer manufacturer's website. Select a printer language supported by the actual device.
4. For an existing RAW queue, change the driver in Printer properties → Advanced → Driver. Verify that the port remains RAW 9100.
5. The manufacturer's driver generates printer-ready data in the language supported by the printer, and the bridge forwards those bytes unchanged. Do **not** replace the Microsoft IPP Class Driver on an existing IPP queue with a conventional manufacturer driver; create a separate RAW 9100 queue instead. Keep **SNMP Status Enabled** checked in the port settings: community `public` (read-only), device index `1`. Disable it only if Windows incorrectly reports the printer offline.

Automatic OEM-driver selection is not guaranteed. The Microsoft IPP driver installation and PWG Raster printing were verified on C6; a model-specific manufacturer driver could be selected manually, but replacing the IPP driver with it failed. Use a separate RAW 9100 queue. Android Default Print Service and HP print plugin printing were verified; HP plugin printer-info retrieval still fails. The PPM port-count type has been corrected: a Windows TCP/IP capture on S3 1.3.6 confirmed successful discovery of RAW 9100, the actual IEEE 1284 Device ID and ready status. OEM auto-selection still did not occur; the driver can be selected manually. A future comparison with a real network printer may clarify driver matching.

### Test PDF and debug option

[Test PDF (English)](test.pdf) is a one-page A4 color calibration sheet. Photograph: **Vultilion**, [source](https://www.flickr.com/photos/vultilion/6056698931/), [CC BY 2.0](https://creativecommons.org/licenses/by/2.0/), cropped. The image is also distributed as `flower.jpg` in scikit-learn's sample dataset.

`PRINTSERVER_DEBUG` defaults to `0` in the sketch. Set it to `1` for verbose IPP status requests, SNMP OID traces, SSDP traffic, EWS packet/reply diagnostics and detailed timing/profile output. Startup, errors and job summaries remain visible by default. See [AIRPRINT_TEST.md](AIRPRINT_TEST.md).

**CH375 parallel bus:** `CH375_FAST_BUS=3` is the default. Modes 2, 1 (previous fast bus) and 0 (conservative GPIO) remain available for compatibility. In a hardware test, mode 3 reduced CH375 packet write time from 358 to 332 µs and the same color PDF transfer from 73.82 to 70.23 s. Three manual supplies reads returned all four levels in 393–394 ms. These are sample measurements, not guaranteed performance.

## Features

- **Parallel-bus USB Host via CH375B** — the ESP32-C6 has no native USB
  Host controller, so a CH375B chip drives the printer over its 8-bit
  parallel interface (RD#/WR#/A0 + D0-D7), which is dramatically faster
  than CH375B's alternative UART mode.
- **Two network print protocols** — Raw/AppSocket on port 9100 and LPR/LPD
  on port 515, both running simultaneously. LPR handles the well-known
  Windows LPR client quirk of reporting a bogus, oversized job length by
  falling back to streaming mode instead of trusting the declared size.
- **USB status monitoring / manual PJL** — polls USB class status without sending print data. PJL is manual only.
- **Web dashboard** — a small dark-themed control panel served by the
  board itself: printer state (with manufacturer/model read from the
  device's own USB string descriptors where available), USB connection
  details, WiFi info, free memory, and step-by-step printer-setup
  instructions for Windows and macOS with the live IP/model substituted
  in automatically.
- **Bilingual UI (RU/EN)** — a single button toggles the whole dashboard
  between Russian and English, saved in the browser.
- **WiFi setup with network scanning** — the setup page scans for nearby
  networks instead of requiring the SSID to be typed by hand; manual
  entry is still available for hidden networks.
- **WPA2-Enterprise (802.1X) support** — in addition to regular WPA2-PSK
  (or open) networks, the setup page can join PEAP/TTLS+MSCHAPv2
  WPA2-Enterprise networks (e.g. a corporate WiFi with a RADIUS server),
  using an Identity/Username/Password prompt instead of a plain network
  password.
- **Legacy EAP (TLS 1.0, optional, disabled by default)** — for old RADIUS
  servers (e.g. Cisco ACS) requiring TLS 1.0 for PEAP/MSCHAPv2.
  Normal WPA2-Enterprise uses the stock ESP32 core; this is a build-time
  option, not a portal setting or an automatic fallback.
  To enable it, install [ChulaWiFi](https://github.com/myelosoft/ChulaWiFi)
  separately via Arduino IDE's Library Manager or Add .ZIP Library,
  then uncomment `// #define USE_LEGACY_EAP_TLS` near the top of the sketch
  and rebuild/upload. The external library is not bundled.
  Use a library version compatible with the installed Arduino-ESP32 core
  (upstream lists 3.3.x / 4.0.x); the existing SSID, Identity, Username and
  Password settings remain unchanged. The Serial Monitor reports the
  selected EAP TLS client, not the negotiated TLS version.
  To revert, comment the define again and rebuild/upload.
  **Security:** TLS 1.0/1.1 are deprecated ([RFC 8996](https://www.rfc-editor.org/rfc/rfc8996)).
  Use this only temporarily on a trusted legacy network; prefer updating
  the RADIUS server. The library's own connection helper is not used.
  ESP32-C6 is not listed among the upstream compile-tested boards;
  the enabled build and authentication need hardware validation.
- **Optional portal password** — the whole web interface can be protected
  with an HTTP Basic Auth password (login `admin`). Left blank, the
  portal stays open.
- **SSDP/UPnP + mDNS discovery** — the board answers SSDP `M-SEARCH`
  requests and advertises itself via mDNS (`ESP32-C6-PrintServer.local`),
  so it shows up in your network's device list.
- **RGB status LED** — the board's onboard WS2812 LED shows, at a glance:
  WiFi connecting (green/red alternating), access-point setup mode (blue,
  blinking), printer offline (red, solid), idle and ready (green, solid),
  printing (green, fast blink), reset button held (red, blink — overrides
  everything else), and printer error / status unknown (yellow, blink).
- **Optional 0.91" I2C OLED status display** (SSD1306, 128×32) — off by
  default, enabled with a single `#define` at the top of the sketch. To
  protect it from burn-in the panel switches off after 5 minutes without
  any change on screen and turns back on as soon as something changes.
- **Config-portal-first fallback** — on first boot, or whenever the
  configured WiFi network is unreachable, the board starts its own access
  point and stays fully usable as a printer through it, no home network
  required. While in this mode it retries the saved network every two
  minutes (never during a print job) and switches back by itself, so a
  router reboot does not leave the board stuck in setup mode.

## Hardware

- An **ESP32-C6 Super Mini** board.
- A **CH375B** USB Host controller chip, wired in **parallel mode** (not
  serial/UART — parallel is roughly an order of magnitude faster for
  real print jobs).

| CH375B pin | Connects to |
|---|---|
| D0–D7 | ESP32-C6 GPIO18, 19, 7, 6, 3, 2, 1, 0 |
| RD# | GPIO23 |
| WR# | GPIO22 |
| A0 | GPIO21 |
| INT# | GPIO20 |
| CS# | GND (hard-wired — no other device on the bus) |
| TXD | GND through a ~1kΩ resistor — **this is a strapping pin**, it selects parallel vs. serial mode at reset, not a data line |
| RXD | not connected (unused in parallel mode) |
| RST | not connected (it's an output on this chip, not an input) |

![Wiring diagram](esp32-c6-ch375b-wiring.svg)

## Screenshots

| | |
|---|---|
| ![Web dashboard](esp32-c6-ch375-printserver-portal.png) | ![Assembled device, top view](esp32-c6-ch375b-printserver-device-1.png) |
| Web dashboard | Assembled device, top view |
| ![Assembled device, bottom view](esp32-c6-ch375b-printserver-device-2.png) | |
| Assembled device, bottom view | |

*Portal preview reconstructed from the firmware UI with example device data.*

> **Important — GPIO12/GPIO13 are off-limits.** On the ESP32-C6, these
> two pins are fixed at the silicon level to the native USB Serial/JTAG
> controller (D-/D+), even though most board pinout diagrams don't mark
> them as reserved. Repurposing them as regular GPIOs (e.g. for the
> parallel bus above) kills the board's own USB serial console the
> moment the sketch reaches `setup()` — recoverable only by forcing the
> ROM bootloader (hold BOOT while powering up) and reflashing. The pin
> mapping above already avoids them.

- The onboard **WS2812 RGB LED** (GPIO8) and the **BOOT button** (GPIO9,
  doubles as the WiFi-settings reset button — hold 10 seconds) are used
  as-is; no extra wiring needed for those.
- **Optional: a 0.91" I2C OLED display** (SSD1306, 128×32) — GPIO4 (SDA)
  and GPIO5 (SCL) on this board are free and used for it if enabled.

## Known-good / known-tricky printers

Any printer with a genuine PCL, PostScript, or similar printer-side
language and a standard USB Printer Class interface should work well,
since the print job is just a pre-rendered byte stream relayed as-is.

Cheap **"GDI" / host-based printers** (e.g. many Canon printers using the
proprietary CAPT protocol) generate the raster data on the PC and often
rely on a tight, low-latency, bidirectional exchange with the printer
during printing. Bridging that reliably over WiFi — and through a
secondary USB Host chip on top of that — is a fundamentally different,
and harder, problem than relaying a finished PCL/PostScript stream, and
hasn't been tested here. Your mileage may vary.

## Arduino IDE setup

Board package: **esp32 by Espressif Systems**.

Board settings used during development:

| Setting | Value |
|---|---|
| Board | ESP32C6 Dev Module |
| USB CDC On Boot | Enabled |
| Flash Size | 4MB (or match your module) |
| Partition Scheme | No OTA (2MB APP/2MB SPIFFS) |

## Libraries

- [Adafruit NeoPixel](https://github.com/adafruit/Adafruit_NeoPixel) —
  drives the onboard WS2812 status LED. Required (installable via the
  Arduino Library Manager).
- Standard ESP32 Arduino core libraries (bundled with the core, no
  separate install): `WiFi`, `WiFiUdp`, `ESPmDNS`, `Preferences`,
  `WebServer`, `esp_wifi.h`, `esp_eap_client.h`.
- Only if the optional OLED display is enabled (`ENABLE_OLED_DISPLAY`
  uncommented at the top of the sketch): `Adafruit_SSD1306` and
  `Adafruit_GFX` (both via Library Manager). With the display disabled,
  neither is required.

## Quick start

1. Wire the CH375B to the ESP32-C6 per the pin table above, including the
   TXD strapping resistor and CS# to ground.
2. Install the board settings above in Arduino IDE and flash the sketch.
3. On first boot the board starts an access point called
   `CH375-PrintServer-Setup`. Read your board's setup password privately in the Serial Monitor at
   115200 baud or on the optional OLED. **You can print right
   away through this access point** — connect a computer to it and add a
   network printer pointing at `192.168.4.1` (Raw port 9100 or LPR port
   515), no home WiFi required. This also works any time the board can't
   reach your configured network, so it always falls back to a usable
   printer instead of going silent.
4. Open `http://192.168.4.1/wifi`, pick your network from the scanned
   list (or type it manually / switch on WPA2-Enterprise), and save. The
   board reboots and joins your network. On the same page you can also
   set an optional portal password.
5. After connecting to your home network, open the board's IP address in
   a browser for the live dashboard, or visit
   `http://ESP32-C6-PrintServer.local` if your OS supports mDNS.
6. On the computer, add a new network printer pointing at the board's
   address — either **Raw/AppSocket on port 9100** or **LPR on port
   515** — and install the printer's normal driver. Step-by-step
   instructions for Windows and macOS are shown right on the dashboard,
   with your printer's actual model name and the board's current IP
   filled in automatically.

## Acknowledgements

This project was built collaboratively with **[Claude](https://claude.com)**
(Anthropic) — from wiring up the CH375B in parallel mode and chasing down
a subtle endpoint-masking bug that silently blocked all bulk-IN transfers,
through the web dashboard, bilingual UI, and status LED. 🤖


IPP/PWG Raster → PCL 5 additions, 600 dpi and duplex fixes, host tests and documentation were developed with **[OpenAI ChatGPT / Codex](https://openai.com/chatgpt/)**. WARMW00D provides hardware validation and feedback. Credit to Claude for the original hardware implementation is retained.

## License

MIT.
