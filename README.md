# ESP32-C6-CH375-PrintServer

🇬🇧 English | [🇷🇺 Русский](README_ru.md)

## Project status — V0.1.8

Feature development is complete. This project is now in **bug-fix maintenance only**. Report bugs through GitHub Issues; the repository remains writable for fixes.

V0.1.8 is a reliability and speed update: IPP raster is sent PCL-compressed (PackBits) with white rows skipped, the setup access point gets a per-board password and returns to the home network by itself, and the portal password now also protects the WiFi settings. See CHANGELOG.md. V0.1.7 already contained 600 dpi by default, optional 300 dpi and HP P2015d automatic duplex. Host tests pass; V0.1.8 still needs hardware validation on the C6.

### Limitations

- ESP32-C6 requires an external CH375B; its USB Serial/JTAG peripheral is not a printer USB Host. CH375 uses full-speed USB and 64-byte endpoint buffers; throughput depends on the bus, firmware and printer.
- RAW/LPR forward the vendor driver's bytes unchanged. Other vendors depend on USB Printer Class compatibility and drivers capable of sending jobs through a network port.
- IPP conversion targets HP P2015/P2015d PCL 5: A4, monochrome, 300/600 dpi, one copy and one active job. Color and universal PDF/PostScript/PCL XL conversion are not implemented.
- CAPT and other proprietary host-based protocols are not converted; operation through a plain RAW/LPR bridge is not guaranteed.
- AirPrint/URF, automatic Windows driver installation/WSD and Bluetooth printing are not implemented in this branch. ESP32-C6 supports BLE but not Classic Bluetooth/SPP.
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

## Experimental Android printing (IPP)

The new endpoint `ipp://BOARD_IP:631/ipp/print` accepts **PWG Raster** and
converts scanlines into PCL 5 for **HP LaserJet P2015**. It advertises
`_ipp._tcp` via mDNS. Android Default Print Service / Mopria compatibility
requires phone testing; no Mopria or IPP Everywhere certification is claimed.

Current scope: **A4 portrait, 600 dpi default (300 supported), monochrome, simplex or P2015d duplex, one copy, one active job**,
including multi-page documents. Supported PWG types are `black_1`,
`sgray_1` and `sgray_8`, with ordered dithering for gray and 6.35 mm margins.

Connect the phone to the same Wi-Fi network or the ESP32 access point,
enable Android Default Print Service or Mopria, and select **HP P2015 ESP32**.
Add the board's IP manually if discovery fails. Start with
`tests/test-page.pdf`; see [LOCAL_TEST_en.md](LOCAL_TEST_en.md).

IPP owns USB while a job is active, preventing RAW/LPR/PJL interleaving.
IPP status/cancel sockets are serviced between raster rows. Existing RAW/LPR
handlers still block the main loop during their jobs; individual USB row
writes and the final flush can wait for the printer.

**AirPrint, Bluetooth and native PDF/JPEG input are not implemented.** The Android print service must rasterize PDFs. Cancellation
cannot retract pages already sent or printed. A completed IPP job means the
USB transfer succeeded, not that physical paper output was confirmed.
The portal password does not protect port 631.

## Features

- **Parallel-bus USB Host via CH375B** — the ESP32-C6 has no native USB
  Host controller, so a CH375B chip drives the printer over its 8-bit
  parallel interface (RD#/WR#/A0 + D0-D7), which is dramatically faster
  than CH375B's alternative UART mode.
- **Two network print protocols** — Raw/AppSocket on port 9100 and LPR/LPD
  on port 515, both running simultaneously. LPR handles the well-known
  Windows LPR client quirk of reporting a bogus, oversized job length by
  falling back to streaming mode instead of trusting the declared size.
- **Live PJL status monitoring** — polls `@PJL INFO STATUS` between jobs
  for PJL-capable (HP-style PCL) printers over a second, bulk-IN USB
  endpoint, and surfaces paper-out / offline / error conditions on the
  dashboard and the status LED.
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
   `CH375-PrintServer-Setup`. Its password is unique per board (the last
   8 hex digits of the board's MAC): it is printed in the Serial Monitor at
   115200 baud on every boot and shown on the optional OLED. **You can print right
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
