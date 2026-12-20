// ============================================================
//  esp32-c6-ch375-printserver.ino — WiFi принт-сервер:
//  Версия: FirmwareVersion.h (PRINTSERVER_VERSION); VERSION.txt, CHANGELOG.md.
//  ESP32-C6 + CH375B в параллельном режиме. RAW (9100), LPR/LPD (515),
//  IPP/AirPrint (631, PWG Raster/URF -> PCL XL, PCL 5, PostScript),
//  веб-портал (RU/EN), SSDP/UPnP, mDNS, SNMP, USB GET_PORT_STATUS,
//  ручная PJL-диагностика, расходники, IPP/BTHome BLE, WPA2-Enterprise,
//  RGB-индикатор, опциональный OLED-дисплей.
//  ----------------------------------------------------------------
//  ЖЕЛЕЗО (см. даташит CH375, разделы 4, 6.2.1, 7.3, 8.1):
//    ESP32-C6 Super Mini  <-- 8-бит параллельная шина -->  CH375B  <-- USB -->  принтер
//
//    CH375B D0..D7  -> ESP32-C6 GPIO18, GPIO19, GPIO7, GPIO6, GPIO3, GPIO2, GPIO1, GPIO0
//    CH375B RD#     -> ESP32-C6 GPIO23
//    CH375B WR#     -> ESP32-C6 GPIO22
//    CH375B A0      -> ESP32-C6 GPIO21
//    CH375B INT#    -> ESP32-C6 GPIO20
//    CH375B CS#     -> GND (жёстко, постоянно выбран — другого устройства на шине нет)
//    CH375B TXD     -> GND через резистор ~1кОм (ВАЖНО: strapping-пин,
//                       выбирающий параллельный режим при старте чипа;
//                       раздел 8.1 даташита)
//    CH375B RXD     -> не подключен
//    CH375B RST     -> не подключен (это выход чипа, не вход)
//
//  Пины сверены с распиновкой конкретной платы (ESP32-C6 Super Mini):
//  GP8 занят встроенным RGB LED (WS2812 DIN), GP9 — кнопка BOOT (она же
//  используется в этом скетче как RESET_BUTTON_PIN), GP15 занят обычным
//  LED-индикатором, TX/RX зарезервированы под консоль/прошивку. ВАЖНО:
//  GP12/GP13 тоже не используются — на ESP32-C6 это фиксированные на
//  уровне кристалла линии встроенного USB Serial/JTAG (D-/D+), даже если
//  на схеме платы это никак не отмечено — переопределение этих пинов под
//  GPIO обрывает COM-порт сразу после того, как код доходит до setup().
//
//  Опциональный OLED (SSD1306, I2C): GP4 = SDA, GP5 = SCL — свободные
//  пины на этой плате. Включается флагом ENABLE_OLED_DISPLAY ниже.
//  Требует библиотеки Adafruit_GFX и Adafruit_SSD1306 (Library Manager).
// ============================================================

// Раскомментируйте, если на плату физически впаян SSD1306:
// #define ENABLE_OLED_DISPLAY

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <WebServer.h>
#include <ESPmDNS.h>
// Optional verbose network/USB profiling. 0 = normal production log; 1 = debug.
#ifndef PRINTSERVER_DEBUG
#define PRINTSERVER_DEBUG 0
#endif
#include "MobilePrint.h"
#include "SmartHomeBle.h"
#include "PrinterDiscovery.h"
#include "PjlCapabilities.h"
#include "SupplyDiag.h"
#include "PortalLocale.h"
#include "FirmwareVersion.h"
#include "esp_wifi.h"
#include "esp_eap_client.h"

#ifdef ENABLE_OLED_DISPLAY
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#endif

#include <Adafruit_NeoPixel.h>

// One IPP engine; platform callbacks keep USB ownership in the main loop.
bool mobileWrite(const uint8_t *data, size_t len);
bool mobileReady();
bool mobileFlush();
void mobileActivity(bool active);
mobileprint::Server mobileIpp(mobileWrite, mobileReady, mobileFlush, mobileActivity);

// ==================== НАСТРОЙКИ ЖЕЛЕЗА ====================

#define CH375_D0_PIN 18
#define CH375_D1_PIN 19
#define CH375_D2_PIN 7
#define CH375_D3_PIN 6
#define CH375_D4_PIN 3
#define CH375_D5_PIN 2
#define CH375_D6_PIN 1
#define CH375_D7_PIN 0
#define CH375_RD_PIN 23
#define CH375_WR_PIN 22
#define CH375_A0_PIN 21
#define CH375_INT_PIN 20

// Parallel-bus speed modes: 0/1/2 = previous implementations;
// 3 = faster CH375B timings (default, hardware-tested).
// Switch back to 2, 1 or 0 if necessary for a particular module or wiring.
#ifndef CH375_FAST_BUS
#define CH375_FAST_BUS 3
#endif
#if CH375_FAST_BUS < 0 || CH375_FAST_BUS > 3
#error Invalid CH375_FAST_BUS (expected 0..3)
#endif
#if CH375_FAST_BUS
#include "soc/gpio_reg.h"
#include "soc/soc.h"
#if CH375_FAST_BUS >= 2
#include "esp_cpu.h"
#endif
#if CH375_FAST_BUS == 3
#include "Ch375FastTiming.h"
#endif
#define CH375_BUS_DELAY_US 1
#else
#define CH375_BUS_DELAY_US 3
#endif

const uint8_t CH375_D_PINS[8] = {
  CH375_D0_PIN, CH375_D1_PIN, CH375_D2_PIN, CH375_D3_PIN,
  CH375_D4_PIN, CH375_D5_PIN, CH375_D6_PIN, CH375_D7_PIN
};

const int RESET_BUTTON_PIN = 9;
const uint32_t RESET_HOLD_MS = 10000;
const uint16_t RAW_PORT = 9100;
const uint16_t LPR_PORT = 515;
const uint16_t SSDP_PORT = 1900;
const char *const MDNS_HOST = "ESP32-C6-PrintServer";
const char *const AP_SSID = "CH375-PrintServer-Setup";
// RAW/LPR client that keeps the socket open but sends nothing for this long
// is dropped, otherwise it would block loop() (portal, IPP, reset button).
const uint32_t JOB_IDLE_TIMEOUT_MS = 60000;
// In setup-AP mode the saved network is retried this often, for this long.
const uint32_t STA_RETRY_INTERVAL_MS = 120000;
const uint32_t STA_RETRY_WINDOW_MS = 20000;

// Встроенный WS2812 RGB LED на этой плате (уже упоминался как занятый GP8).
#define RGB_LED_PIN 8
Adafruit_NeoPixel pixel(1, RGB_LED_PIN, NEO_GRB + NEO_KHZ800);

enum LedState {
  LED_STATE_OFF,
  LED_STATE_WIFI_CONNECTING,  // зелёный/красный, чередуются
  LED_STATE_AP_CONFIG,        // синий, мигает
  LED_STATE_WAITING_PRINTER,  // красный, горит — принтер выключен/не подключен
  LED_STATE_IDLE_READY,       // зелёный, горит
  LED_STATE_PRINTING,         // зелёный, мигает
  LED_STATE_RESET_HELD,       // красный, мигает — приоритет надо всем
  LED_STATE_PRINTER_ERROR     // жёлтый, мигает — ошибка принтера ИЛИ статус не определён
};
LedState currentLedState = LED_STATE_OFF;
bool resetHeldOverrideLed = false;

#ifdef ENABLE_OLED_DISPLAY
#define OLED_SDA_PIN 4
#define OLED_SCL_PIN 5
#define OLED_WIDTH 128
#define OLED_HEIGHT 32
Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
bool oledAvailable = false;
#endif

// ==================== CH375: КОМАНДЫ И СТРУКТУРЫ ====================

#define CH375_CMD_GET_IC_VER     0x01
#define CH375_CMD_CHECK_EXIST    0x06
#define CH375_CMD_SET_USB_ADDR   0x13
#define CH375_CMD_SET_USB_MODE   0x15
#define CH375_CMD_TEST_CONNECT   0x16
#define CH375_CMD_ABORT_NAK      0x17
#define CH375_CMD_SET_ENDP6      0x1C
#define CH375_CMD_SET_ENDP7      0x1D
#define CH375_CMD_GET_STATUS     0x22
#define CH375_CMD_RD_USB_DATA    0x28
#define CH375_CMD_WR_USB_DATA7   0x2B
#define CH375_CMD_SET_ADDRESS    0x45
#define CH375_CMD_GET_DESCR      0x46
#define CH375_CMD_SET_CONFIG     0x49
#define CH375_CMD_ISSUE_TOKEN    0x4F
#define CH375_CMD_RET_SUCCESS    0x51

#define CH375_USB_MODE_HOST       0x06
#define CH375_USB_MODE_HOST_RESET 0x07

#define CH375_USB_INT_SUCCESS  0x14
#define CH375_USB_INT_CONNECT  0x15
#define CH375_USB_INT_DISCONNECT 0x16

#define CH375_USB_DEVICE_DESCRIPTOR        0x01
#define CH375_USB_CONFIGURATION_DESCRIPTOR 0x02
#define CH375_USB_STRING_DESCRIPTOR        0x03
#define CH375_USB_INTERFACE_DESCRIPTOR     0x04

#define USB_PID_OUT   0x01
#define USB_PID_IN    0x09
#define USB_PID_SETUP 0x0D

#pragma pack(push, 1)
struct USBDeviceDescriptor {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint16_t bcdUSB;
  uint8_t bDeviceClass;
  uint8_t bDeviceSubClass;
  uint8_t bDeviceProtocol;
  uint8_t bMaxPacketSize;
  uint16_t idVendor;
  uint16_t idProduct;
  uint16_t bcdDevice;
  uint8_t iManufacturer;
  uint8_t iProduct;
  uint8_t iSerialNumber;
  uint8_t bNumConfigurations;
};
struct USBConfigurationDescriptor {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint16_t wTotalLength;
  uint8_t bNumInterfaces;
  uint8_t bConfigurationValue;
  uint8_t iConfiguration;
  uint8_t bmAttributes;
  uint8_t bMaxPower;
};
struct USBInterfaceDescriptor {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bInterfaceNumber;
  uint8_t bAlternateSetting;
  uint8_t bNumEndpoints;
  uint8_t bInterfaceClass;
  uint8_t bInterfaceSubClass;
  uint8_t bInterfaceProtocol;
  uint8_t iInterface;
};
struct USBEndpointDescriptor {
  uint8_t bLength;
  uint8_t bDescriptorType;
  uint8_t bEndpointAddress;
  uint8_t bmAttributes;
  uint16_t wMaxPacketSize;
  uint8_t bInterval;
};
struct USBConfigurationDescriptorFull {
  USBConfigurationDescriptor configuration;
  USBInterfaceDescriptor interface;
  USBEndpointDescriptor endpoints[4];
};
#pragma pack(pop)

// ==================== CH375: НИЗКОУРОВНЕВЫЕ ФУНКЦИИ (ПАРАЛЛЕЛЬНАЯ ШИНА) ====================

bool ch375ToggleSend = false;    // toggle DATA0/DATA1 для host OUT эндпоинта
bool ch375ToggleReceive = false; // toggle DATA0/DATA1 для host IN эндпоинта
uint16_t ch375UsbLangId = 0x0409; // язык строковых дескрипторов; согласуется с устройством при enumeration

enum Ch375BusDir { CH375_BUS_UNSET, CH375_BUS_OUTPUT, CH375_BUS_INPUT };
Ch375BusDir ch375BusCurrentDir = CH375_BUS_UNSET;

// pinMode() на ESP32 заметно дороже digitalWrite() (перенастройка матрицы
// GPIO), а направление шины почти всегда не меняется от байта к байту —
// переключаем направление только когда оно реально отличается от текущего.
void ch375BusSetOutput() {
  if (ch375BusCurrentDir == CH375_BUS_OUTPUT) return;
  for (uint8_t i = 0; i < 8; i++) pinMode(CH375_D_PINS[i], OUTPUT);
  ch375BusCurrentDir = CH375_BUS_OUTPUT;
}
void ch375BusSetInput() {
  if (ch375BusCurrentDir == CH375_BUS_INPUT) return;
  for (uint8_t i = 0; i < 8; i++) pinMode(CH375_D_PINS[i], INPUT);
  ch375BusCurrentDir = CH375_BUS_INPUT;
}
#if CH375_FAST_BUS
// Fast parallel bus: all CH375 pins are GPIO0..23, so the eight data lines are
// set with two register writes from a 256-entry table instead of eight
// digitalWrite() calls, and strobes are driven directly through registers.
uint32_t ch375DataSetMask[256];
uint32_t ch375DataPinsMask = 0;

void ch375FastBusInit() {
  for (uint8_t i = 0; i < 8; i++) ch375DataPinsMask |= 1UL << CH375_D_PINS[i];
  for (int v = 0; v < 256; v++) {
    uint32_t m = 0;
    for (uint8_t i = 0; i < 8; i++) if ((v >> i) & 1) m |= 1UL << CH375_D_PINS[i];
    ch375DataSetMask[v] = m;
  }
}
inline void ch375PinWrite(uint8_t pin, bool high) {
  REG_WRITE(high ? GPIO_OUT_W1TS_REG : GPIO_OUT_W1TC_REG, 1UL << pin);
}
void ch375BusWrite(uint8_t value) {
  REG_WRITE(GPIO_OUT_W1TC_REG, ch375DataPinsMask & ~ch375DataSetMask[value]);
  REG_WRITE(GPIO_OUT_W1TS_REG, ch375DataSetMask[value]);
}
uint8_t ch375BusRead() {
  const uint32_t in = REG_READ(GPIO_IN_REG);
#if CH375_FAST_BUS == 3
  // Pin assignments are compile-time constants; no loop or pin-table reads.
  return uint8_t((((in >> CH375_D0_PIN) & 1u) << 0)
      | (((in >> CH375_D1_PIN) & 1u) << 1)
      | (((in >> CH375_D2_PIN) & 1u) << 2)
      | (((in >> CH375_D3_PIN) & 1u) << 3)
      | (((in >> CH375_D4_PIN) & 1u) << 4)
      | (((in >> CH375_D5_PIN) & 1u) << 5)
      | (((in >> CH375_D6_PIN) & 1u) << 6)
      | (((in >> CH375_D7_PIN) & 1u) << 7));
#else
  uint8_t value = 0;
  for (uint8_t i = 0; i < 8; i++) if ((in >> CH375_D_PINS[i]) & 1) value |= (1 << i);
  return value;
#endif
}
#else
inline void ch375PinWrite(uint8_t pin, bool high) { digitalWrite(pin, high ? HIGH : LOW); }
void ch375BusWrite(uint8_t value) {
  for (uint8_t i = 0; i < 8; i++) digitalWrite(CH375_D_PINS[i], (value >> i) & 1);
}
uint8_t ch375BusRead() {
  uint8_t value = 0;
  for (uint8_t i = 0; i < 8; i++) if (digitalRead(CH375_D_PINS[i])) value |= (1 << i);
  return value;
}
#endif

#if CH375_FAST_BUS == 3
#include "Ch375FastBus.h"
#endif

// Datasheet minimums are tens of nanoseconds (TAS/TIH/TAH 5 ns, TWW/TRW
// 60 ns); CH375_BUS_DELAY_US keeps a wide margin for long jumper wires.
void ch375WriteByte(uint8_t value, bool isCommand) {
#if CH375_FAST_BUS == 3
  const auto timing=ch375fast::timing(getCpuFrequencyMhz());
  ch375PinWrite(CH375_A0_PIN, isCommand);
  ch375BusSetOutput();
  if(isCommand)ch375WaitCycles(timing.commandGap); // also protect data -> command transitions
  ch375FastWritePulse(value,timing,isCommand?timing.commandGap:timing.dataGap);
#else
  ch375PinWrite(CH375_A0_PIN, isCommand);
  delayMicroseconds(CH375_BUS_DELAY_US); // TAS
  ch375BusSetOutput();
  ch375BusWrite(value);
  delayMicroseconds(CH375_BUS_DELAY_US); // TIS
  ch375PinWrite(CH375_WR_PIN, false);
  delayMicroseconds(CH375_BUS_DELAY_US); // TWW
  ch375PinWrite(CH375_WR_PIN, true);
  delayMicroseconds(CH375_BUS_DELAY_US); // TIH/TAH
#endif
}

uint8_t ch375ReadByte(bool isCommand) {
#if CH375_FAST_BUS == 3
  const auto timing=ch375fast::timing(getCpuFrequencyMhz());
  ch375PinWrite(CH375_A0_PIN,isCommand);
  ch375BusSetInput();
  ch375WaitCycles(timing.setup);
  return ch375FastReadPulse(timing);
#else
  ch375PinWrite(CH375_A0_PIN, isCommand);
  delayMicroseconds(CH375_BUS_DELAY_US); // TAS
  ch375BusSetInput();
  ch375PinWrite(CH375_RD_PIN, false);
  delayMicroseconds(CH375_BUS_DELAY_US); // TON
  uint8_t value = ch375BusRead();
  ch375PinWrite(CH375_RD_PIN, true);
  delayMicroseconds(CH375_BUS_DELAY_US); // TAH
  return value;
#endif
}

void ch375SendCommand(uint8_t b) { ch375WriteByte(b, true); }
void ch375SendData(uint8_t b) { ch375WriteByte(b, false); }

// First result byte after a command: the chip needs up to 20 us to execute
// SET_USB_MODE (TE2) and ~2 us for other commands (TE0). Later bytes of the
// same result only need TSD (0.6 us), which ch375ReadByte() already covers.
uint8_t ch375Receive() {
  delayMicroseconds(30);
  return ch375ReadByte(false);
}

bool ch375CheckExist(uint8_t testByte) {
  ch375SendCommand(CH375_CMD_CHECK_EXIST);
  ch375SendData(testByte);
  return ch375Receive() == (uint8_t)(~testByte);
}

uint8_t ch375GetChipVersion() {
  ch375SendCommand(CH375_CMD_GET_IC_VER);
  return ch375Receive();
}

bool ch375ExecCommand(uint8_t cmd, uint8_t arg) {
  ch375SendCommand(cmd);
  ch375SendData(arg);
  return ch375Receive() == CH375_CMD_RET_SUCCESS;
}

// USB_INT_CONNECT, USB_INT_DISCONNECT or USB_INT_USB_READY; 0 = not ready yet.
uint8_t ch375TestConnect() {
  ch375SendCommand(CH375_CMD_TEST_CONNECT);
  return ch375Receive();
}

// When a transfer times out on our side, the CH375 keeps retrying NAKs in
// hardware (datasheet 5.11) and is still busy. Without ABORT_NAK the next
// command (often the first packet of a print job) lands on a busy chip.
// A late completion interrupt is read and discarded.
void ch375AbortNak() {
  ch375SendCommand(CH375_CMD_ABORT_NAK);
  delayMicroseconds(50);
  if (digitalRead(CH375_INT_PIN) == LOW) {
    ch375SendCommand(CH375_CMD_GET_STATUS);
    ch375Receive();
  }
}

bool ch375WaitInterrupt(uint8_t &status, uint32_t timeoutMs = 3000) {
  unsigned long start = millis();
  while (digitalRead(CH375_INT_PIN) != LOW) {
    if (millis() - start > timeoutMs) { ch375AbortNak(); return false; }
    yield();
  }
  ch375SendCommand(CH375_CMD_GET_STATUS);
#if CH375_FAST_BUS == 3
  delayMicroseconds(ch375fast::shortResponseUs);
  status = ch375ReadByte(false);
#else
  status = ch375Receive();
#endif
  return true;
}

bool ch375GetDescriptor(uint8_t descriptorType) {
  ch375SendCommand(CH375_CMD_GET_DESCR);
  ch375SendData(descriptorType);
  uint8_t status;
  if (!ch375WaitInterrupt(status)) return false;
  return status == CH375_USB_INT_SUCCESS;
}

// Reads the data block of the current interrupt endpoint and returns its real
// length (descriptors and bulk IN replies both use this).
uint8_t ch375RdUsbDataInto(uint8_t *buf, uint8_t maxLen) {
  ch375SendCommand(CH375_CMD_RD_USB_DATA);
#if CH375_FAST_BUS == 3
  delayMicroseconds(ch375fast::shortResponseUs);
  uint8_t len = ch375ReadByte(false);
  if(len>64){Serial.printf("[USB] Invalid CH375 IN length: %u; try FAST_BUS=2\n",unsigned(len));return 0;}
  // A0=DATA and bus direction=INPUT are already set by reading the length.
  const auto timing=ch375fast::timing(getCpuFrequencyMhz());
  for(uint8_t j=0;j<len;++j){
    const uint8_t data=ch375FastReadPulse(timing);
    if(j<maxLen)buf[j]=data;
  }
#else
  uint8_t len = ch375Receive();
  for (uint8_t i = 0; i < len; i++) {
    uint8_t data = ch375ReadByte(false);
    if (i < maxLen) buf[i] = data;
  }
#endif
  return len > maxLen ? maxLen : len;
}

// Определена ниже (секция передач), а нужна уже здесь — для ручного
// control transfer при чтении строковых дескрипторов.
bool ch375IssueToken(uint8_t targetEndpoint, uint8_t pid, uint32_t waitMs);

// ---- Ручной control transfer для чтения строковых дескрипторов ----
// GET_DESCR у CH375 понимает только типы 1 (устройство) и 2 (конфигурация),
// поэтому строки запрашиваем так же, как это делает полноценный USB
// host-стек на ESP32-S3: ручным SETUP-токеном. Последовательность стадий и
// toggle — из официального примера WCH для принтеров: SETUP всегда DATA0,
// первая порция IN — DATA1, дальше чередование, status stage — zero-length
// OUT с DATA1. Любая неудача даёт пустую строку, не трогая остальную
// инициализацию принтера.

// Читает строковый дескриптор index на языке langId в сырой буфер.
// Возвращает длину данных или 0 (нет строки, STALL, таймаут) — это
// штатная ситуация, а не ошибка инициализации.
uint8_t ch375ReadStringDescriptorRaw(uint8_t index, uint16_t langId, uint8_t *raw, uint8_t maxLen) {
  // bmRequestType=0x80 (device->host, standard), bRequest=0x06
  // (GET_DESCRIPTOR), wValue=(0x03<<8)|index, wIndex=langId,
  // wLength=64 (максимум, что влезает в буфер EP0 CH375).
  const uint8_t setup[8] = {
    0x80, 0x06, 0x03, index,
    (uint8_t)(langId & 0xFF), (uint8_t)(langId >> 8), 64, 0
  };

  for (uint8_t attempt = 0; attempt < 2; attempt++) {
    // SETUP stage: пакет setup кладём в буфер EP0 (через WR_USB_DATA7, как
    // в примере WCH) и шлём SETUP-токен.
    ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7, false); // DATA0
    ch375WrUsbData(setup, sizeof(setup));
    if (!ch375IssueToken(0, USB_PID_SETUP, 1000)) continue; // busy — retry

    // Data stage: IN. Первый пакет после SETUP идёт с DATA1, дальше toggle
    // чередуется. Короткий пакет (< полного MPS0=64, как у всех HP) —
    // конец дескриптора.
    uint8_t len = 0;
    bool data1 = true;
    bool inOk = true;
    for (uint8_t pkt = 0; pkt < 4 && len < maxLen; pkt++) {
      ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP6, data1);
      if (!ch375IssueToken(0, USB_PID_IN, 1000)) { inOk = false; break; }
      const uint8_t got = ch375RdUsbDataInto(raw + len, maxLen - len);
      len += got;
      data1 = !data1;
      if (got < 64) break;
    }

    // Status stage: zero-length OUT с DATA1. Результат не проверяем — данные
    // уже получены, а у части устройств статус-стадия отвечает NAK.
    ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7, true); // DATA1
    ch375WrUsbData(nullptr, 0);
    ch375IssueToken(0, USB_PID_OUT, 500);

    if (inOk && len >= 4 && raw[1] == CH375_USB_STRING_DESCRIPTOR) return len;
    return 0;
  }
  return 0;
}

// String descriptor 0 — массив LANGID, которые устройство реально
// поддерживает. Локализованные прошивки (напр. русская CP2025) могут не
// иметь en-US: запрос строки с неподдерживаемым langId устройство вправе
// ответить STALL, поэтому язык согласуем через дескриптор 0, а не фиксируем.
uint16_t ch375GetUsbLangId() {
  uint8_t raw[16];
  const uint8_t len = ch375ReadStringDescriptorRaw(0, 0, raw, sizeof(raw));
  if (len >= 4) {
    for (uint8_t i = 2; i + 1 < len; i += 2) {
      const uint16_t id = raw[i] | (raw[i + 1] << 8);
      if (id == 0x0409) return 0x0409; // en-US предпочитаем, если есть
    }
    return raw[2] | (raw[3] << 8); // иначе первый поддерживаемый
  }
  return 0x0409; // не прочитался — разумный дефолт
}

// Чтение строкового дескриптора (Manufacturer/Product/SerialNumber) на
// языке ch375UsbLangId, согласованном при инициализации принтера.
bool ch375GetStringDescriptor(uint8_t index, char *out, size_t outSize) {
  out[0] = 0;
  if (index == 0) return false;
  uint8_t raw[128];
  const uint8_t len = ch375ReadStringDescriptorRaw(index, ch375UsbLangId, raw, sizeof(raw));
  if (len < 4 || raw[1] != CH375_USB_STRING_DESCRIPTOR) return false;
  // Стандартный формат: raw[0]=bLength, raw[1]=bDescriptorType, дальше
  // символы в UTF-16LE. Берём только код-пойнты до 127 (латиница/цифры —
  // этого достаточно для типичных Manufacturer/Model/SerialNumber строк).
  size_t o = 0;
  for (uint8_t i = 2; i + 1 < len && o + 1 < outSize; i += 2) {
    uint16_t ch = raw[i] | (raw[i + 1] << 8);
    out[o++] = (ch > 0 && ch < 128) ? (char)ch : '?';
  }
  out[o] = 0;
  return o > 0;
}

void ch375WrUsbData(const uint8_t *buf, uint8_t len) {
  ch375SendCommand(CH375_CMD_WR_USB_DATA7);
  ch375SendData(len);
#if CH375_FAST_BUS == 3
  // A0=DATA and bus direction=OUTPUT were established by the length byte.
  const auto timing=ch375fast::timing(getCpuFrequencyMhz());
  for(uint8_t j=0;j<len;++j)ch375FastWritePulse(buf[j],timing,timing.dataGap);
  delayMicroseconds(2); // finish data -> command turnaround conservatively
#elif CH375_FAST_BUS == 2
  // A0 is already DATA after sending the length. Keep the 1.5 us command
  // interval in the generic path; for data bytes use conservative burst
  // timing (>=0.25 us setup, >=0.25 us WR low, >=1 us after WR high).
  const uint32_t mhz=getCpuFrequencyMhz();
  const uint32_t quarter=(mhz+3)/4;
  for(uint8_t i=0;i<len;++i) {
    ch375BusWrite(buf[i]);
    uint32_t t=esp_cpu_get_cycle_count();
    while(uint32_t(esp_cpu_get_cycle_count()-t)<quarter) {}
    ch375PinWrite(CH375_WR_PIN,false);
    t=esp_cpu_get_cycle_count();
    while(uint32_t(esp_cpu_get_cycle_count()-t)<quarter) {}
    ch375PinWrite(CH375_WR_PIN,true);
    t=esp_cpu_get_cycle_count();
    while(uint32_t(esp_cpu_get_cycle_count()-t)<mhz) {}
  }
  delayMicroseconds(2);
#else
  for (uint8_t i = 0; i < len; i++) ch375SendData(buf[i]);
#endif
}

void ch375ToggleHostEndpoint(uint8_t setEndpointCommand, bool tog) {
  ch375SendCommand(setEndpointCommand);
  ch375SendData(tog ? 0xC0 : 0x80);
#if CH375_FAST_BUS == 3
  delayMicroseconds(ch375fast::endpointDelayUs); // TE3 max 4 us, 6 us margin
#else
  delayMicroseconds(10); // TE3 по даташиту: 2-4мкс максимум, запас x2-5
#endif
}

bool ch375IssueToken(uint8_t targetEndpoint, uint8_t pid, uint32_t waitMs = 20000) {
  if ((targetEndpoint & 0xF0) || (pid & 0xF0)) return false;
  ch375SendCommand(CH375_CMD_ISSUE_TOKEN);
  ch375SendData((targetEndpoint << 4) | pid);
  uint8_t status;
  // CH375 сам, аппаратно, бесконечно ретраит NAK от устройства (раздел
  // 5.11 даташита) — прерывание придёт только когда реально закончит,
  // успехом или настоящей ошибкой. Поэтому один длинный вызов ожидания,
  // а не повторная отправка ISSUE_TOKEN снаружи. Если ждать дольше waitMs,
  // ch375WaitInterrupt() сам останавливает ретраи через ABORT_NAK.
  if (!ch375WaitInterrupt(status, waitMs)) return false;
  return status == CH375_USB_INT_SUCCESS;
}

// Where the time of a print job goes: writing bytes into the CH375 over the
// parallel bus versus waiting for the USB transaction (printer NAKs included).
// Printed after every job, so bus tweaks can be judged by numbers.
struct UsbProfile {
  uint64_t packets, bytes, busUs, waitUs;
  uint32_t started, lastReport;
} usbProfile = {};

void usbProfileReset() {
  usbProfile = {};
  usbProfile.started = usbProfile.lastReport = millis();
}
void usbProfilePrint() {
  if (!usbProfile.packets) return;
  const uint32_t elapsed = millis() - usbProfile.started;
  Serial.printf("[USB] Профиль: %llu пакетов; %llu байт; запись в CH375 %llu мс (%llu мкс/пакет), ожидание USB %llu мс (%llu мкс/пакет); %lu мс всего\n",
                (unsigned long long)usbProfile.packets, (unsigned long long)usbProfile.bytes,
                (unsigned long long)(usbProfile.busUs / 1000), (unsigned long long)(usbProfile.busUs / usbProfile.packets),
                (unsigned long long)(usbProfile.waitUs / 1000), (unsigned long long)(usbProfile.waitUs / usbProfile.packets),
                (unsigned long)elapsed);
}

bool ch375DoBulkOutTransfer(uint8_t targetEndpoint, const uint8_t *buf, uint8_t len) {
  if (len > 64) return false;
  const uint32_t t0 = micros();
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7, ch375ToggleSend);
  ch375WrUsbData(buf, len);
  const uint32_t t1 = micros();
  const bool ok = ch375IssueToken(targetEndpoint, USB_PID_OUT, 20000);
  usbProfile.packets++;
  usbProfile.busUs += t1 - t0;
  usbProfile.waitUs += micros() - t1;
  if (ok) {
    ch375ToggleSend = !ch375ToggleSend;
    usbProfile.bytes += len;
  }
  if (PRINTSERVER_DEBUG && mobileIpp.busy() && uint32_t(millis() - usbProfile.lastReport) >= 5000) {
    usbProfile.lastReport = millis();
    usbProfilePrint();
  }
  return ok;
}

// Bulk IN — для чтения ответов принтера (PJL-статус). waitMs короткий и
// настраиваемый: в отличие от OUT, здесь "нет данных прямо сейчас" —
// нормальная ситуация при поллинге, а не ошибка, которую нужно ждать
// секундами.
bool ch375DoBulkInTransfer(uint8_t targetEndpoint, uint8_t *buf, uint8_t maxLen, uint8_t *actualLen, uint32_t waitMs = 300) {
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP6, ch375ToggleReceive);
  if (!ch375IssueToken(targetEndpoint, USB_PID_IN, waitMs)) return false;
  ch375ToggleReceive = !ch375ToggleReceive;
  *actualLen = ch375RdUsbDataInto(buf, maxLen);
  return true;
}

bool ch375ResetAndGetDeviceDescriptor(USBDeviceDescriptor *result) {
  if (!ch375ExecCommand(CH375_CMD_SET_USB_MODE, CH375_USB_MODE_HOST)) return false;
  uint8_t status;
  if (!ch375WaitInterrupt(status, 5000) || status != CH375_USB_INT_CONNECT) return false;

  if (!ch375ExecCommand(CH375_CMD_SET_USB_MODE, CH375_USB_MODE_HOST_RESET)) return false;
  delay(10);
  if (!ch375ExecCommand(CH375_CMD_SET_USB_MODE, CH375_USB_MODE_HOST)) return false;
  delay(100);
  if (!ch375WaitInterrupt(status, 5000) || status != CH375_USB_INT_CONNECT) return false;
  delay(200);

  if (!ch375GetDescriptor(CH375_USB_DEVICE_DESCRIPTOR)) return false;
  ch375RdUsbDataInto((uint8_t *)result, sizeof(USBDeviceDescriptor));

  return result->bLength >= 18
      && result->bDescriptorType == CH375_USB_DEVICE_DESCRIPTOR
      && result->bNumConfigurations == 1;
}

bool ch375SetAddress(uint8_t address) {
  if (address & 0b10000000) return false;
  ch375SendCommand(CH375_CMD_SET_ADDRESS);
  ch375SendData(address);
  uint8_t status;
  if (!ch375WaitInterrupt(status) || status != CH375_USB_INT_SUCCESS) return false;

  ch375SendCommand(CH375_CMD_SET_USB_ADDR);
  ch375SendData(address);
  delay(5);
  return true;
}

bool ch375GetFullConfigurationDescriptor(USBConfigurationDescriptorFull *result) {
  if (!ch375GetDescriptor(CH375_USB_CONFIGURATION_DESCRIPTOR)) return false;
  ch375RdUsbDataInto((uint8_t *)result, sizeof(USBConfigurationDescriptorFull));
  return result->configuration.bDescriptorType == CH375_USB_CONFIGURATION_DESCRIPTOR
      && result->configuration.bNumInterfaces >= 1
      && result->interface.bDescriptorType == CH375_USB_INTERFACE_DESCRIPTOR
      && result->interface.bNumEndpoints <= 4;
}

bool ch375SetConfiguration(uint8_t configuration) {
  ch375SendCommand(CH375_CMD_SET_CONFIG);
  ch375SendData(configuration);
  uint8_t status;
  if (!ch375WaitInterrupt(status)) return false;
  return status == CH375_USB_INT_SUCCESS;
}

// ==================== ГЛОБАЛЬНЫЕ ОБЪЕКТЫ ====================

WiFiServer rawServer(RAW_PORT);
WiFiServer lprServer(LPR_PORT);
WebServer configServer(80);
WiFiUDP ssdpUdp;
WiFiUDP discoveryUdp;
String printerDeviceId;
std::vector<supplydiag::Interface> supplyInterfaces;
supplydiag::Snapshot supplySnapshot;
supplydiag::HpCache hpSupplyCache;
std::string supplyProbeRaw;
String supplyProbeLabel;
uint32_t supplyProbeGeneration=0;
void handleSupplyProbe();
std::string supplyRaw;
String supplyResult="Not queried";
uint16_t supplyVid=0;
uint32_t supplyUpdated=0;
volatile uint32_t supplyGeneration=0;
pjlcap::Cache pjlCapabilities;
bool capabilityAuto=true;
uint32_t capabilityGeneration=0,capabilityAttachedAt=0,capabilityLastJob=0;
uint32_t capabilitySupplyAttempt=0;
unsigned capabilityNext=0;
bool capabilityCountRequested=false,capabilitySupplyRequested=false,capabilityAutoBlocked=false;
void capabilityTick();
void handleCapabilitySettings();
void handleCapabilities();
void handleCapabilityRead();
void handleCapabilityRaw();
uint32_t supplyCacheGeneration=0;
void handleSupplyStatus();
void handleSupplyRefresh();
smarthome::Status smartStatus();
void smartTick(bool allowUsb=true);
void smartLoad();
void handleSmartHome();
void handleSmartSave();
bool smartBle=false, smartIpp=true;
unsigned smartSeconds=10, smartMinutes=0;
uint32_t smartLastPoll=0;
smarthome::Beacon smartBeacon;
std::vector<smarthome::Marker> smartMarkers;
void handleSupplyApi();
bool ewsOutToggle=false,ewsInToggle=false;

Preferences prefs;
bool airprintEnabled = true;
String mobileProfile = "auto", mobileDuplex = "auto", mobileLanguage = "auto";

String savedSsid, savedPassword;
bool savedIsEnterprise = false;
String savedEapIdentity, savedEapUsername, savedEapPassword;
String portalPassword; // пусто = защита портала выключена
String apPassword;     // уникальный для платы, из MAC; см. makeApPassword()

volatile bool printerReady = false;
volatile bool jobInProgress = false; // печать идёт прямо сейчас — не лезем с PJL-опросом
uint8_t printerOutEndpoint = 0;
uint16_t printerOutMaxPacket = 64;
uint8_t printerInEndpoint = 0;
bool printerHasInEndpoint = false;

int printerStatusCode = -1; // last explicit PJL code, not USB status
int usbPortStatus = -1;
uint8_t printerInterfaceNumber = 0, printerInterfaceClass = 0;
String printerStatusDisplay = "";
bool printerStatusOnline = false;
unsigned long lastPjlPollMs = 0;
int pjlModelProbesLeft = 0; // сколько попыток @PJL INFO ID осталось (имя модели, если нет USB Product string)

String printerManufacturer, printerModel, printerSerial;
uint8_t printerUsbAddress = 0;

unsigned long resetButtonPressStart = 0;
unsigned long resetButtonLastReport = 0;

String ssdpUuid;
unsigned long lastSsdpNotifyMs = 0;

unsigned long totalJobsPrinted = 0;
unsigned long totalBytesPrinted = 0;

// ==================== NVS ====================

bool loadWifiCredentials() {
  prefs.begin("wifi", true);
  savedSsid = prefs.getString("ssid", "");
  savedPassword = prefs.getString("pass", "");
  savedIsEnterprise = prefs.getBool("ent", false);
  savedEapIdentity = prefs.getString("eapId", "");
  savedEapUsername = prefs.getString("eapUser", "");
  savedEapPassword = prefs.getString("eapPass", "");
  prefs.end();

  prefs.begin("portal", true);
  portalPassword = prefs.getString("pass", "");
  prefs.end();

  return savedSsid.length() > 0;
}

void saveWifiCredentials(const String &ssid, const String &pass, bool isEnterprise,
                          const String &eapId, const String &eapUser, const String &eapPass) {
  prefs.begin("wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.putBool("ent", isEnterprise);
  prefs.putString("eapId", eapId);
  prefs.putString("eapUser", eapUser);
  prefs.putString("eapPass", eapPass);
  prefs.end();
  Serial.printf("[NVS] Сохранены новые WiFi-настройки: SSID=\"%s\" enterprise=%d\n", ssid.c_str(), isEnterprise);
}

void clearWifiCredentials() {
  prefs.begin("wifi", false);
  prefs.clear();
  prefs.end();
  prefs.begin("portal", false);
  prefs.clear();
  prefs.end();
  Serial.println("[NVS] WiFi-настройки и пароль портала очищены.");
}

void savePortalPassword(const String &pass) {
  prefs.begin("portal", false);
  if (pass.length() == 0) prefs.remove("pass");
  else prefs.putString("pass", pass);
  prefs.end();
  portalPassword = pass;
}

// ==================== USB: ПОИСК ЭНДПОИНТОВ И ИНИЦИАЛИЗАЦИЯ ПРИНТЕРА ====================

bool findBulkOutEndpoint(const USBConfigurationDescriptorFull &cfg, uint8_t *epOut, uint16_t *maxPacket) {
  uint8_t count = cfg.interface.bNumEndpoints;
  if (count > 4) count = 4;
  for (uint8_t i = 0; i < count; i++) {
    const USBEndpointDescriptor &ep = cfg.endpoints[i];
    bool isOut = (ep.bEndpointAddress & 0x80) == 0;
    bool isBulk = (ep.bmAttributes & 0x03) == 0x02;
    if (isOut && isBulk) {
      // ВАЖНО: ch375IssueToken() ожидает "голый" номер эндпоинта (4 бита,
      // без старшего бита направления) — bEndpointAddress его несёт, для
      // OUT он и так 0, поэтому раньше маскирование не требовалось, но
      // для консистентности маскируем и здесь.
      *epOut = ep.bEndpointAddress & 0x0F;
      *maxPacket = ep.wMaxPacketSize;
      return true;
    }
  }
  return false;
}

bool findBulkInEndpoint(const USBConfigurationDescriptorFull &cfg, uint8_t *epIn) {
  uint8_t count = cfg.interface.bNumEndpoints;
  if (count > 4) count = 4;
  for (uint8_t i = 0; i < count; i++) {
    const USBEndpointDescriptor &ep = cfg.endpoints[i];
    bool isIn = (ep.bEndpointAddress & 0x80) != 0;
    bool isBulk = (ep.bmAttributes & 0x03) == 0x02;
    if (isIn && isBulk) {
      // ВАЖНО: та же маскировка, что и для OUT — но здесь она критична:
      // bEndpointAddress для IN несёт установленный старший бит (обычно
      // 0x81), а ch375IssueToken() отбраковывает targetEndpoint, если в
      // нём есть что-то за пределами младших 4 бит. Без маски запрос
      // проваливался ещё ДО обращения к чипу — именно поэтому PJL-ответ
      // не приходил вообще никогда.
      *epIn = ep.bEndpointAddress & 0x0F;
      return true;
    }
  }
  return false;
}

// USB Printer Class GET_DEVICE_ID, configuration index 0.
String ch375ReadPrinterDeviceId(uint8_t interfaceNum,uint8_t alternate,uint8_t mps) {
  if(mps!=8&&mps!=16&&mps!=32&&mps!=64)return "";
  uint8_t raw[1024];
  const uint8_t setup[8]={0xA1,0,0,0,alternate,interfaceNum,0,4};
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,false);
  ch375WrUsbData(setup,sizeof(setup));
  if(!ch375IssueToken(0,USB_PID_SETUP,500))return "";
  size_t got=0;bool toggle=true;
  while(got<sizeof(raw)) {
    ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP6,toggle);
    if(!ch375IssueToken(0,USB_PID_IN,500))return "";
    uint8_t packet=ch375RdUsbDataInto(raw+got,uint8_t(std::min<size_t>(64,sizeof(raw)-got)));
    got+=packet;toggle=!toggle;
    if(packet<mps)break;
  }
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,true);
  ch375WrUsbData(nullptr,0);
  if(!ch375IssueToken(0,USB_PID_OUT,500))return "";
  return String(printerdiscovery::deviceId(raw,got).c_str());
}

// Read the entire configuration through EP0, not the CH375 fixed-size GET_DESCR buffer.
size_t ch375ReadConfig(uint8_t* buf,uint16_t want,uint8_t mps) {
  if(mps!=8&&mps!=16&&mps!=32&&mps!=64)return 0;
  const uint8_t setup[8]={0x80,6,0,2,0,0,uint8_t(want),uint8_t(want>>8)};
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,false);ch375WrUsbData(setup,8);
  if(!ch375IssueToken(0,USB_PID_SETUP,500))return 0;
  size_t got=0;bool toggle=true;
  while(got<want){
    ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP6,toggle);
    if(!ch375IssueToken(0,USB_PID_IN,500))return 0;
    uint8_t n=ch375RdUsbDataInto(buf+got,uint8_t(std::min<size_t>(64,want-got)));
    got+=n;toggle=!toggle;if(n<mps)break;
  }
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,true);ch375WrUsbData(nullptr,0);
  return ch375IssueToken(0,USB_PID_OUT,500)?got:0;
}
bool initPrinter(bool verbose = true) {
  USBDeviceDescriptor devDesc;
  if (verbose) Serial.println("[USB] Сброс шины и ожидание подключения устройства...");
  if (!ch375ResetAndGetDeviceDescriptor(&devDesc)) {
    if (verbose) Serial.println("[USB] Не удалось получить Device Descriptor (таймаут или неверные данные).");
    return false;
  }
  Serial.printf("[USB] Устройство найдено: VID=%04X PID=%04X класс=%02X\n",
                devDesc.idVendor, devDesc.idProduct, devDesc.bDeviceClass);

  if (!ch375SetAddress(1)) {
    if (verbose) Serial.println("[USB] Не удалось назначить USB-адрес устройству.");
    return false;
  }
  printerUsbAddress = 1;

  // Язык строк согласуем с устройством: локализованные прошивки (русская
  // CP2025 и т.п.) могут не иметь en-US и ответить STALL на 0x0409.
  ch375UsbLangId = ch375GetUsbLangId();

  char strBuf[64];
  if (ch375GetStringDescriptor(devDesc.iManufacturer, strBuf, sizeof(strBuf))) printerManufacturer = strBuf;
  else printerManufacturer = (devDesc.idVendor == 0x03F0) ? "Hewlett-Packard" : "";
  if (ch375GetStringDescriptor(devDesc.iProduct, strBuf, sizeof(strBuf))) printerModel = strBuf;
  else if (devDesc.idVendor == 0x03F0 && devDesc.idProduct == 0x5217) printerModel = "HP Color LaserJet CP2025";
  else printerModel = (devDesc.idVendor == 0x03F0 && devDesc.idProduct == 0x3817) ? "HP LaserJet P2015 Series" : "";
  if (ch375GetStringDescriptor(devDesc.iSerialNumber, strBuf, sizeof(strBuf))) printerSerial = strBuf;
  else printerSerial = "";
  Serial.printf("[USB] Строки устройства: LANGID=%04X MFG=\"%s\" PRD=\"%s\" SN=\"%s\"\n",
                ch375UsbLangId, printerManufacturer.c_str(), printerModel.c_str(), printerSerial.c_str());

  ++supplyGeneration;supplyVid=devDesc.idVendor;
  supplyInterfaces.clear();ewsOutToggle=ewsInToggle=false;
  static uint8_t full[1024];
  size_t got=ch375ReadConfig(full,9,devDesc.bMaxPacketSize);
  if(got==9){
    uint16_t total=uint16_t(full[2]|(full[3]<<8));
    if(total>=9&&total<=sizeof(full)&&ch375ReadConfig(full,total,devDesc.bMaxPacketSize)==total)
      supplyInterfaces=supplydiag::interfaces(full,total);
  }
  for(const auto& i:supplyInterfaces) Serial.printf("[USB] Interface %u alt=%u class=%02X/%02X/%02X OUT=%02X IN=%02X\n",i.number,i.alt,i.cls,i.sub,i.proto,i.out,i.in);
  const auto* selected=supplydiag::printer(supplyInterfaces);
  USBConfigurationDescriptorFull cfgDesc={};
  if(selected){
    cfgDesc.configuration.bConfigurationValue=full[5];
    cfgDesc.interface.bInterfaceNumber=selected->number;
    cfgDesc.interface.bInterfaceClass=selected->cls;
    cfgDesc.interface.bInterfaceSubClass=selected->sub;
    cfgDesc.interface.bInterfaceProtocol=selected->proto;
    cfgDesc.interface.bAlternateSetting=selected->alt;
    cfgDesc.interface.bNumEndpoints=selected->in?2:1;
    cfgDesc.endpoints[0].bEndpointAddress=selected->out;
    cfgDesc.endpoints[0].bmAttributes=2;
    cfgDesc.endpoints[0].wMaxPacketSize=selected->outMps;
    if(selected->in){
      cfgDesc.endpoints[1].bEndpointAddress=selected->in;
      cfgDesc.endpoints[1].bmAttributes=2;
      cfgDesc.endpoints[1].wMaxPacketSize=selected->inMps;
    }
  } else if(!ch375GetFullConfigurationDescriptor(&cfgDesc)){
    Serial.println("[USB] Configuration descriptor unavailable");return false;
  }
  Serial.printf("[USB] Selected interface %u class=%02X/%02X/%02X\n",cfgDesc.interface.bInterfaceNumber,cfgDesc.interface.bInterfaceClass,cfgDesc.interface.bInterfaceSubClass,cfgDesc.interface.bInterfaceProtocol);
  if(!ch375SetConfiguration(cfgDesc.configuration.bConfigurationValue))return false;
  printerInterfaceNumber=cfgDesc.interface.bInterfaceNumber;
  printerInterfaceClass=cfgDesc.interface.bInterfaceClass;
  printerDeviceId="";
  if(printerInterfaceClass==7) printerDeviceId=ch375ReadPrinterDeviceId(printerInterfaceNumber,cfgDesc.interface.bAlternateSetting,devDesc.bMaxPacketSize);
  Serial.printf("[USB] IEEE1284 Device ID: %s\n",printerDeviceId.c_str());
  {
    auto langs=printerdiscovery::languagesFromId(printerDeviceId.c_str());
    Serial.printf("[USB] Languages (declared): %s | PCL5: %s | PCL XL: %s | PS: %s\n",
                  langs.declared.empty() ? "unknown" : langs.declared.c_str(),
                  langs.pcl5Declaration(), langs.pclXL?"yes":"not declared", langs.postscript?"yes":"not declared");
  }
  if (!findBulkOutEndpoint(cfgDesc, &printerOutEndpoint, &printerOutMaxPacket)) {
    if (verbose) Serial.println("[USB] Не найден bulk OUT эндпоинт.");
    return false;
  }
  Serial.printf("[USB] Bulk OUT эндпоинт: 0x%02X, максимальный пакет: %u байт\n",
                printerOutEndpoint, printerOutMaxPacket);

  printerHasInEndpoint = findBulkInEndpoint(cfgDesc, &printerInEndpoint);
  if (printerHasInEndpoint) {
    Serial.printf("[USB] Bulk IN эндпоинт: 0x%02X (для опроса PJL-статуса)\n", printerInEndpoint);
  } else {
    Serial.println("[USB] Bulk IN эндпоинт не найден — опрос PJL-статуса недоступен.");
  }

  ch375ToggleSend = false;
  ch375ToggleReceive = false;
  return true;
}

void markPrinterDisconnected() {
  ++supplyGeneration;
  hpSupplyCache.clear();supplySnapshot={};std::string().swap(supplyRaw);
  std::string().swap(supplyProbeRaw);supplyProbeLabel="";
  printerReady = false;
  printerHasInEndpoint = false;
  printerStatusCode = -1;
  usbPortStatus = -1;
  printerStatusDisplay = "";
  printerStatusOnline = false;
  printerManufacturer = ""; printerModel = ""; printerSerial = ""; printerDeviceId = ""; printerUsbAddress = 0;
  recomputeIdleLedState();
}

void checkPrinterConnection() {
  static unsigned long lastCheckMs = 0;
  static unsigned long lastEnumAttemptMs = 0;
  static int enumFailStreak = 0;
  static uint8_t disconnectStreak = 0;
  const unsigned long CHECK_INTERVAL_MS = 2000;
  if (millis() - lastCheckMs < CHECK_INTERVAL_MS) return;
  lastCheckMs = millis();

  bool alive = ch375CheckExist(0x5A);
  if (!printerReady || !alive) disconnectStreak = 0;
  if (alive && !printerReady) {
    // Пока принтер физически выключен, CH375 всё равно жив и отвечает —
    // без бэкоффа мы долбили бы полную энумерацию (и лог) каждые 2с
    // бесконечно. После нескольких неудач подряд разрежаем попытки и
    // логируем только первую и затем изредка, а не каждый раз.
    unsigned long retryIntervalMs = (enumFailStreak >= 3) ? 10000 : 2000;
    if (millis() - lastEnumAttemptMs < retryIntervalMs) return;
    lastEnumAttemptMs = millis();

    bool verbose = (enumFailStreak == 0) || (enumFailStreak % 18 == 0); // напоминание примерно раз в 3 минуты
    if (verbose) Serial.println("[USB] CH375 отвечает, пробуем enumeration принтера...");
    printerReady = initPrinter(verbose);
    if (printerReady) {
      Serial.println("[USB] Принтер готов.");
      enumFailStreak = 0;
      pjlModelProbesLeft = 3; // @PJL INFO ID, если USB Product string пуст
    } else {
      enumFailStreak++;
    }
    recomputeIdleLedState();
  } else if (!alive && printerReady) {
    Serial.println("[USB] Связь с CH375 потеряна — сбрасываем состояние принтера.");
    enumFailStreak = 0;
    markPrinterDisconnected();
  } else if (alive && printerReady) {
    enumFailStreak = 0;
    // CHECK_EXIST only proves the CH375 itself is alive. TEST_CONNECT tells
    // whether the printer is still on the USB bus, so a printer that was
    // switched off is noticed now instead of on the next failed transfer.
    if (ch375TestConnect() == CH375_USB_INT_DISCONNECT) {
      // A single transient disconnect indication must not reset the USB session.
      if (++disconnectStreak >= 2) {
        disconnectStreak = 0;
        Serial.println("[USB] Принтер отключён или выключен.");
        markPrinterDisconnected();
      }
    } else {
      disconnectStreak = 0;
    }
  }
}

bool sendToPrinter(const uint8_t *data, size_t len) {
  if (!printerReady) return false;
  size_t offset = 0;
  while (offset < len) {
    size_t chunk = len - offset;
    if (chunk > printerOutMaxPacket) chunk = printerOutMaxPacket;
    if (chunk > 255) chunk = 255;
    if (!ch375DoBulkOutTransfer(printerOutEndpoint, data + offset, (uint8_t)chunk)) {
      Serial.println("[USB] Ошибка bulk-передачи — прерываем задание.");
      printerReady = false;
      return false;
    }
    offset += chunk;
  }
  return true;
}

// ==================== RGB LED ====================

// Неблокирующая индикация: чистая функция без задержек, считает фазу
// мигания через millis(). Вызывается на каждой итерации loop() и внутри
// всех блокирующих циклов (ожидание WiFi, AP-портал, передача задания),
// чтобы мигание не "подвисало" вместе с остальным кодом.
void updateLed() {
  LedState effective = resetHeldOverrideLed ? LED_STATE_RESET_HELD : currentLedState;

  uint32_t color = 0;
  uint32_t altColor = 0; // если не 0 — мигание идёт между color и altColor, не гаснет совсем
  bool blink = false;
  uint32_t periodMs = 300;

  switch (effective) {
    case LED_STATE_WIFI_CONNECTING:
      color = pixel.Color(0, 255, 0);
      altColor = pixel.Color(255, 0, 0);
      blink = true; periodMs = 300;
      break;
    case LED_STATE_AP_CONFIG:
      color = pixel.Color(0, 80, 255);
      blink = true; periodMs = 400;
      break;
    case LED_STATE_WAITING_PRINTER:
      color = pixel.Color(255, 0, 0);
      blink = false;
      break;
    case LED_STATE_IDLE_READY:
      color = pixel.Color(0, 255, 0);
      blink = false;
      break;
    case LED_STATE_PRINTING:
      color = pixel.Color(0, 255, 0);
      blink = true; periodMs = 150;
      break;
    case LED_STATE_RESET_HELD:
      color = pixel.Color(255, 0, 0);
      blink = true; periodMs = 200;
      break;
    case LED_STATE_PRINTER_ERROR:
      color = pixel.Color(255, 200, 0);
      blink = true; periodMs = 350;
      break;
    case LED_STATE_OFF:
    default:
      color = 0;
      blink = false;
      break;
  }

  bool on = true;
  if (blink) on = (millis() % (periodMs * 2)) < periodMs;

  uint32_t finalColor;
  if (blink && altColor != 0) finalColor = on ? color : altColor;
  else finalColor = on ? color : 0;

  // show() streams the WS2812 frame every time; only do it when the colour
  // actually changes instead of on every loop() pass and every 512 RAW bytes.
  static uint32_t shownColor = 0xFFFFFFFF;
  if (finalColor == shownColor) return;
  shownColor = finalColor;
  pixel.setPixelColor(0, finalColor);
  pixel.show();
}

// Пересчитывает "фоновое" состояние по актуальному факту WiFi+принтера.
// Вызывается после: подключения к WiFi, изменения состояния принтера,
// обновления PJL-статуса, завершения задания печати.
bool pjlStatusIsReady(int code) {
  return code == 0 || code == 10001 || code == 10003 || code == 10023;
}

void recomputeIdleLedState() {
  if (WiFi.status() != WL_CONNECTED) return; // о подключении сигнализирует сам connectWiFi()
  if (!printerReady) { currentLedState = LED_STATE_WAITING_PRINTER; return; }
  // CP2025 10003/10023 are normal initialization/printing states.
  // Unknown/unavailable codes remain informational warnings only.
  if (usbPortStatus >= 0 && (usbPortStatus & 0x38) != 0x18) { currentLedState = LED_STATE_PRINTER_ERROR; return; }
  currentLedState = LED_STATE_IDLE_READY;
}

// Принтер готов принять новое задание: аппаратно на связи и не занят
// другим заданием прямо сейчас. PJL-статус сюда намеренно не подмешан:
// принтеры без ответа на @PJL INFO STATUS иначе не печатали бы никогда.
// Статус информационный — для LED и дашборда.
bool printerCanAcceptJob() {
  return printerReady && !jobInProgress && !mobileIpp.busy() && (usbPortStatus < 0 || (usbPortStatus & 0x38) == 0x18);
}

// ==================== PJL: ОПРОС СТАТУСА ПРИНТЕРА ====================

// Часть принтеров (напр. HP CP2025) не имеет USB Product string
// (iProduct=0) — модель через дескрипторы узнать невозможно вообще, даже
// полноценному host-стеку на ESP32-S3. Но PJL-приборы отвечают на
// @PJL INFO ID строкой вида "HP Color LaserJet CP2025" — используем её
// как фолбэк имени модели. true — модель получена.
bool queryPrinterModelViaPjl() {
  if (!printerReady || !printerHasInEndpoint || printerModel.length() > 0) return false;

  const char query[] = "\x1B%-12345X@PJL INFO ID\r\n\x1B%-12345X";
  if (!sendToPrinter((const uint8_t *)query, sizeof(query) - 1)) return false;

  // CP2025 (и ряд других HP) отвечает на INFO ID медленно, секунды — окно
  // чтения даём большое, иначе ответ останется в буфере принтера и позже
  // будет прочитан опросом STATUS как «чужой» пакет.
  String response;
  unsigned long start = millis();
  uint8_t buf[64];
  while (millis() - start < 6000) {
    uint8_t got = 0;
    if (!ch375DoBulkInTransfer(printerInEndpoint, buf, sizeof(buf), &got, 1000)) break;
    if (got == 0) break;
    for (uint8_t i = 0; i < got; i++) response += (char)buf[i];
    if (response.indexOf('\f') >= 0) break; // конец PJL-ответа
  }

  // Ответ выглядит как "@PJL INFO ID\r\n\"HP Color LaserJet CP2025\"\r\n\f"
  // — берём содержимое первых кавычек.
  int q1 = response.indexOf('"');
  if (q1 < 0) return false;
  int q2 = response.indexOf('"', q1 + 1);
  if (q2 <= q1) return false;
  String clean;
  for (int i = q1 + 1; i < q2; i++) {
    const char c = response[i];
    clean += (c >= 32 && c < 127) ? c : '?';
  }
  clean.trim();
  if (clean.length() == 0) return false;
  printerModel = clean;
  return true;
}

int lastLoggedPjlCode = -999;
String lastLoggedPjlDisplay = "\x01"; // заведомо непохоже на реальный DISPLAY

// USB Printer Class GET_PORT_STATUS (EP0 control IN).
// The CH375 sets toggles per transaction; bulk toggle variables stay unchanged.
bool ch375GetPrinterPortStatus(uint8_t &raw) {
  if (printerInterfaceClass != 7) return false;
  const uint8_t setup[8] = {0xA1, 0x01, 0, 0, printerInterfaceNumber, 0, 1, 0};
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7, false);
  ch375WrUsbData(setup, sizeof(setup));
  if (!ch375IssueToken(0, USB_PID_SETUP, 300)) return false;
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP6, true);
  if (!ch375IssueToken(0, USB_PID_IN, 300)) return false;
  uint8_t got = ch375RdUsbDataInto(&raw, 1);
  ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7, true);
  ch375WrUsbData(nullptr, 0);
  return ch375IssueToken(0, USB_PID_OUT, 300) && got == 1;
}

void pollPrinterStatus() {
  if (!printerReady || jobInProgress || mobileIpp.busy()) return;
  if (millis() - lastPjlPollMs < 5000) return;
  lastPjlPollMs = millis();
  uint8_t raw = 0;
  bool ok = ch375GetPrinterPortStatus(raw);
  int state = ok ? raw : -1;
  printerStatusOnline = ok && (raw & 0x10);
  if (state != usbPortStatus || printerStatusDisplay.length() == 0) {
    usbPortStatus = state;
    if (ok) {
      char msg[100];
      snprintf(msg, sizeof(msg), "USB GET_PORT_STATUS=0x%02X | selected=%u | no_error=%u | paper_empty=%u",
               unsigned(raw), unsigned(!!(raw & 0x10)), unsigned(!!(raw & 0x08)), unsigned(!!(raw & 0x20)));
      printerStatusDisplay = msg;
    } else printerStatusDisplay = "USB GET_PORT_STATUS unavailable (attached; status unknown)";
    Serial.println(printerStatusDisplay);
  }
  recomputeIdleLedState();
}

// Explicit diagnostic only; PJL sends bulk print data and may wake the printer.
bool queryManualPjl(String &response) {
  if (!printerReady || !printerHasInEndpoint || jobInProgress || mobileIpp.busy()) return false;
  const char query[] = "\x1B%-12345X@PJL INFO STATUS\n\x1B%-12345X";
  if (!sendToPrinter((const uint8_t *)query, sizeof(query) - 1)) return false;
  unsigned long start = millis();
  uint8_t buf[64];
  while (millis() - start < 2000) {
    uint8_t got = 0;
    if (!ch375DoBulkInTransfer(printerInEndpoint, buf, sizeof(buf), &got, 250)) break;
    if (!got) break;
    for (uint8_t i = 0; i < got; i++) response += (char)buf[i];
    if (response.indexOf('\f') >= 0 || (got < sizeof(buf) && response.indexOf("ONLINE=") >= 0)) break;
  }
  return response.length() > 0;
}

// ==================== КНОПКА СБРОСА ====================

void checkResetButton() {
  bool down = (digitalRead(RESET_BUTTON_PIN) == LOW);
  resetHeldOverrideLed = down;
  if (down) {
    if (resetButtonPressStart == 0) {
      resetButtonPressStart = millis();
      resetButtonLastReport = resetButtonPressStart;
      Serial.printf("[RESET] Кнопка нажата, удерживайте %lu с для сброса WiFi-настроек...\n",
                    (unsigned long)RESET_HOLD_MS / 1000);
    } else {
      unsigned long held = millis() - resetButtonPressStart;
      if (millis() - resetButtonLastReport > 5000) {
        resetButtonLastReport = millis();
        Serial.printf("[RESET] Удержание: %lu / %lu с\n",
                      (unsigned long)held / 1000, (unsigned long)RESET_HOLD_MS / 1000);
      }
      if (held >= RESET_HOLD_MS) {
        Serial.println("[RESET] Сброс WiFi-настроек и перезагрузка!");
        clearWifiCredentials();
        delay(300);
        ESP.restart();
      }
    }
  } else {
    resetButtonPressStart = 0;
  }
  updateLed(); // вызывается на каждой итерации loop() — LED никогда не "подвисает"
}

// ==================== WiFi ====================

// Starts (does not wait for) a connection to the saved network. Used both by
// connectWiFi() and by the setup portal when it retries in the background.
void beginStaConnection() {
  if (savedIsEnterprise) {
    esp_eap_client_set_identity((uint8_t *)savedEapIdentity.c_str(), savedEapIdentity.length());
    esp_eap_client_set_username((uint8_t *)savedEapUsername.c_str(), savedEapUsername.length());
    esp_eap_client_set_password((uint8_t *)savedEapPassword.c_str(), savedEapPassword.length());
    esp_wifi_sta_enterprise_enable();
    WiFi.begin(savedSsid.c_str());
  } else {
    WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
  }
}

bool connectWiFi() {
  if (savedSsid.length() == 0) return false;
  Serial.printf("[WiFi] Подключение к \"%s\" ...\n", savedSsid.c_str());
  currentLedState = LED_STATE_WIFI_CONNECTING;
  WiFi.mode(WIFI_STA);
  beginStaConnection();

  int retries = 30;
  while (WiFi.status() != WL_CONNECTED && retries-- > 0) {
    updateLed();
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[WiFi] Подключено. IP: %s\n", WiFi.localIP().toString().c_str());
    // Modem sleep noticeably slows TCP receive; the board is USB-powered.
    WiFi.setSleep(false);
    recomputeIdleLedState();
    return true;
  }
  Serial.println("[WiFi] Не удалось подключиться.");
  return false;
}

// ==================== SSDP / UPnP ====================

void ssdpBegin() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char uuidBuf[40];
  snprintf(uuidBuf, sizeof(uuidBuf), "38323636-4558-4530-b8a5-%02x%02x%02x%02x%02x%02x",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  ssdpUuid = String(uuidBuf);

  // Called again after every reconnect: the multicast membership belongs to
  // the old connection, so the socket is reopened on the new one.
  ssdpUdp.stop();
  ssdpUdp.beginMulticast(IPAddress(239, 255, 255, 250), SSDP_PORT);
  Serial.printf("[SSDP] Слушаю multicast 239.255.255.250:%u, UUID=%s\n", SSDP_PORT, ssdpUuid.c_str());
}

void ssdpSendNotify() {
  String notify = "NOTIFY * HTTP/1.1\r\n"
                   "HOST: 239.255.255.250:1900\r\n"
                   "CACHE-CONTROL: max-age=1800\r\n"
                   "LOCATION: http://" + WiFi.localIP().toString() + "/description.xml\r\n"
                   "SERVER: ESP32/1.0 UPnP/1.0 PrintServer/1.0\r\n"
                   "NT: upnp:rootdevice\r\n"
                   "NTS: ssdp:alive\r\n"
                   "USN: uuid:" + ssdpUuid + "::upnp:rootdevice\r\n\r\n";
  ssdpUdp.beginPacket(IPAddress(239, 255, 255, 250), SSDP_PORT);
  ssdpUdp.write((const uint8_t *)notify.c_str(), notify.length());
  ssdpUdp.endPacket();
  if(PRINTSERVER_DEBUG) Serial.println("[SSDP] Отправлен NOTIFY ssdp:alive.");
}

void ssdpLoop() {
  int packetSize = ssdpUdp.parsePacket();
  if (packetSize > 0) {
    char buf[600];
    int len = ssdpUdp.read(buf, sizeof(buf) - 1);
    if (len > 0) {
      buf[len] = 0;
      String req(buf);
      if (req.indexOf("M-SEARCH") >= 0 &&
          (req.indexOf("ssdp:all") >= 0 || req.indexOf("upnp:rootdevice") >= 0 || req.indexOf("ssdp:discover") >= 0)) {
        IPAddress remoteIp = ssdpUdp.remoteIP();
        uint16_t remotePort = ssdpUdp.remotePort();
        String resp = "HTTP/1.1 200 OK\r\n"
                       "CACHE-CONTROL: max-age=1800\r\n"
                       "EXT:\r\n"
                       "LOCATION: http://" + WiFi.localIP().toString() + "/description.xml\r\n"
                       "SERVER: ESP32/1.0 UPnP/1.0 PrintServer/1.0\r\n"
                       "ST: upnp:rootdevice\r\n"
                       "USN: uuid:" + ssdpUuid + "::upnp:rootdevice\r\n\r\n";
        ssdpUdp.beginPacket(remoteIp, remotePort);
        ssdpUdp.write((const uint8_t *)resp.c_str(), resp.length());
        ssdpUdp.endPacket();
        if(PRINTSERVER_DEBUG) Serial.printf("[SSDP] M-SEARCH от %s:%u -> отвечаю\n", remoteIp.toString().c_str(), remotePort);
      }
    }
  }
  if (millis() - lastSsdpNotifyMs > 60000) {
    lastSsdpNotifyMs = millis();
    ssdpSendNotify();
  }
}

// ==================== OLED (опционально) ====================

#ifdef ENABLE_OLED_DISPLAY
void oledInit() {
  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
  oledAvailable = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!oledAvailable) {
    Serial.println("[OLED] Дисплей не найден на I2C (0x3C) — пропускаю.");
    return;
  }
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  // The built-in Adafruit_GFX font has no Cyrillic glyphs: Latin text only.
  oled.println("CH375 Print Server");
  oled.println("Starting...");
  oled.display();
}

// Burn-in protection: a static picture is kept for OLED_IDLE_OFF_MS only.
// The panel is switched off (SSD1306 sleep, framebuffer kept) and comes back
// on by itself as soon as anything shown on it changes.
const uint32_t OLED_IDLE_OFF_MS = 5UL * 60UL * 1000UL;

void oledUpdate() {
  if (!oledAvailable) return;
  static unsigned long lastUpdateMs = 0;
  static unsigned long lastChangeMs = 0;
  static String shownText;
  static bool panelOn = true;
  if (millis() - lastUpdateMs < 1000) return;
  lastUpdateMs = millis();

  String text;
  const bool apScreen = WiFi.status() != WL_CONNECTED && (WiFi.getMode() & WIFI_AP);
  if (WiFi.status() == WL_CONNECTED) {
    text = WiFi.localIP().toString() + "\n";
  } else if (WiFi.getMode() & WIFI_AP) {
    // Setup mode: the AP password is unique per board, show it here.
    text = String("AP 192.168.4.1\nPass: ") + apPassword + "\n";
  } else {
    text = "WiFi: offline\n";
  }
  text += String("Printer: ") + (printerReady ? "ready" : "off") + "\n";
  // Never print the raw PJL DISPLAY string: it may contain Cyrillic,
  // which the built-in Adafruit_GFX font cannot render.
  if (printerReady) {
    if (usbPortStatus < 0) text += "Status: UNKNOWN\n";
    else if ((usbPortStatus & 0x38) == 0x18) text += "Status: READY\n";
    else text += "Status: ERROR\n";
  }
  // The 128x32 OLED fits four lines at text size 1.
  // AP mode already uses two lines for IP and password.
  if (!apScreen) text += String("Jobs: ") + String(totalJobsPrinted);

  if (text != shownText) {
    shownText = text;
    lastChangeMs = millis();
    oled.clearDisplay();
    oled.setCursor(0, 0);
    oled.print(text);
    oled.display();
    if (!panelOn) {
      oled.ssd1306_command(SSD1306_DISPLAYON);
      panelOn = true;
    }
  } else if (panelOn && millis() - lastChangeMs >= OLED_IDLE_OFF_MS) {
    oled.ssd1306_command(SSD1306_DISPLAYOFF);
    panelOn = false;
  }
}
#endif

// ==================== ВЕБ-ПОРТАЛ ====================

bool checkPortalAuth() {
  if (portalPassword.length() == 0) return true;
  if (!configServer.authenticate("admin", portalPassword.c_str())) {
    configServer.requestAuthentication();
    return false;
  }
  return true;
}

// CSRF guard for state-changing POSTs: a browser sends Origin (or at least
// Referer) with a form or fetch POST. If it names another host, the request
// came from some other page in the LAN, not from this portal. Requests with
// neither header (curl, scripts) are not a CSRF vector and are allowed.
bool requestFromOwnPage() {
  String origin = configServer.header("Origin");
  if (!origin.length()) origin = configServer.header("Referer");
  if (!origin.length()) return true;
  int start = origin.indexOf("://");
  if (start < 0) return false;
  start += 3;
  int end = origin.indexOf('/', start);
  String host = end < 0 ? origin.substring(start) : origin.substring(start, end);
  return host.equalsIgnoreCase(configServer.hostHeader());
}

bool checkPost() {
  if (!checkPortalAuth()) return false;
  if (!requestFromOwnPage()) {
    configServer.send(403, "text/plain", "Forbidden");
    return false;
  }
  return true;
}

// SSIDs, printer strings and PJL DISPLAY text come from outside; a quote or
// control character in them must not break the JSON.
String jsonEscape(const String &s) {
  String out;
  out.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    const char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) {
      char esc[7];
      snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)(uint8_t)c);
      out += esc;
    } else out += c;
  }
  return out;
}

const char DASHBOARD_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Print Server</title>
<style>
*{box-sizing:border-box}
body{font-family:sans-serif;max-width:900px;margin:24px auto;padding:0 16px;
     background:#0f172a;color:#e2e8f0}
header{display:flex;justify-content:space-between;align-items:flex-start;margin-bottom:18px}
h1{font-size:1.3rem;margin:0}
.sub{color:#94a3b8;font-size:.85rem;margin-top:2px}
#langBtn{background:#7f1d1d;border:none;color:#fecaca;padding:7px 16px;
         border-radius:8px;cursor:pointer;font-weight:600}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:16px}
@media (max-width:640px){.grid{grid-template-columns:1fr}}
.card{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:16px 18px}
.card h3{margin:0 0 10px;font-size:.78rem;letter-spacing:.06em;color:#94a3b8;text-transform:uppercase}
.row{display:flex;justify-content:space-between;padding:5px 0;font-size:.92rem;border-bottom:1px solid #24324a}
.row:last-child{border-bottom:none}
.row span:first-child{color:#94a3b8}
.pill{padding:2px 10px;border-radius:999px;font-size:.8rem;font-weight:600}
.pill.ok{background:#14532d;color:#4ade80}
.pill.bad{background:#450a0a;color:#f87171}
.pjl{margin-top:10px;font-size:.75rem;color:#64748b;white-space:pre-wrap;font-family:monospace}
input{width:100%;padding:9px;margin-top:6px;box-sizing:border-box;
      background:#0f172a;border:1px solid #475569;border-radius:8px;color:#e2e8f0}
button.wide{margin-top:10px;width:100%;padding:10px;background:#3b82f6;color:#fff;
       border:none;border-radius:8px;font-size:.92rem;cursor:pointer}
.hint{color:#64748b;font-size:.75rem;margin-top:6px}
.btn{display:block;width:100%;text-align:center;margin-top:10px;padding:10px;
      border-radius:8px;text-decoration:none;font-weight:600;border:none;
      font-size:.92rem;cursor:pointer;font-family:inherit}
.btn-change{background:#3b82f6;color:#fff}
.btn-reset{background:#7f1d1d;color:#fecaca}
.instructions{margin-top:16px}
.instructions .grid{grid-template-columns:1fr 1fr}
.instructions ol{padding-left:20px;font-size:.88rem;line-height:1.6}
.instructions code{background:#0f172a;padding:1px 5px;border-radius:4px}
.foot{color:#64748b;font-size:.78rem;margin-top:10px;text-align:center}
.menu-actions{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0 12px}.menu-btn,.menu-btn:visited{display:inline-block;padding:10px 14px;border:1px solid #60a5fa;border-radius:8px;background:#1d4ed8;color:#fff;text-decoration:none;font:600 .9rem system-ui;cursor:pointer}.menu-btn:hover,.menu-btn:focus-visible{background:#1e40af;outline:2px solid #93c5fd;outline-offset:2px}
</style></head><body>
<header>
  <div>
    <h1 id="title">ESP32 Print Server</h1>
    <div class="sub" id="subtitle">WiFi → USB bridge</div>
  </div>
  <button id="langBtn" onclick="toggleLang()">RU</button>
</header>

<div class="grid">
  <div class="card">
    <h3 id="l_printerCard">Printer</h3>
    <div class="row"><span id="l_status">Status</span><span id="v_pStatus">-</span></div>
    <div class="row"><span id="l_manufacturer">Manufacturer</span><span id="v_manufacturer">-</span></div>
    <div class="row"><span id="l_model">Model</span><span id="v_model">-</span></div>
    <div class="row"><span id="l_serial">Serial number</span><span id="v_serial">-</span></div>
    <div class="row"><span id="l_languages">Languages</span><span id="v_languages" style="text-align:right;max-width:65%;overflow-wrap:anywhere">-</span></div>
    <div class="row"><span id="l_ippLanguage">IPP output</span><span id="v_ippLanguage">-</span></div>
    <div class="pjl" id="v_pjlRaw"></div>
  </div>
  <div class="card">
    <h3 id="l_usbCard">USB Connection</h3>
    <div class="row"><span id="l_status2">Status</span><span id="v_uStatus">-</span></div>
    <div class="row"><span id="l_devAddr">Device address</span><span id="v_devAddr">-</span></div>
    <div class="row"><span id="l_bulkOut">Bulk OUT</span><span id="v_bulkOut">-</span></div>
    <div class="row"><span id="l_bulkIn">Bulk IN</span><span id="v_bulkIn">-</span></div>
    <div class="row"><span id="l_pktSize">Packet size</span><span id="v_pktSize">-</span></div>
  </div>
  <div class="card">
    <h3 id="l_wifiCard">Wi-Fi</h3>
    <div class="row"><span id="l_network">Network</span><span id="v_network">-</span></div>
    <div class="row"><span id="l_ip">IP address</span><span id="v_ip">-</span></div>
    <div class="row"><span id="l_mac">MAC</span><span id="v_mac">-</span></div>
    <div class="row"><span id="l_signal">Signal</span><span id="v_signal">-</span></div>
    <a class="btn btn-change" href="/wifi" id="l_changeWifiBtn">Change WiFi settings</a>
    <button class="btn btn-reset" onclick="resetWifi()" id="l_resetWifiBtn">Reset WiFi settings</button>
  </div>
  <div class="card">
    <h3 id="l_sysCard">System</h3>
    <div class="row"><span id="l_uptime">Uptime</span><span id="v_uptime">-</span></div>
    <div class="row"><span id="l_freemem">Free memory</span><span id="v_freemem">-</span></div>
    <label id="l_portalPass" style="display:block;margin-top:12px;font-size:.85rem;color:#94a3b8">Portal password</label>
    <input type="password" id="portalPassInput" placeholder="••••••••">
    <div class="hint" id="l_portalHint">Leave blank and save to remove protection. After setting it, the browser will ask for a login/password next time you open the portal (login: admin).</div>
    <button class="wide" onclick="savePortalPassword()" id="l_savePass">Save password</button>
  </div>
</div>

<div class="card instructions">
  <h3 id="l_addCard">Adding the printer on a computer</h3>
  <div class="grid">
    <div>
      <div style="font-weight:600;margin-bottom:6px" id="l_win">Windows 10 / 11</div>
      <ol id="l_winSteps"></ol>
    </div>
    <div>
      <div style="font-weight:600;margin-bottom:6px" id="l_mac">macOS</div>
      <ol id="l_macSteps"></ol>
    </div>
  </div>
  <div class="foot" id="l_footnote">Both protocols (Raw and LPR) work at the same time on this board — there is no difference in print quality.</div>
</div>

<div class="card instructions">
  <h3>Android / iOS · IPP / AirPrint</h3>
  <div class="menu-actions"><a class="menu-btn" href="/airprint"><span data-ru='AirPrint / IPP — Настройки'>AirPrint / IPP — Settings</span></a><a class="menu-btn" href="/supplies"><span data-ru='Расходники'>Supplies</span></a><a class="menu-btn" href="/capabilities"><span data-ru='Возможности принтера'>Printer capabilities</span></a><a class="menu-btn" href="/smart-home"><span data-ru='Умный дом'>Smart Home</span></a></div>
  <ol id="l_androidSteps"></ol>
</div>
<div class="foot">ESP32-C6 Print Server · )HTML" PRINTSERVER_VERSION R"HTML(</div>
<script>
const dict = {
  en: {
    androidSteps: ["Connect the phone to the same Wi-Fi network or the ESP32 access point.", "Search Android settings for Printing and enable the Default Print Service or Mopria Print Service.", "Open a document → Print → <b>{model}</b>. If discovery fails, add the printer by IP: <b>{ip}</b>.", "Choose A4, color or monochrome according to the printer capabilities, one copy and one-sided printing. Resolution: 300 or 600 dpi.", "For AirPrint, select the printer in iOS Print. Printing on Apple devices has not yet been verified. Bluetooth is not supported."],
    title:"ESP32 Print Server", subtitle:"WiFi → USB bridge", printerCard:"Printer",
    status:"Status", manufacturer:"Manufacturer", model:"Model", serial:"Serial number", languages:"Languages (CMD)", ippLanguage:"IPP output",
    usbCard:"USB Connection", status2:"Status", devAddr:"Device address", bulkOut:"Bulk OUT",
    bulkIn:"Bulk IN", pktSize:"Packet size", wifiCard:"Wi-Fi", network:"Network", ip:"IP address",
    mac:"MAC", signal:"Signal", changeWifiBtn:"Change WiFi settings", resetWifiBtn:"Reset WiFi settings",
    resetWifiConfirm:"Reset WiFi settings and restart the board? You'll need to reconnect via the setup access point.",
    sysCard:"System", uptime:"Uptime",
    freemem:"Free memory", portalPass:"Portal password",
    portalHint:"Leave blank and save to remove protection. After setting it, the browser will ask for a login/password next time you open the portal (login: admin).",
    savePass:"Save password", addCard:"Adding the printer on a computer", win:"Windows 10 / 11", mac2:"macOS",
    footnote:"Both protocols (Raw and LPR) work at the same time on this board — there is no difference in print quality.",
    ready:"Ready", notready:"Not ready", connected:"Connected", disconnected:"Disconnected",
    winSteps:[
      "First install the official driver for your printer.",
      "Settings → Bluetooth & devices → Printers & scanners → <b>Add device</b>",
      "Click <b>\"Add manually\"</b> → <b>\"Add a printer using a TCP/IP address or hostname\"</b>",
      "Device type — <b>TCP/IP Device</b>, hostname/IP — <b>{ip}</b>",
      "Protocol — <b>RAW</b> (port 9100) or <b>LPR</b> (port 515, any queue name)",
      "If Windows won't let you pick LPR directly — add it via \"Special\", protocol LPR",
      "<b>Leave SNMP status enabled.</b> Community: <b>public</b>; device index: <b>1</b>. Disable only if Windows incorrectly reports the printer offline.",
      "Select the driver matching <b>your printer model</b> (or a compatible driver recommended by the manufacturer)."
    ],
    macSteps:[
      "First install the official driver for your printer.",
      "System Settings → Printers & Scanners → <b>Add Printer</b>",
      "Switch to the <b>IP</b> tab",
      "Protocol — <b>HP Jetdirect - Socket</b> (Raw, 9100) or <b>LPD</b> (LPR, 515)",
      "Address — <b>{ip}</b>; for LPD, type any name into the \"Queue\" field",
      "Under Use, pick <b>Select Software</b> → find the driver matching your printer model."
    ]
  },
  ru: {
    androidSteps: ["Подключите телефон к той же Wi-Fi сети или точке доступа ESP32.", "В настройках Android найдите «Печать» и включите стандартную службу печати или Mopria Print Service.", "Откройте документ → Печать → <b>{model}</b>. Если принтер не найден, добавьте его по IP: <b>{ip}</b>.", "Выберите A4, цветную или чёрно-белую печать по возможностям принтера, один экземпляр и одностороннюю печать. Разрешение — 300 или 600 dpi.", "Для AirPrint выберите принтер в меню «Печать» iOS. Печать на устройствах Apple пока не проверена. Bluetooth не поддерживается."],
    title:"ESP32 Print Server", subtitle:"WiFi → USB мост", printerCard:"Принтер",
    status:"Статус", manufacturer:"Производитель", model:"Модель", serial:"Серийный номер", languages:"Языки (CMD)", ippLanguage:"Язык IPP",
    usbCard:"USB-подключение", status2:"Статус", devAddr:"Адрес устройства", bulkOut:"Bulk OUT",
    bulkIn:"Bulk IN", pktSize:"Размер пакета", wifiCard:"Wi-Fi", network:"Сеть", ip:"IP-адрес",
    mac:"MAC", signal:"Сигнал", changeWifiBtn:"Изменить настройки WiFi", resetWifiBtn:"Сбросить WiFi-настройки",
    resetWifiConfirm:"Сбросить WiFi-настройки и перезагрузить плату? Потребуется заново подключиться через точку доступа настройки.",
    sysCard:"Система", uptime:"Аптайм",
    freemem:"Свободная память", portalPass:"Пароль портала",
    portalHint:"Оставьте пустым и сохраните, чтобы убрать защиту. После установки браузер при следующем открытии портала запросит логин/пароль (логин: admin).",
    savePass:"Сохранить пароль", addCard:"Добавление принтера на компьютере", win:"Windows 10 / 11", mac2:"macOS",
    footnote:"Оба протокола (Raw и LPR) работают на этой плате одновременно — разницы в качестве печати нет.",
    ready:"Готов", notready:"Не готов", connected:"Подключен", disconnected:"Отключен",
    winSteps:[
      "Сначала установите официальный драйвер для вашего принтера.",
      "Параметры → Bluetooth и устройства → Принтеры и сканеры → <b>Добавить устройство</b>",
      "Нажмите <b>«Добавить вручную»</b> → <b>«Добавить принтер по TCP/IP-адресу или имени узла»</b>",
      "Тип устройства — <b>Устройство TCP/IP</b>, имя узла/IP — <b>{ip}</b>",
      "Протокол — <b>RAW</b> (порт 9100) или <b>LPR</b> (порт 515, любое имя очереди)",
      "Если Windows не даёт выбрать LPR напрямую — добавьте через «Особый», протокол LPR",
      "<b>Оставьте опрос состояния SNMP включённым.</b> Community: <b>public</b>; индекс устройства: <b>1</b>. Отключайте только если Windows ошибочно показывает «Не в сети».",
      "Выберите драйвер, соответствующий <b>модели вашего принтера</b> (или совместимый драйвер, рекомендованный производителем)."
    ],
    macSteps:[
      "Сначала установите официальный драйвер для вашего принтера.",
      "Системные настройки → Принтеры и сканеры → <b>Добавить принтер</b>",
      "Перейдите на вкладку <b>IP</b>",
      "Протокол — <b>HP Jetdirect - Socket</b> (Raw, 9100) или <b>LPD</b> (LPR, 515)",
      "Адрес — <b>{ip}</b>; для LPD впишите любое имя в поле «Очередь»",
      "В поле «Использовать» выберите <b>«Выбрать ПО»</b> → найдите драйвер для модели вашего принтера."
    ]
  }
};
let lang = localStorage.getItem('psLang') || 'ru';
let lastModel = '';
let lastIp = '-';

function esc(v){
  return String(v).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}
function fillSteps(listEl, steps){
  listEl.innerHTML = '';
  steps.forEach(s=>{
    const li = document.createElement('li');
    // Model comes from the printer's USB descriptor: escape before innerHTML.
    li.innerHTML = s.replace(/{model}/g, () => esc(lastModel || (lang === "ru" ? "ваш принтер" : "your printer"))).replace(/{ip}/g, () => esc(lastIp));
    listEl.appendChild(li);
  });
}

function applyLang(){
  const d = dict[lang];
  document.querySelectorAll("[data-ru]").forEach(function(e){if(!e.dataset.en)e.dataset.en=e.textContent;e.textContent=lang==="ru"?e.dataset.ru:e.dataset.en;});
  for (const key in d) {
    const el = document.getElementById('l_' + key);
    if (el && typeof d[key] === 'string') el.innerHTML = d[key];
  }
  document.getElementById('title').textContent = d.title;
  document.getElementById('subtitle').textContent = d.subtitle + ' · ' + lastIp;
  document.getElementById('langBtn').textContent = lang === 'ru' ? 'EN' : 'RU';
  fillSteps(document.getElementById('l_winSteps'), d.winSteps);
  fillSteps(document.getElementById('l_macSteps'), d.macSteps);
  fillSteps(document.getElementById('l_androidSteps'), d.androidSteps);
}

function toggleLang(){ lang = lang === 'ru' ? 'en' : 'ru'; localStorage.setItem('psLang', lang); applyLang(); }

function savePortalPassword(){
  const val = document.getElementById('portalPassInput').value;
  fetch('/portal-password', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'},
    body:'newpass=' + encodeURIComponent(val)})
    .then(()=>{ document.getElementById('portalPassInput').value=''; });
}

function resetWifi(){
  if (!confirm(dict[lang].resetWifiConfirm)) return;
  fetch('/reset-wifi', {method:'POST'});
}

function fmtUptime(s){
  const h = Math.floor(s/3600), m = Math.floor((s%3600)/60), sec = s%60;
  return h+'h '+m+'m '+sec+'s';
}

function refresh(){
  fetch('/api/status').then(r=>r.json()).then(j=>{
    const d = dict[lang];
  document.querySelectorAll("[data-ru]").forEach(function(e){if(!e.dataset.en)e.dataset.en=e.textContent;e.textContent=lang==="ru"?e.dataset.ru:e.dataset.en;});
    lastIp = j.ip; lastModel = j.model || '';
    document.getElementById('subtitle').textContent = d.subtitle + ' · ' + j.ip;

    document.getElementById('v_pStatus').innerHTML = j.printerReady && (j.usbPortStatus < 0 || (j.usbPortStatus & 56) === 24)
      ? '<span class="pill ok">'+d.ready+'</span>' : '<span class="pill bad">'+d.notready+'</span>';
    document.getElementById('v_manufacturer').textContent = j.manufacturer || '-';
    document.getElementById('v_model').textContent = j.model || '-';
    document.getElementById('v_serial').textContent = j.serial || '-';
    document.getElementById('v_languages').textContent = j.languages || '-';
    document.getElementById('v_ippLanguage').textContent = j.ippOutputLanguage || '-';
    document.getElementById('v_pjlRaw').textContent = j.printerReady
      ? j.printerStatus
      : '';

    document.getElementById('v_uStatus').innerHTML = j.printerReady
      ? '<span class="pill ok">'+d.connected+'</span>' : '<span class="pill bad">'+d.disconnected+'</span>';
    document.getElementById('v_devAddr').textContent = j.usbAddress || '-';
    document.getElementById('v_bulkOut').textContent = j.bulkOut || '-';
    document.getElementById('v_bulkIn').textContent = j.bulkIn || '-';
    document.getElementById('v_pktSize').textContent = j.packetSize ? (j.packetSize + ' bytes') : '-';

    document.getElementById('v_network').textContent = j.ssid || '-';
    document.getElementById('v_ip').textContent = j.ip;
    document.getElementById('v_mac').textContent = j.mac;
    document.getElementById('v_signal').textContent = j.rssi + ' dBm';

    document.getElementById('v_uptime').textContent = fmtUptime(j.uptime);
    document.getElementById('v_freemem').textContent = Math.round(j.freeHeap/1024) + ' KB';

    fillSteps(document.getElementById('l_winSteps'), d.winSteps);
    fillSteps(document.getElementById('l_macSteps'), d.macSteps);
  fillSteps(document.getElementById('l_androidSteps'), d.androidSteps);
  }).catch(()=>{});
}
applyLang();
refresh();
setInterval(refresh, 4000);
</script>
</body></html>
)HTML";

const char WIFI_SETUP_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>WiFi Setup</title>
<style>
body{font-family:sans-serif;max-width:360px;margin:40px auto;padding:0 16px;
     background:#0f172a;color:#e2e8f0}
header{display:flex;justify-content:space-between;align-items:flex-start;margin-bottom:16px}
h2{font-size:1.2rem;margin:0}
label{display:block;margin-top:14px;font-size:.85rem;color:#94a3b8}
input,select{width:100%;padding:10px;margin-top:6px;box-sizing:border-box;
      background:#1e293b;border:1px solid #475569;border-radius:8px;color:#e2e8f0}
button{margin-top:20px;width:100%;padding:12px;background:#3b82f6;color:#fff;
       border:none;border-radius:8px;font-size:1rem;cursor:pointer}
.chk{display:flex;align-items:center;gap:8px;margin-top:14px}
.chk input{width:auto}
#entFields{display:none}
small{color:#64748b}
#langBtn{background:#7f1d1d;border:none;color:#fecaca;padding:7px 16px;
         border-radius:8px;cursor:pointer;font-weight:600}
.menu-actions{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0 12px}.menu-btn,.menu-btn:visited{display:inline-block;padding:10px 14px;border:1px solid #60a5fa;border-radius:8px;background:#1d4ed8;color:#fff;text-decoration:none;font:600 .9rem system-ui;cursor:pointer}.menu-btn:hover,.menu-btn:focus-visible{background:#1e40af;outline:2px solid #93c5fd;outline-offset:2px}
</style></head><body>
<header>
  <h2>ESP32-C6 + CH375 Print Server</h2>
  <button id="langBtn" type="button" onclick="toggleLang()">RU</button>
</header>
<form action="/save" method="POST">
<label id="l_ssid">Network (SSID) <small id="scanStatus"></small></label>
<select id="ssidSelect" onchange="document.getElementById('ssid').value=this.value">
  <option value="" id="l_scanOpt">-- scan --</option>
</select>
<input type="text" name="ssid" id="ssid" placeholder="or type manually" required>
<label id="l_pass">Password</label><input type="password" name="pass" id="pass">
<div class="chk">
  <input type="checkbox" name="enterprise" id="enterprise" onchange="toggleEnt()">
  <label style="margin:0">WPA2-Enterprise</label>
</div>
<div id="entFields">
  <label>Identity</label><input type="text" name="eapId">
  <label id="l_eapUser">Username</label><input type="text" name="eapUser">
  <label id="l_eapPass">Enterprise password</label><input type="password" name="eapPass">
</div>
<button type="submit" id="l_submit">Save and connect</button>
</form>
<div class="card instructions">
  <h3>Android / iOS · IPP / AirPrint</h3>
  <div class="menu-actions"><a class="menu-btn" href="/airprint"><span data-ru='AirPrint / IPP — Настройки'>AirPrint / IPP — Settings</span></a><a class="menu-btn" href="/supplies"><span data-ru='Расходники'>Supplies</span></a><a class="menu-btn" href="/capabilities"><span data-ru='Возможности принтера'>Printer capabilities</span></a><a class="menu-btn" href="/smart-home"><span data-ru='Умный дом'>Smart Home</span></a></div>
  <ol id="l_androidSteps"></ol>
</div>
<script>
const dict = {
  en: {ssid:"Network (SSID)", scanOpt:"-- scan --", pass:"Password",
       eapUser:"Username", eapPass:"Enterprise password", submit:"Save and connect",
       found:" found", scanFailed:"(scan failed)", placeholder:"or type manually"},
  ru: {ssid:"Сеть (SSID)", scanOpt:"-- просканировать --", pass:"Пароль",
       eapUser:"Username", eapPass:"Enterprise-пароль", submit:"Сохранить и подключиться",
       found:" найдено", scanFailed:"(сканирование не удалось)", placeholder:"или введите вручную"}
};
let lang = localStorage.getItem('psLang') || 'ru';
let lastScanCount = null;

function applyLang(){
  const d = dict[lang];
  document.querySelectorAll("[data-ru]").forEach(function(e){if(!e.dataset.en)e.dataset.en=e.textContent;e.textContent=lang==="ru"?e.dataset.ru:e.dataset.en;});
  document.getElementById('l_ssid').innerHTML = d.ssid + ' <small id="scanStatus"></small>';
  document.getElementById('l_scanOpt').textContent = d.scanOpt;
  document.getElementById('l_pass').textContent = d.pass;
  document.getElementById('l_eapUser').textContent = d.eapUser;
  document.getElementById('l_eapPass').textContent = d.eapPass;
  document.getElementById('l_submit').textContent = d.submit;
  document.getElementById('ssid').placeholder = d.placeholder;
  document.getElementById('langBtn').textContent = lang === 'ru' ? 'EN' : 'RU';
  const statusEl = document.getElementById('scanStatus');
  if (statusEl && lastScanCount !== null) statusEl.textContent = '(' + lastScanCount + d.found + ')';
}
function toggleLang(){ lang = lang === 'ru' ? 'en' : 'ru'; localStorage.setItem('psLang', lang); applyLang(); }

function toggleEnt(){
  document.getElementById('entFields').style.display =
    document.getElementById('enterprise').checked ? 'block' : 'none';
}
applyLang();
fetch('/scan').then(r=>r.json()).then(list=>{
  const sel = document.getElementById('ssidSelect');
  lastScanCount = list.length;
  const statusEl = document.getElementById('scanStatus');
  if (statusEl) statusEl.textContent = '(' + list.length + dict[lang].found + ')';
  list.forEach(s=>{
    const opt = document.createElement('option');
    opt.value = s; opt.textContent = s;
    sel.appendChild(opt);
  });
}).catch(()=>{ const el = document.getElementById('scanStatus'); if (el) el.textContent = dict[lang].scanFailed; });
</script>
</body></html>
)HTML";

// The portal password (when set) protects every page, the WiFi setup pages
// included: otherwise anyone in the LAN could repoint the board to their own
// network. With no password set (first setup) everything stays open.
void handleRoot() {
  if (!checkPortalAuth()) return;
  if (WiFi.status() == WL_CONNECTED) {
    configServer.send(200, "text/html", FPSTR(DASHBOARD_HTML));
  } else {
    configServer.send(200, "text/html", FPSTR(WIFI_SETUP_HTML));
  }
}

void handleWifiPage() {
  if (!checkPortalAuth()) return;
  configServer.send(200, "text/html", FPSTR(WIFI_SETUP_HTML));
}

void handleScan() {
  if (!checkPortalAuth()) return;
  int n = WiFi.scanNetworks();
  String json = "[";
  for (int i = 0; i < n; i++) {
    if (i > 0) json += ",";
    json += "\"" + jsonEscape(WiFi.SSID(i)) + "\"";
  }
  json += "]";
  WiFi.scanDelete();
  configServer.send(200, "application/json", json);
}

void handleSave() {
  if (!checkPost()) return;
  String ssid = configServer.arg("ssid");
  String pass = configServer.arg("pass");
  bool enterprise = configServer.hasArg("enterprise");
  String eapId = configServer.arg("eapId");
  String eapUser = configServer.arg("eapUser");
  String eapPass = configServer.arg("eapPass");
  if (ssid.length() == 0) {
    configServer.send(400, "text/plain", "SSID не может быть пустым");
    return;
  }
  saveWifiCredentials(ssid, pass, enterprise, eapId, eapUser, eapPass);
  configServer.send(200, "text/html",
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head>"
    "<body style=\"font-family:sans-serif;background:#0f172a;color:#e2e8f0\">"
    "<h3>Сохранено. Перезагрузка...</h3></body></html>");
  delay(800);
  ESP.restart();
}

String discoveredPrinterModel() {
  auto idModel=printerdiscovery::modelFromId(printerDeviceId.c_str());
  if(!idModel.empty())return String(idModel.c_str());
  if(printerModel.length())return printerModel;
  return String(MDNS_HOST);
}

void snmpDiscoveryTrace(uint8_t op,const printerdiscovery::Oid &key,bool found) {
  if(capabilityAuto && printerReady && key.size()>=8 &&
      key[0]==1 && key[1]==3 && key[2]==6 && key[3]==1 && key[4]==2 && key[5]==1 && key[6]==43){
    const uint32_t now=millis();
    if(key[7]==10 && (pjlCapabilities.generation!=supplyGeneration ||
        pjlCapabilities.replies[3].state.empty()||uint32_t(now-pjlCapabilities.replies[3].at)>=60000))
      capabilityCountRequested=true;
    if((key[7]==11||key[7]==12) && (supplyCacheGeneration!=supplyGeneration ||
        !supplyUpdated||uint32_t(now-supplyUpdated)>=300000) &&
        (!capabilitySupplyAttempt||uint32_t(now-capabilitySupplyAttempt)>=300000))
      capabilitySupplyRequested=true;
  }
  if(PRINTSERVER_DEBUG)Serial.printf("[SNMP] %s %s -> %s\n",op==0xA0?"GET":op==0xA1?"GETNEXT":"GETBULK",
                printerdiscovery::oidText(key).c_str(),found?"OK":"not found");
}

// SNMP discovery only on trusted station LAN, no SET or printer I/O.
void pollPrinterDiscovery() {
  if(WiFi.status()!=WL_CONNECTED) return;
  int n=discoveryUdp.parsePacket();
  if(n<=0) return;
  if(n>1472) { discoveryUdp.flush(); return; }
  uint8_t packet[1472];
  int got=discoveryUdp.read(packet,n);
  if(got!=n) return;
  String actualModel=discoveredPrinterModel();
  if(PRINTSERVER_DEBUG) Serial.printf("[SNMP] RX %d bytes from %s\n",got,discoveryUdp.remoteIP().toString().c_str());
  printerdiscovery::Extra extra;
  const uint32_t generation=supplyGeneration;
  if(printerReady && pjlCapabilities.generation==generation)extra.details=&pjlCapabilities.details;
  if(printerReady && pjlCapabilities.generation==generation &&
      pjlCapabilities.replies[3].state=="complete")
    extra.countKnown=pjlcap::pageCount(pjlCapabilities.replies[3].raw,extra.pageCount);
  if(printerReady && supplyCacheGeneration==generation && supplyUpdated &&
      uint32_t(millis()-supplyUpdated)<86400000UL){
    for(const auto& l:supplySnapshot.levels){
      if(l.percent<0||l.percent>100)continue;
      if(supplyVid==0x03f0){
        const auto* cached=hpSupplyCache.find(l.name);
        if(!cached||cached->percent.stale)continue;
      }
      extra.supplies.push_back({l.name,unsigned(l.percent)});
    }
  }
  if(generation!=supplyGeneration || !printerReady)extra={};
  auto reply=printerdiscovery::respond(packet,size_t(got),{
    actualModel.c_str(), printerSerial.c_str(), printerDeviceId.c_str(),
    printerReady, (mobileIpp.busy() || jobInProgress), usbPortStatus, uint32_t(millis()/10), &extra
  },snmpDiscoveryTrace);
  if(!reply.empty()) {
    discoveryUdp.beginPacket(discoveryUdp.remoteIP(),discoveryUdp.remotePort());
    discoveryUdp.write(reply.data(),reply.size());
    int ok=discoveryUdp.endPacket(); if(PRINTSERVER_DEBUG || !ok) Serial.printf("[SNMP] TX %u bytes (%d)\n",unsigned(reply.size()),ok);
  } else if(PRINTSERVER_DEBUG) Serial.println("[SNMP] No reply: unsupported or malformed request");
}

void refreshMobilePrintProfile() {
  if (mobileIpp.busy() || jobInProgress) return;
  String actualModel=discoveredPrinterModel();
  String model=actualModel; model.toLowerCase();
  const bool cp = model.indexOf("cp2025") >= 0;
  bool color = mobileProfile == "color" || (mobileProfile == "auto" && cp);
  bool duplex = mobileDuplex == "on" || (mobileDuplex == "auto" &&
    (model.indexOf("p2015") >= 0 || model.indexOf("cp2025dn") >= 0 || model.indexOf("cp2025d") >= 0));
  if(mobileDuplex=="auto" && printerReady && pjlCapabilities.generation==supplyGeneration){
    const auto& d=pjlCapabilities.details;
    if(d.duplex)duplex=true;
    else if(d.configKnown&&d.variablesKnown)duplex=false;
  }
  static String cachedLanguageId;
  static printerdiscovery::Languages capabilities;
  if(cachedLanguageId!=printerDeviceId) {
    cachedLanguageId=printerDeviceId;
    capabilities=printerdiscovery::languagesFromId(printerDeviceId.c_str());
  }
  auto language=printerdiscovery::selectOutputLanguage(capabilities,mobileLanguage.c_str());
  // PCL5 remains the preferred legacy backend; no manufacturer restriction.
  // PCL5c explicitly declares color; generic color support is a user setting.
  if(mobileProfile=="auto" && capabilities.pcl5c) color=true;
  mobileIpp.configure(airprintEnabled, color, duplex, actualModel.c_str(), printerDeviceId.c_str(), language, capabilities.pjl);
}

void handleAirPrintSettings() {
  if (!checkPortalAuth()) return;
  String page = "<!doctype html><html><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>AirPrint / IPP</title>"
    "<style>body{background:#121820;color:#dfe8ef;font:16px system-ui;max-width:560px;margin:32px auto;padding:16px}a{color:#8ed0ff}label{display:block;margin:20px 0}select,button{padding:10px;font:inherit}.menu-actions{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0 12px}.menu-btn,.menu-btn:visited{display:inline-block;padding:10px 14px;border:1px solid #60a5fa;border-radius:8px;background:#1d4ed8;color:#fff;text-decoration:none;font:600 .9rem system-ui;cursor:pointer}.menu-btn:hover,.menu-btn:focus-visible{background:#1e40af;outline:2px solid #93c5fd;outline-offset:2px}</style>"
    "<a class='menu-btn' href='/'><span data-ru='← Панель'>← Dashboard</span></a><h1>AirPrint / IPP</h1><form action='/airprint' method='POST'><label><input type='checkbox' name='air' value='1' ";
  if (airprintEnabled) page += "checked";
  page += "> AirPrint (URF / Bonjour)</label><label><span data-ru='Цветность'>Color mode</span><br><select name='profile'>";
  for (const char* v : {"auto", "mono", "color"}) {
    page += "<option value='" + String(v) + "'";
    if (mobileProfile == v) page += " selected";
    page += strcmp(v,"auto")==0 ? " data-ru='Авто'" : strcmp(v,"mono")==0 ? " data-ru='Чёрно-белый'" : " data-ru='Цветной'";
    page += ">";
    page += strcmp(v,"auto")==0 ? "Auto" : strcmp(v,"mono")==0 ? "Monochrome" : "Color";
    page += "</option>";
  }
  page += "</select></label><label><span data-ru='Язык печати IPP'>Output language</span><br><select name='language'>";
  for(const char* v : {"auto","pcl5","pcl6","ps"}) {
    page += "<option value='" + String(v) + "'";
    if(mobileLanguage==v) page += " selected";
    if(strcmp(v,"auto")==0) page += " data-ru='Авто (PCL 5 &gt; PCL XL &gt; PS)'";
    page += ">";
    page += strcmp(v,"auto")==0 ? "Auto (PCL 5 > PCL XL > PS)" : strcmp(v,"pcl5")==0 ? "PCL 5" : strcmp(v,"pcl6")==0 ? "PCL XL (PCL 6)" : "PostScript";
    page += "</option>";
  }
  page += "</select><br><span data-ru='Выбран'>Active</span>: " + (mobileIpp.outputLanguage()==mobileprint::OutputLanguage::None?portalLabel("None","Не выбран"):String(mobileprint::outputLanguageName(mobileIpp.outputLanguage()))) +
    "<br><small><span data-ru='Авто по USB; если язык не найден, выберите поддерживаемый вручную.'>Auto uses USB command set. If none is detected, select a supported language manually.</span></small></label><label><span data-ru='Двусторонняя печать'>Duplex</span><br><select name='duplex'>";

  for (const char* v : {"auto", "off", "on"}) {
    page += "<option value='" + String(v) + "'";
    if (mobileDuplex == v) page += " selected";
    page += strcmp(v,"auto")==0 ? " data-ru='Авто'" : strcmp(v,"off")==0 ? " data-ru='Нет'" : " data-ru='Да'";
    page += ">";
    page += strcmp(v,"auto")==0 ? "Auto" : strcmp(v,"off")==0 ? "Off" : "On";
    page += "</option>";
  }
  page += "</select></label><button class='menu-btn'><span data-ru='Сохранить'>Save</span></button></form>"
    "<h2><span data-ru='Диагностика принтера'>Printer diagnostics</span></h2><p><span data-ru='Статус USB опрашивается автоматически. PJL может разбудить принтер.'>USB status is polled automatically. PJL can wake the printer.</span></p>"
    "<form action='/printer-pjl' method='POST'><button class='menu-btn'><span data-ru='Опросить PJL'>PJL status</span></button></form>"
    "<p><a class='menu-btn' href='/supplies'><span data-ru='Расходные материалы'>Supplies</span></a> <a class='menu-btn' href='/capabilities'><span data-ru='Возможности принтера'>Printer capabilities</span></a></p>";
  auto langs=printerdiscovery::languagesFromId(printerDeviceId.c_str());
  String langList=String(langs.declared.c_str());
  langList.replace("&","&amp;"); langList.replace("<","&lt;"); langList.replace(">","&gt;");
  page += "<h3><span data-ru='Языки принтера (IEEE 1284)'>Printer languages (IEEE 1284)</span></h3><p style='overflow-wrap:anywhere'>" + (langList.length()?langList:String("<span data-ru='Нет данных'>Unknown</span>")) + "</p>";
  page += "<p>PCL 5: ";
  if(langs.pcl5) page += "<span data-ru='Заявлен'>Declared</span>";
  else if(langs.pcl) page += "<span data-ru='PCL, версия не указана'>PCL, version unspecified</span>";
  else if(langs.declared.empty()) page += "<span data-ru='Нет данных'>Unknown</span>";
  else page += "<span data-ru='Не заявлен'>Not declared</span>";
  page += "</p><p>PCL XL / PCL 6: ";
  page += langs.pclXL ? "<span data-ru='Заявлен'>Declared</span>" : langs.declared.empty() ? "<span data-ru='Нет данных'>Unknown</span>" : "<span data-ru='Не заявлен'>Not declared</span>";
  page += "<br>PostScript: ";
  page += langs.postscript ? "<span data-ru='Заявлен'>Declared</span>" : langs.declared.empty() ? "<span data-ru='Нет данных'>Unknown</span>" : "<span data-ru='Не заявлен'>Not declared</span>";
  page += "</p><p><span data-ru='Данные принтера; совместимость языка проверяется печатью.'>Reported capabilities only; raster compatibility requires a print test.</span></p>";
  String id=printerDeviceId; id.replace("&","&amp;"); id.replace("<","&lt;"); id.replace(">","&gt;");
  page += "<h3><span data-ru='Идентификатор устройства IEEE 1284'>IEEE 1284 Device ID</span></h3><pre style='white-space:pre-wrap;overflow-wrap:anywhere'>" + (id.length()?id:String("<span data-ru='Нет данных'>Unavailable</span>")) + "</pre>";
  portalFinishLocale(page,nullptr);
  configServer.send(200, "text/html; charset=utf-8", page);
}

void handleAirPrintSave() {
  if (!checkPost()) return;
  if (mobileIpp.busy() || jobInProgress) { configServer.send(409, "text/plain", "Print job active"); return; }
  String p = configServer.arg("profile"), d = configServer.arg("duplex"), lang = configServer.arg("language");
  if (!(p == "auto" || p == "mono" || p == "color") || !(d == "auto" || d == "off" || d == "on") || !(lang=="auto" || lang=="pcl5" || lang=="pcl6" || lang=="ps")) {
    configServer.send(400, "text/plain", "Bad settings"); return;
  }
  airprintEnabled = configServer.hasArg("air"); mobileProfile = p; mobileDuplex = d; mobileLanguage=lang;
  prefs.begin("mobileprint", false);
  prefs.putBool("air", airprintEnabled); prefs.putString("profile", p); prefs.putString("duplex", d); prefs.putString("language",lang); prefs.end();
  refreshMobilePrintProfile();
  configServer.sendHeader("Location", "/airprint"); configServer.send(303);
}

bool collectSupplyRaw(bool canon,const supplydiag::Interface* ews,std::string& raw,const std::string& req){
  if(!canon&&!ews)return false;
  if(canon&&!printerHasInEndpoint)return false;
  if(!canon){
    if(req.empty())return false;
    for(size_t p=0;p<req.size();){
      uint8_t n=uint8_t(std::min<size_t>(ews->outMps,req.size()-p));
      ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,ewsOutToggle);
      ch375WrUsbData((const uint8_t*)req.data()+p,n);
      if(!ch375IssueToken(ews->out&15,USB_PID_OUT,1000))return false;
      ewsOutToggle=!ewsOutToggle;p+=n;
    }
    if(req.size()%ews->outMps==0){
      ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,ewsOutToggle);ch375WrUsbData(nullptr,0);
      if(!ch375IssueToken(ews->out&15,USB_PID_OUT,1000))return false;
      ewsOutToggle=!ewsOutToggle;
    }
  }
  uint32_t start=millis(),lastData=start;uint8_t buf[64];
  const char* stopReason="read limit";unsigned packets=0,zeros=0,zeroStreak=0;
  bool allFields=false;
  while(millis()-start<(canon?6000u:15000u)&&raw.size()<16384){
    uint8_t n=0;
    if(canon){
      if(!ch375DoBulkInTransfer(printerInEndpoint,buf,sizeof(buf),&n,raw.empty()?1000:300))break;
    }else{
      const uint32_t idle=millis()-lastData,limit=allFields?300u:5000u;
      if(idle>=limit){stopReason=allFields?"all CMYK fields; idle":"idle (no payload)";break;}
      ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP6,ewsInToggle);
      if(!ch375IssueToken(ews->in&15,USB_PID_IN,std::min<uint32_t>(3000,limit-idle))){
        stopReason=allFields?"all CMYK fields; IN timeout/error":"IN timeout/error";break;
      }
      ewsInToggle=!ewsInToggle;n=ch375RdUsbDataInto(buf,sizeof(buf));
    }
    if(!n){
      if(canon)break;
      ++zeros;++zeroStreak;
      const uint32_t now=millis();
      const uint32_t pause=supplydiag::ewsBackoffMs(zeroStreak,now-lastData,allFields?300u:5000u,now-start);
      if(pause)delay(pause);
      continue;
    }
    zeroStreak=0;
    ++packets;lastData=millis();
    raw.append((const char*)buf,std::min<size_t>(n,16384-raw.size()));
    if(supplydiag::complete(raw,canon)){stopReason="XML end";break;}
    if(!canon)allFields=supplydiag::hpColorFieldsComplete(raw);
  }
  if(!canon&&PRINTSERVER_DEBUG)Serial.printf("[Supplies] EWS IN: %u bytes, %u packets, %u ZLP, %lu ms, stop=%s\n",
    unsigned(raw.size()),packets,zeros,(unsigned long)(millis()-start),stopReason);
  return !raw.empty();
}

// Manual read only; no background queries or PJL/print commands.
String supplyHtmlEscape(String t){t.replace("&","&amp;");t.replace("<","&lt;");t.replace(">","&gt;");return t;}
bool supplyCacheValid(){return printerReady&&supplyCacheGeneration==supplyGeneration;}
bool isCanonSupply(){
  String id=printerDeviceId;id.toUpperCase();return supplyVid==0x04a9&&id.indexOf("IVEC")>=0;
}
void logEwsReply(const char* kind,const std::string& req,const std::string& raw){
  if(!PRINTSERVER_DEBUG)return;
  Serial.printf("[Supplies] EWS request: %s (%u bytes)\n",kind,unsigned(req.size()));
  Serial.printf("[Supplies] EWS %s\n",supplydiag::ewsSummary(raw).c_str());
  Serial.printf("[Supplies] EWS HTTP status=%d, bodyOffset=%ld, Content-Range=%s\n",
    supplydiag::httpStatus(raw),supplydiag::httpBodyOffset(raw)==std::string::npos?-1L:long(supplydiag::httpBodyOffset(raw)),supplydiag::contentRange(raw).c_str());
  if(!raw.empty()){
    Serial.printf("[Supplies] EWS head: %s\n",supplydiag::ewsSample(raw,false).c_str());
    Serial.printf("[Supplies] EWS tail: %s\n",supplydiag::ewsSample(raw,true).c_str());
  }
}
bool smartReadSupplies(){
  if(!printerReady || jobInProgress || mobileIpp.busy())return false;
  smartLastPoll=millis();
  auto generation=supplyGeneration;bool canon=isCanonSupply();
  const auto* ep=supplyVid==0x03f0?supplydiag::ews(supplyInterfaces):nullptr;
  if(supplyCacheGeneration!=generation)hpSupplyCache.clear();
  supplySnapshot={};supplyRaw.clear();supplyUpdated=0;supplyCacheGeneration=generation;
  if(!canon&&!ep)supplyResult="No compatible supplies interface detected / Интерфейс не найден";
  else{
    auto req=canon?std::string():supplydiag::hplipRequest(true);
    bool got=collectSupplyRaw(canon,ep,supplyRaw,req);
    if(!printerReady||generation!=supplyGeneration){supplyRaw.clear();return false;}
    if(got)supplySnapshot=canon?supplydiag::canon(supplyRaw):supplydiag::hp(supplyRaw);
    const char* hpKind="info_ssp.xml (HPLIP LF)";
    if(!canon&&!supplydiag::hpHasNumbers(supplySnapshot)){
      logEwsReply(hpKind,req,supplyRaw);
      // Older HP models may expose only the device-status endpoint.
      delay(100);
      supplyRaw.clear();supplySnapshot={};req=supplydiag::hplipRequest();
      hpKind="info_device_status.xml (HPLIP LF fallback)";
      got=collectSupplyRaw(false,ep,supplyRaw,req);
      if(!printerReady||generation!=supplyGeneration){supplyRaw.clear();return false;}
      if(got)supplySnapshot=supplydiag::hp(supplyRaw);
    }
    supplyResult=supplySnapshot.levels.empty()?"No valid levels / Нет данных":supplySnapshot.partial?"Partial USB reply / Неполный ответ USB":"OK";
    if(!supplySnapshot.levels.empty())supplyUpdated=millis();
    Serial.printf("[Supplies] %s: %u bytes, %u levels\n",canon?"Canon IVEC":"HP EWS",unsigned(supplyRaw.size()),unsigned(supplySnapshot.levels.size()));
    if(!canon){
      logEwsReply(hpKind,req,supplyRaw);
      if(supplydiag::hpColorFieldsComplete(supplyRaw)){
        supplyResult="All CMYK fields received";
        if(supplySnapshot.partial)supplySnapshot.detail="All cartridge values received; XML trailer incomplete.";
      }
      hpSupplyCache.update(supplySnapshot,millis());
      supplySnapshot.levels=hpSupplyCache.levels();
      supplySnapshot.partial=supplySnapshot.partial||hpSupplyCache.stale();
      if(hpSupplyCache.stale()){
        if(supplyResult=="OK")supplyResult="Partial USB reply / Неполный ответ USB";
        if(PRINTSERVER_DEBUG)Serial.println("[Supplies] Stored older field(s); not fresh USB values");
      }
    }
  }

  return true;
}
void handleSupplyRefresh(){
  if(!checkPost())return;
  if(!smartReadSupplies()){configServer.send(409,"text/plain","Printer unavailable or print job active");return;}
  configServer.sendHeader("Location","/supplies");configServer.send(303);
}
smarthome::Status smartStatus(){
  smarthome::Status st;
  st.connected=printerReady;st.port=printerReady?usbPortStatus:-1;st.running=jobInProgress || mobileIpp.busy();
  for(auto& m:smartMarkers)m.level=-2;
  if(supplyCacheValid()&&supplyUpdated&&uint32_t(millis()-supplyUpdated)<86400000UL){
    for(const auto& l:supplySnapshot.levels){
      auto it=std::find_if(smartMarkers.begin(),smartMarkers.end(),[&](const smarthome::Marker& m){return m.name==l.name;});
      if(it==smartMarkers.end()){
        smartMarkers.push_back({l.name,smarthome::color(l.name),"unknown",-2});
        it=smartMarkers.end()-1;
      }
      int level=l.percent>=0&&l.percent<=100?l.percent:-2;
      if(const auto* c=hpSupplyCache.find(l.name)){if(supplyVid==0x03f0&&c->percent.stale)level=-2;}
      it->level=level;
    }
  }
  st.markers=smartMarkers;return st;
}
smarthome::Status smartIppStatus(){auto st=smartStatus();if(!smartIpp)for(auto& m:st.markers)m.level=-2;return st;}
void smartLoad(){
  prefs.begin("smarthome",true);
  smartBle=prefs.getBool("ble",false);smartIpp=prefs.getBool("ipp",true);
  smartSeconds=constrain(prefs.getUInt("seconds",10),5u,60u);
  smartMinutes=prefs.getUInt("minutes",0);if(smartMinutes&&(smartMinutes<15||smartMinutes>120))smartMinutes=0;
  prefs.end();smartLastPoll=millis();
  mobileIpp.setTelemetry(smartIppStatus);
}
void smartTick(bool allowUsb){
  if(allowUsb&&smartMinutes&&printerReady&&!(jobInProgress || mobileIpp.busy())&&usbPortStatus>=0&&(usbPortStatus&0x38)==0x18
     && uint32_t(millis()-smartLastPoll)>=smartMinutes*60000UL)smartReadSupplies();
  static uint32_t lastTick=0;
  if((smartBle||smartBeacon.active())&&(!allowUsb||uint32_t(millis()-lastTick)>=250)){
    lastTick=millis();smartBeacon.update(smartBle,smartSeconds,smartStatus());
  }
}
void handleSmartHome(){
  if(!checkPortalAuth())return;
  String page=R"SMART(<!doctype html><html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title data-title-ru="Умный дом">Smart Home</title><style>body{font:16px system-ui;max-width:780px;margin:24px auto;padding:16px;background:#0f172a;color:#e2e8f0}a,button{display:inline-block;background:#1d4ed8;color:white;border:1px solid #60a5fa;border-radius:8px;padding:10px 14px;text-decoration:none;font:inherit;cursor:pointer}label{display:block;margin:16px 0}input{font:inherit}</style><nav><a href="/"><span data-ru="Панель">Dashboard</span></a> <a href="/supplies"><span data-ru="Расходные материалы">Supplies</span></a></nav><h2><span data-ru="Умный дом">Smart Home</span></h2><form method="post" action="/smart-home"><label><input type="checkbox" name="ipp" value="1" )SMART";
  if(smartIpp)page+="checked";
  page+="><span data-ru='Расходники через IPP'>IPP supplies</span></label><label><input type='checkbox' name='ble' value='1' ";
  if(smartBle)page+="checked";
  page+="><span data-ru='BTHome BLE (открытая рассылка)'>BTHome BLE (unencrypted broadcast)</span></label><label><span data-ru='Обновление BLE, сек (5–60)'>BLE refresh, seconds (5–60)</span> <input type='number' name='seconds' min='5' max='60' value='"+String(smartSeconds)+"'></label><label><span data-ru='Автоопрос USB, мин (0 — выкл.; 15–120)'>USB auto refresh, min (0 = off; 15–120)</span> <input type='number' name='minutes' min='0' max='120' value='"+String(smartMinutes)+"'></label><p><span data-ru='Автоопрос может разбудить принтер. IPP и BLE читают только кеш.'>Auto refresh may wake the printer. IPP and BLE only read cached values.</span></p><button><span data-ru='Сохранить'>Save</span></button></form>";
  portalFinishLocale(page,nullptr);
  configServer.send(200,"text/html; charset=utf-8",page);
}
void handleSmartSave(){
  if(!checkPost())return;
  if(!configServer.hasArg("seconds")||!configServer.hasArg("minutes")){configServer.send(400,"text/plain","Missing interval");return;}
  unsigned sec=configServer.arg("seconds").toInt(),min=configServer.arg("minutes").toInt();
  if(sec<5||sec>60||(min!=0&&(min<15||min>120))){configServer.send(400,"text/plain","Invalid interval");return;}
  smartIpp=configServer.hasArg("ipp");smartBle=configServer.hasArg("ble");
  smartSeconds=sec;smartMinutes=min;smartLastPoll=millis();
  prefs.begin("smarthome",false);prefs.putBool("ipp",smartIpp);prefs.putBool("ble",smartBle);
  prefs.putUInt("seconds",sec);prefs.putUInt("minutes",min);prefs.end();
  smartTick(false);
  configServer.sendHeader("Location","/smart-home");configServer.send(303);
}
// Probes never overwrite the real supplies cache or concatenate dynamic XML.
void handleSupplyProbe(){
  if(!checkPost())return;
  if(!printerReady||jobInProgress||mobileIpp.busy()){configServer.send(409,"text/plain","Printer unavailable or print job active");return;}
  auto generation=supplyGeneration;
  const auto* ep=supplyVid==0x03f0?supplydiag::ews(supplyInterfaces):nullptr;
  if(!ep){configServer.send(400,"text/plain","No HP EWS interface");return;}
  String kind=configServer.arg("kind");
  std::string req;
  String label;
  if(kind=="ssp"){req=supplydiag::hplipRequest(true);label="info_ssp.xml (HPLIP)";}
  else if(kind=="crlf"){req=supplydiag::request(false);label="Device status (CRLF)";}
  else if(kind=="device"){req=supplydiag::hplipRequest();label="Device status (HPLIP LF)";}
  else{configServer.send(400,"text/plain","Unknown probe");return;}
  supplyProbeRaw.clear();supplyProbeLabel=label;supplyProbeGeneration=generation;
  collectSupplyRaw(false,ep,supplyProbeRaw,req);
  if(!printerReady||generation!=supplyGeneration){supplyProbeRaw.clear();configServer.send(409,"text/plain","Printer changed");return;}
  logEwsReply(label.c_str(),req,supplyProbeRaw);
  configServer.sendHeader("Location","/supplies");configServer.send(303);
}
void handleSupplyStatus(){
  if(!checkPortalAuth())return;
  String page="<!doctype html><html><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title data-title-ru='Расходные материалы'>Supplies</title><style>body{font:16px system-ui;max-width:780px;margin:24px auto;padding:12px;background:#0f172a;color:#e2e8f0}pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#1e293b;padding:12px;border-radius:8px}progress{appearance:none;-webkit-appearance:none;width:160px;max-width:42vw;height:13px;border:1px solid #94a3b8;border-radius:4px;overflow:hidden;vertical-align:middle;background:#334155;--ink:#64748b}progress::-webkit-progress-bar{background:#334155}progress::-webkit-progress-value{background:var(--ink)}progress::-moz-progress-bar{background:var(--ink)}progress.k{--ink:#030712;border-color:#94a3b8;background:#94a3b8}progress.k::-webkit-progress-bar{background:#94a3b8}progress.c{--ink:#22d3ee}progress.m{--ink:#e879f9}progress.y{--ink:#facc15}progress.color{--ink:linear-gradient(90deg,#22d3ee,#e879f9,#facc15)}.menu-actions{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0 12px}.menu-btn,.menu-btn:visited{display:inline-block;padding:10px 14px;border:1px solid #60a5fa;border-radius:8px;background:#1d4ed8;color:#fff;text-decoration:none;font:600 .9rem system-ui;cursor:pointer}.menu-btn:hover,.menu-btn:focus-visible{background:#1e40af;outline:2px solid #93c5fd;outline-offset:2px}</style><nav class='menu-actions'><a class='menu-btn' href='/'><span data-ru='Панель'>Dashboard</span></a><a class='menu-btn' href='/airprint'>AirPrint / IPP</a></nav><h2><span data-ru='Расходные материалы'>Supplies</span></h2><form action='/supplies-refresh' method='POST'><button class='menu-btn'><span data-ru='Обновить'>Refresh</span></button></form><p><span data-ru='По умолчанию ручной опрос USB; автоопрос настраивается в «Умный дом». Может разбудить принтер.'>Manual USB read by default; auto refresh in Smart Home. May wake printer.</span></p>";
  page+="<p>"+portalStatusLabel(supplyCacheValid()?supplyResult:String("Not queried"))+"</p>";
  if(supplyCacheValid()){
    for(const auto& l:supplySnapshot.levels){
      page+=String("<p>")+portalCartridgeLabel(l.name)+": ";
      if(l.percent>=0)page+=String("<progress class='")+portalCartridgeColor(l.name)+"' max='100' value='"+l.percent+"'></progress> "+l.percent+"%";
      else page+="<span data-ru='Неизвестно'>Unknown</span>";
      if(l.pages>=0)page+=String(" &mdash; ~")+l.pages+" <span data-ru='стр.'>pages</span>";
      else if(supplySnapshot.source=="HP EWS XML"&&l.percent>=0)page+=" &mdash; <span data-ru='остаток страниц неизвестен'>page estimate unknown</span>";
      if(supplyVid==0x03f0){
        const auto* c=hpSupplyCache.find(l.name);
        if(c&&c->percent.stale)page+=String(" <span data-ru='(уровень из кэша, с: '>(cached level, s: </span>")+unsigned((millis()-c->percent.readAt)/1000)+")";
        if(c&&c->pages.stale)page+=String(" <span data-ru='(страницы из кэша, с: '>(cached pages, s: </span>")+unsigned((millis()-c->pages.readAt)/1000)+")";
      }
      page+="</p>";
    }
    if(!supplySnapshot.detail.empty())page+="<p>"+portalSupplyDetail(supplySnapshot.detail)+"</p>";
    if(!supplyRaw.empty())page+="<details><summary><span data-ru='Сырой ответ USB'>Raw USB reply</span></summary><pre>"+supplyHtmlEscape(String(supplyRaw.c_str()))+"</pre></details>";
  }
  if(printerReady&&supplyVid==0x03f0&&supplydiag::ews(supplyInterfaces)){
    page+=supplyProbeGeneration==supplyGeneration&&supplyProbeLabel.length()?"<details open>":"<details>";
    page+="<summary><span data-ru='Диагностика EWS'>EWS diagnostics</span></summary>"
      "<form class='menu-actions' action='/supplies-probe' method='POST'>"
      "<button class='menu-btn' name='kind' value='ssp'><span data-ru='Проверить SSP'>Test SSP</span></button>"
      "<button class='menu-btn' name='kind' value='crlf'><span data-ru='Проверить CRLF'>Test CRLF</span></button>";
    page+="<button class='menu-btn' name='kind' value='device'><span data-ru='Проверить Device Status'>Test Device Status</span></button>";
    page+="</form>";
    if(supplyProbeGeneration==supplyGeneration&&supplyProbeLabel.length()){
      page+="<p>"+supplyHtmlEscape(supplyProbeLabel)+"; HTTP "+supplydiag::httpStatus(supplyProbeRaw)+"</p>";
      page+="<pre>"+supplyHtmlEscape(String(supplyProbeRaw.c_str()))+"</pre>";
    }
    page+="</details>";
  }
  page+="<h3><span data-ru='Интерфейсы USB'>USB interfaces</span></h3><pre>";
  if(printerReady)for(const auto& i:supplyInterfaces){char b[110];snprintf(b,sizeof(b),"IF %u alt %u class %02X/%02X/%02X OUT %02X (%u) IN %02X (%u)\n",i.number,i.alt,i.cls,i.sub,i.proto,i.out,i.outMps,i.in,i.inMps);page+=b;}
  page+="</pre><p><a class='menu-btn' href='/api/supplies'><span data-ru='JSON'>JSON</span></a></p>";
  portalFinishLocale(page,nullptr);
  configServer.send(200,"text/html; charset=utf-8",page);
}
void handleSupplyApi(){
  if(!checkPortalAuth())return;
  bool valid=supplyCacheValid();
  String j="{\"status\":\""+jsonEscape(valid?supplyResult:String("Not queried"))+"\",\"source\":\""+jsonEscape(valid?String(supplySnapshot.source.c_str()):String(""))+"\",\"levels\":[";
  bool first=true;
  if(valid)for(const auto& l:supplySnapshot.levels){
    if(!first)j+=",";first=false;
    j+=String("{\"name\":\"")+l.name+"\",\"percent\":"+(l.percent<0?String("null"):String(l.percent))+",\"pagesRemaining\":"+(l.pages<0?String("null"):String(l.pages));
    const auto* c=supplyVid==0x03f0?hpSupplyCache.find(l.name):nullptr;
    if(c){
      j+=String(",\"percentStale\":")+(c->percent.stale?"true":"false")+",\"pagesStale\":"+(c->pages.stale?"true":"false");
      j+=String(",\"percentAgeSeconds\":")+(c->percent.value<0?String("null"):String((millis()-c->percent.readAt)/1000));
      j+=String(",\"pagesAgeSeconds\":")+(c->pages.value<0?String("null"):String((millis()-c->pages.readAt)/1000));
    }
    j+="}";
  }
  j+=String("],\"partial\":")+(valid&&supplySnapshot.partial?"true":"false")+",\"raw\":\""+jsonEscape(valid?String(supplyRaw.c_str()):String(""))+"\"";
  if(printerReady&&supplyProbeGeneration==supplyGeneration&&supplyProbeLabel.length())
    j+=",\"probe\":{\"label\":\""+jsonEscape(supplyProbeLabel)+"\",\"httpStatus\":"+String(supplydiag::httpStatus(supplyProbeRaw))+",\"raw\":\""+jsonEscape(String(supplyProbeRaw.c_str()))+"\"}";
  j+="}";
  configServer.send(200,"application/json; charset=utf-8",j);
}

bool capabilityIdle(){
  return printerReady && !jobInProgress && !mobileIpp.busy() &&
      currentLedState!=LED_STATE_PRINTING &&
      usbPortStatus>=0 && (usbPortStatus&0x38)==0x18;
}
bool capabilityPjl(){
  return printerReady && printerHasInEndpoint && printerInterfaceClass==7 &&
      printerdiscovery::languagesFromId(printerDeviceId.c_str()).pjl;
}
bool capabilityRead(int i){
  if(i<0||i>=7||!capabilityIdle()||!capabilityPjl())return false;
  const uint32_t generation=supplyGeneration;
  if(pjlCapabilities.generation!=generation)pjlCapabilities.reset(generation);
  auto& r=pjlCapabilities.replies[i];r={};r.at=millis();
  std::string command="\x1b%-12345X@PJL INFO ";
  command+=pjlcap::categories[i];command+="\r\n\x1b%-12345X";
  // A diagnostic uses the same endpoint toggles as normal printing, but a
  // shorter OUT deadline. Never reset the printer on a diagnostic failure.
  bool sent=command.size()<=printerOutMaxPacket && command.size()<=64;
  if(sent){
    ch375ToggleHostEndpoint(CH375_CMD_SET_ENDP7,ch375ToggleSend);
    ch375WrUsbData((const uint8_t*)command.data(),uint8_t(command.size()));
    sent=ch375IssueToken(printerOutEndpoint,USB_PID_OUT,1500);
    if(sent)ch375ToggleSend=!ch375ToggleSend;
  }
  const uint32_t start=millis();uint32_t last=start;
  r.state=sent?"no reply":"OUT failed";
  uint8_t buf[64];std::string body;
  constexpr size_t limit=4096;
  while(sent && printerReady && generation==supplyGeneration &&
      uint32_t(millis()-start)<4500 && uint32_t(millis()-last)<(r.raw.empty()?2500u:1000u) &&
      r.raw.size()<limit){
    uint8_t n=0;
    if(!ch375DoBulkInTransfer(printerInEndpoint,buf,sizeof(buf),&n,r.raw.empty()?1000:300)){
      r.state=r.raw.empty()?"IN timeout":"partial";break;
    }
    if(n){
      r.raw.append((const char*)buf,std::min(size_t(n),limit-r.raw.size()));
      last=millis();r.state="partial";
      if(r.raw.find('\f')!=std::string::npos && pjlcap::body(r.raw,pjlcap::categories[i],body)){
        r.state="complete";break;
      }
    }else delay(15);
  }
  if(!printerReady || generation!=supplyGeneration){pjlCapabilities.reset(supplyGeneration);return false;}
  if(PRINTSERVER_DEBUG)Serial.printf("[Capabilities] INFO %s: %u bytes, %s, %lu ms\n",pjlcap::categories[i],
      unsigned(r.raw.size()),r.state.c_str(),(unsigned long)(millis()-start));
  if(r.state=="complete" && (i==1||i==2||i==5)){
    pjlcap::Details d;
    pjlcap::parseConfig(pjlCapabilities.replies[1].raw,d);
    pjlcap::parseMemory(pjlCapabilities.replies[2].raw,d);
    pjlcap::parseVariables(pjlCapabilities.replies[5].raw,d);
    pjlCapabilities.details=std::move(d);
  }
  return r.state=="complete";
}
void capabilityTick(){
  const uint32_t now=millis(),generation=supplyGeneration;
  if(capabilityGeneration!=generation){
    capabilityGeneration=generation;capabilityAttachedAt=now;capabilityNext=0;
    capabilitySupplyAttempt=0;capabilityCountRequested=false;capabilitySupplyRequested=false;
    capabilityAutoBlocked=false;
    if(pjlCapabilities.generation!=generation)pjlCapabilities.reset(generation);
  }
  if(!capabilityAuto||!capabilityIdle()||uint32_t(now-capabilityAttachedAt)<5000 ||
     (capabilityLastJob && uint32_t(now-capabilityLastJob)<10000))return;
  if(capabilityPjl() && !capabilityAutoBlocked){
    // Each category at most once on attach; serve pending print connections
    // between commands. An unsuccessful read stops the automatic PJL sequence.
    if(capabilityNext<7){
      int i=capabilityNext++;
      if(pjlCapabilities.replies[i].state.empty()&&!capabilityRead(i))capabilityAutoBlocked=true;
      if(i==3)capabilityCountRequested=false;
      return;
    }
    const auto& count=pjlCapabilities.replies[3];
    if(!count.state.empty()&&uint32_t(now-count.at)<60000)capabilityCountRequested=false;
    if(capabilityCountRequested && (count.state.empty()||uint32_t(now-count.at)>=60000)){
      capabilityCountRequested=false;
      if(!capabilityRead(3))capabilityAutoBlocked=true;
      return;
    }
  }
  if(capabilitySupplyRequested && supplyCacheGeneration==generation && supplyUpdated &&
      uint32_t(now-supplyUpdated)<300000)capabilitySupplyRequested=false;
  // Existing compatible EWS/IVEC transport; do not query unsupported printers.
  if(capabilitySupplyRequested && (isCanonSupply() ||
      (supplyVid==0x03f0&&supplydiag::ews(supplyInterfaces)))){
    if((!supplyUpdated||supplyCacheGeneration!=generation||uint32_t(now-supplyUpdated)>=300000) &&
        (!capabilitySupplyAttempt||uint32_t(now-capabilitySupplyAttempt)>=300000)){
      capabilitySupplyRequested=false;capabilitySupplyAttempt=now;smartReadSupplies();
    }
  }
}
void handleCapabilitySettings(){
  if(!checkPortalAuth())return;
  capabilityAuto=configServer.hasArg("auto");
  prefs.begin("capability",false);prefs.putBool("auto",capabilityAuto);prefs.end();
  if(capabilityAuto){capabilityAttachedAt=millis();capabilityNext=0;capabilityAutoBlocked=false;}
  configServer.sendHeader("Location","/capabilities");configServer.send(303);
}
void handleCapabilityRead(){
  if(!checkPortalAuth())return;
  int i=pjlcap::category(configServer.arg("category").c_str());
  if(i<0){configServer.send(400,"text/plain","Unknown INFO category");return;}
  if(!capabilityIdle()||!capabilityPjl()){configServer.send(409,"text/plain","Printer not ready / PJL not declared");return;}
  capabilityRead(i);
  configServer.sendHeader("Location","/capabilities?category="+String(pjlcap::categories[i]));configServer.send(303);
}
void handleCapabilityRaw(){
  if(!checkPortalAuth())return;
  int i=pjlcap::category(configServer.arg("category").c_str());
  if(i<0){configServer.send(400,"text/plain","Unknown INFO category");return;}
  if(!printerReady || pjlCapabilities.generation!=supplyGeneration ||
      pjlCapabilities.replies[i].state.empty()){
    configServer.send(404,"text/plain","Not queried for this device");return;
  }
  const auto& r=pjlCapabilities.replies[i];
  configServer.sendHeader("X-PJL-State",r.state.c_str());
  configServer.send(200,"application/octet-stream",String(r.raw.data(),r.raw.size()));
}
void handleCapabilities(){
  if(!checkPortalAuth())return;
  if(pjlCapabilities.generation!=supplyGeneration)pjlCapabilities.reset(supplyGeneration);
  String page=R"CAP(<!doctype html><html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title data-title-ru="Возможности принтера">Printer capabilities</title><style>body{font:16px system-ui;max-width:780px;margin:24px auto;padding:12px;background:#0f172a;color:#e2e8f0}a,button{display:inline-block;background:#1d4ed8;color:#fff;border:1px solid #60a5fa;border-radius:8px;padding:10px 14px;text-decoration:none;font:inherit;cursor:pointer}form{display:inline-block;margin:4px}pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#1e293b;padding:12px;border-radius:8px}td{padding:5px}</style><nav><a href="/"><span data-ru="Панель">Dashboard</span></a> <a href="/airprint">AirPrint / IPP</a> <a href="/supplies"><span data-ru="Расходные материалы">Supplies</span></a></nav><h2><span data-ru="Возможности принтера">Printer capabilities</span></h2><p><span data-ru="Опрос PJL может разбудить принтер. Для ручного опроса дождитесь окончания физической печати.">PJL queries may wake the printer. For manual queries wait for physical printing to finish.</span></p>)CAP";
  page+="<form action='/capabilities/settings' method='POST'><label><input type='checkbox' name='auto' ";
  if(capabilityAuto)page+="checked";
  page+="><span data-ru='Автоопрос при подключении и по SNMP'>Automatic attach and SNMP refresh</span></label> <button><span data-ru='Сохранить'>Save</span></button></form>";
  if(capabilityAutoBlocked)page+="<p><span data-ru='Автоопрос PJL остановлен после ошибки; доступен ручной опрос.'>PJL auto query stopped after a failure; manual queries remain available.</span></p>";
  page+="<p>"+supplyHtmlEscape(discoveredPrinterModel())+"</p><pre>"+supplyHtmlEscape(printerDeviceId)+"</pre>";
  page+="<p><span data-ru='Память по IEEE1284'>Memory from IEEE1284</span>: ";
  auto mem=pjlcap::memoryKiB(printerDeviceId.c_str());page+=mem?String(mem)+" KiB":String("<span data-ru='Неизвестно'>Unknown</span>");page+="</p>";
  const auto& d=pjlCapabilities.details;
  auto list=[&](const std::vector<std::string>& values){String out;for(const auto& v:values){if(out.length())out+=", ";out+=supplyHtmlEscape(String(v.c_str()));}return out;};
  if(d.installedBytes)page+="<p><span data-ru='Установленная память (PJL)'>Installed memory (PJL)</span>: "+String(d.installedBytes)+" B</p>";
  if(d.availableBytes)page+="<p><span data-ru='Память PJL TOTAL / LARGEST'>PJL memory TOTAL / LARGEST</span>: "+String(d.availableBytes)+" / "+String(d.largestBytes)+" B</p>";
  if(d.configKnown){
    page+="<p><span data-ru='Входные лотки'>Input trays</span>: ";
    for(const auto& t:d.inputs)page+=supplyHtmlEscape(String(t.name.c_str())+" "+t.kind.c_str())+"; ";
    page+="</p><p><span data-ru='Выходные лотки'>Output trays</span>: ";
    for(const auto& t:d.outputs)page+=supplyHtmlEscape(String(t.name.c_str())+" "+t.kind.c_str())+"; ";
    page+="</p><p><span data-ru='Форматы бумаги'>Paper sizes</span>: "+list(d.papers)+"</p>";
    page+="<p><span data-ru='Языки печати (PJL)'>PJL languages</span>: "+list(d.languages)+"</p>";
  }
  if(d.configKnown||d.variablesKnown)page+="<p><span data-ru='Дуплекс'>Duplex</span>: "+(d.duplex?portalLabel("Declared","Заявлен"):portalLabel("Not declared","Не заявлен"))+"</p>";
  if(d.defaultDpi){page+="<p><span data-ru='Разрешение'>Resolution</span>: "+String(d.defaultDpi)+" dpi; ";for(auto dpi:d.resolutions)page+=String(dpi)+" ";page+="</p>";}
  uint32_t count=0;bool countKnown=pjlcap::pageCount(pjlCapabilities.replies[3].raw,count);
  page+="<p><span data-ru='Счётчик страниц'>Page count</span>: ";
  page+=countKnown?String(count):String("<span data-ru='Неизвестно'>Unknown</span>");page+="</p><table>";
  for(unsigned i=0;i<7;++i){
    const char* cat=pjlcap::categories[i];
    page+="<tr><td><form action='/capabilities/read' method='POST'><button name='category' value='"+String(cat)+"'>INFO "+String(cat)+"</button></form></td><td>";
    const auto& r=pjlCapabilities.replies[i];
    if(r.state.empty())page+="<span data-ru='Не запрашивалось'>Not queried</span>";
    else {
      page+=(r.state=="complete"?portalLabel("Complete","Полный ответ"):r.state=="partial"?portalLabel("Partial","Неполный ответ"):r.state=="no reply"?portalLabel("No reply","Нет ответа"):r.state=="OUT failed"?portalLabel("OUT failed","Ошибка OUT"):portalLabel("IN timeout","Таймаут IN"));
      page+=" ("+String(r.raw.size())+" B) ";
      page+="<a href='/capabilities?category="+String(cat)+"'><span data-ru='Ответ'>Reply</span></a> ";
      page+="<a href='/api/capabilities?category="+String(cat)+"'>RAW</a>";
    }
    page+="</td></tr>";
  }
  page+="</table>";
  int selected=pjlcap::category(configServer.arg("category").c_str());
  if(selected>=0 && !pjlCapabilities.replies[selected].state.empty()){
    const auto& r=pjlCapabilities.replies[selected];
    page+="<h3>INFO "+String(pjlcap::categories[selected])+"</h3><pre>";
    String raw;for(char c:r.raw){if(c=='\f')raw+="[FF]";else if(c==27)raw+="[ESC]";else if((uint8_t)c>=32||c=='\n'||c=='\r'||c=='\t')raw+=c;}
    page+=supplyHtmlEscape(raw)+"</pre>";
  }
  portalFinishLocale(page,nullptr);
  configServer.send(200,"text/html; charset=utf-8",page);
}


void handleManualPjlStatus() {
  if (!checkPost()) return;
  if (!printerReady || jobInProgress || mobileIpp.busy()) {
    configServer.send(409, "text/plain", "Printer unavailable or print job active"); return;
  }
  if (printerModel.length() == 0) queryPrinterModelViaPjl();
  String response;
  if (!queryManualPjl(response)) {
    configServer.send(503, "text/plain", "PJL response unavailable"); return;
  }
  configServer.send(200, "text/plain; charset=utf-8", response);
}

void handleApiStatus() {
  if (!checkPortalAuth()) return;
  char hexBuf[8];
  String json = "{";
  json += "\"wifiConnected\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false") + ",";
  json += "\"ssid\":\"" + jsonEscape(WiFi.SSID()) + "\",";
  json += "\"ip\":\"" + (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("-")) + "\",";
  json += "\"mac\":\"" + WiFi.macAddress() + "\",";
  json += "\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0) + ",";
  json += "\"printerReady\":" + String(printerReady ? "true" : "false") + ",";
  json += "\"manufacturer\":\"" + jsonEscape(printerManufacturer) + "\",";
  json += "\"model\":\"" + jsonEscape(printerModel) + "\",";
  json += "\"serial\":\"" + jsonEscape(printerSerial) + "\",";
  json += "\"deviceId\":\"" + jsonEscape(printerDeviceId) + "\",";
  auto langs=printerdiscovery::languagesFromId(printerDeviceId.c_str());
  json += "\"languages\":\"" + jsonEscape(String(langs.declared.c_str())) + "\",";
  json += "\"ippLanguageSetting\":\"" + jsonEscape(mobileLanguage) + "\",";
  json += "\"ippOutputLanguage\":\"" + String(mobileprint::outputLanguageName(mobileIpp.outputLanguage())) + "\",";
  json += "\"pcl5Declaration\":\"" + String(langs.pcl5Declaration()) + "\",";
  json += "\"pclXLDeclared\":" + String(langs.pclXL?"true":"false") + ",";
  json += "\"postscriptDeclared\":" + String(langs.postscript?"true":"false") + ",";
  json += "\"usbAddress\":" + String(printerUsbAddress) + ",";
  snprintf(hexBuf, sizeof(hexBuf), "0x%X", printerOutEndpoint);
  json += "\"bulkOut\":\"" + String(printerReady ? hexBuf : "") + "\",";
  snprintf(hexBuf, sizeof(hexBuf), "0x%X", printerInEndpoint | (printerHasInEndpoint ? 0x80 : 0));
  json += "\"bulkIn\":\"" + String(printerHasInEndpoint ? hexBuf : "") + "\",";
  json += "\"packetSize\":" + String(printerReady ? printerOutMaxPacket : 0) + ",";
  json += "\"printerStatus\":\"" + jsonEscape(printerStatusDisplay) + "\",";
  json += "\"printerStatusCode\":" + String(printerStatusCode) + ",";
  json += "\"usbPortStatus\":" + String(usbPortStatus) + ",";
  json += "\"printerOnline\":" + String(printerStatusOnline ? "true" : "false") + ",";
  json += "\"totalJobs\":" + String(totalJobsPrinted) + ",";
  json += "\"totalBytes\":" + String(totalBytesPrinted) + ",";
  json += "\"uptime\":" + String(millis() / 1000) + ",";
  json += "\"freeHeap\":" + String(ESP.getFreeHeap());
  json += "}";
  configServer.send(200, "application/json", json);
}

void handleDescriptionXml() {
  String ip = WiFi.localIP().toString();
  String xml = "<?xml version=\"1.0\"?>\r\n"
               "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">\r\n"
               "<specVersion><major>1</major><minor>0</minor></specVersion>\r\n"
               "<URLBase>http://" + ip + "/</URLBase>\r\n"
               "<device>\r\n"
               "<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>\r\n"
               "<friendlyName>ESP32-C6 Print Server</friendlyName>\r\n"
               "<manufacturer>DIY</manufacturer>\r\n"
               "<manufacturerURL>https://github.com</manufacturerURL>\r\n"
               "<modelName>CH375 Print Server</modelName>\r\n"
               "<modelDescription>WiFi to USB printer bridge (ESP32-C6 + CH375B)</modelDescription>\r\n"
               "<presentationURL>http://" + ip + "/</presentationURL>\r\n"
               "<UDN>uuid:" + ssdpUuid + "</UDN>\r\n"
               "</device>\r\n"
               "</root>\r\n";
  configServer.send(200, "text/xml", xml);
}

void handleSetPortalPassword() {
  if (!checkPost()) return;
  String newPass = configServer.arg("newpass");
  savePortalPassword(newPass);
  configServer.send(200, "text/plain", "OK");
}

void handleResetWifi() {
  if (!checkPost()) return;
  Serial.println("[RESET] Сброс WiFi-настроек через веб-портал, перезагрузка!");
  clearWifiCredentials();
  configServer.send(200, "text/plain", "OK");
  delay(300);
  ESP.restart();
}

void webPortalBegin() {
  // Called on every (re)connect; routes and the listener are set up once.
  static bool begun = false;
  if (begun) return;
  begun = true;
  configServer.on("/", HTTP_GET, handleRoot);
  configServer.on("/wifi", HTTP_GET, handleWifiPage);
  configServer.on("/save", HTTP_POST, handleSave);
  configServer.on("/scan", HTTP_GET, handleScan);
  configServer.on("/api/status", HTTP_GET, handleApiStatus);
  configServer.on("/airprint", HTTP_GET, handleAirPrintSettings);
  configServer.on("/airprint", HTTP_POST, handleAirPrintSave);
  configServer.on("/printer-pjl", HTTP_POST, handleManualPjlStatus);
  configServer.on("/capabilities", HTTP_GET, handleCapabilities);
  configServer.on("/capabilities/read", HTTP_POST, handleCapabilityRead);
  configServer.on("/capabilities/settings", HTTP_POST, handleCapabilitySettings);
  configServer.on("/api/capabilities", HTTP_GET, handleCapabilityRaw);
  configServer.on("/smart-home", HTTP_GET, handleSmartHome);
  configServer.on("/smart-home", HTTP_POST, handleSmartSave);
  configServer.on("/supplies", HTTP_GET, handleSupplyStatus);
  configServer.on("/supplies-refresh", HTTP_POST, handleSupplyRefresh);
  configServer.on("/supplies-probe", HTTP_POST, handleSupplyProbe);
  configServer.on("/api/supplies", HTTP_GET, handleSupplyApi);
  configServer.on("/description.xml", HTTP_GET, handleDescriptionXml);
  configServer.on("/portal-password", HTTP_POST, handleSetPortalPassword);
  configServer.on("/reset-wifi", HTTP_POST, handleResetWifi);
  // Needed by requestFromOwnPage(); WebServer keeps only collected headers.
  static const char *headerKeys[] = {"Origin", "Referer"};
  configServer.collectHeaders(headerKeys, 2);
  configServer.begin();
  Serial.println("[Portal] Веб-портал запущен (работает постоянно).");
}

// Unique per board, so a neighbour cannot join the setup AP with a password
// printed in every copy of this sketch: last 8 hex digits of the factory MAC.
void makeApPassword() {
  const uint64_t mac = ESP.getEfuseMac();
  char buf[9];
  snprintf(buf, sizeof(buf), "%08lX", (unsigned long)((mac >> 16) & 0xFFFFFFFFUL));
  apPassword = buf;
}

void servePrintClients();
void serveLprClients();

// Everything bound to the home network: started after the first connection
// and again after every reconnect (mDNS and SSDP belong to the old link).
void startNetworkServices() {
  MDNS.end();
  if (MDNS.begin(MDNS_HOST)) {
    MDNS.addService("http", "tcp", 80);
    mobileIpp.advertise(MDNS_HOST);
    Serial.printf("[mDNS] Доступно как %s.local\n", MDNS_HOST);
  }
  webPortalBegin();
  ssdpBegin();
  discoveryUdp.stop();
  Serial.printf("[SNMP] UDP 161 listen: %s\n",discoveryUdp.begin(161)?"OK":"FAILED");
  rawServer.begin();   // no-op when already listening
  lprServer.begin();
  mobileIpp.begin();
}

// Setup access point. Returns when the saved network is reachable again:
// it runs AP+STA and retries the saved network in the background, so a
// router reboot no longer leaves the board in AP mode until power-off.
void startConfigPortal() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, apPassword.c_str());
  WiFi.setSleep(false);
  rawServer.begin();
  lprServer.begin();
  mobileIpp.begin();
  MDNS.end();
  if (MDNS.begin(MDNS_HOST)) {
    MDNS.addService("http", "tcp", 80);
    mobileIpp.advertise(MDNS_HOST);
  }
  Serial.printf("[AP] Точка доступа \"%s\", пароль %s, адрес 192.168.4.1\n", AP_SSID, apPassword.c_str());
  currentLedState = LED_STATE_AP_CONFIG;
  webPortalBegin();

  unsigned long lastAttemptMs = millis(); // connectWiFi() has just failed
  bool attempting = false;
  while (true) {
    configServer.handleClient();
    checkResetButton(); // также обновляет LED каждую итерацию
    checkPrinterConnection();
    pollPrinterStatus();
    refreshMobilePrintProfile();
    mobileIpp.poll();
    smartTick();
    servePrintClients();
    serveLprClients();
    capabilityTick();
#ifdef ENABLE_OLED_DISPLAY
    oledUpdate();
#endif

    if (savedSsid.length()) {
      const bool busy = jobInProgress || mobileIpp.busy();
      if (!attempting) {
        // Joining the router switches the AP to the router's channel and
        // drops AP clients for a moment: never during a print job.
        if (!busy && millis() - lastAttemptMs > STA_RETRY_INTERVAL_MS) {
          Serial.printf("[WiFi] Пробую снова подключиться к \"%s\"...\n", savedSsid.c_str());
          beginStaConnection();
          attempting = true;
          lastAttemptMs = millis();
        }
      } else if (WiFi.status() == WL_CONNECTED) {
        // A job that started on the AP during the attempt finishes there first.
        if (!busy) {
          Serial.printf("[WiFi] Сеть снова доступна, IP: %s. Выключаю точку доступа.\n",
                        WiFi.localIP().toString().c_str());
          mobileIpp.abort();           // closes idle IPP sockets of AP clients
          WiFi.softAPdisconnect(true); // back to plain STA mode
          WiFi.setSleep(false);
          recomputeIdleLedState();
          return;
        }
      } else if (millis() - lastAttemptMs > STA_RETRY_WINDOW_MS) {
        // Stop the background STA retries so the AP channel stays stable.
        WiFi.disconnect(false);
        attempting = false;
        lastAttemptMs = millis();
      }
    }
    delay(2);
  }
}

// ==================== TCP: RAW ====================

void handleRawClient(WiFiClient &client) {
  Serial.printf("[RAW] Клиент подключился: %s\n", client.remoteIP().toString().c_str());
  jobInProgress = true;smartTick(false);
  currentLedState = LED_STATE_PRINTING;
  unsigned long jobStartMs = millis();
  unsigned long lastDataMs = jobStartMs;
  size_t jobBytes = 0;
  uint8_t buf[512];
  usbProfileReset();

  while (true) {
    int avail = client.available();
    if (avail > 0) {
      int toRead = avail > (int)sizeof(buf) ? (int)sizeof(buf) : avail;
      int n = client.read(buf, toRead);
      if (n <= 0) break;
      jobBytes += n;
      if (!sendToPrinter(buf, n)) {
        Serial.println("[RAW] Ошибка отправки на принтер — прерываем задание.");
        break;
      }
      lastDataMs = millis();
      updateLed();
      continue;
    }
    if (!client.connected()) break;
    if (millis() - lastDataMs > JOB_IDLE_TIMEOUT_MS) {
      Serial.println("[RAW] Клиент молчит 60 с — закрываю соединение.");
      break;
    }
    updateLed();
    delay(1);
  }
  client.stop();

  if (printerReady) {
    if (ch375DoBulkOutTransfer(printerOutEndpoint, nullptr, 0)) {
      Serial.println("[RAW] Отправлен завершающий пакет нулевой длины (ZLP).");
    } else {
      Serial.println("[RAW] Не удалось отправить ZLP — принтер может не завершить задание.");
    }
  }

  unsigned long elapsedMs = millis() - jobStartMs;
  float kbPerSec = elapsedMs > 0 ? (jobBytes / 1024.0f) / (elapsedMs / 1000.0f) : 0;
  Serial.printf("[RAW] Клиент отключился. Job: %u байт.\n", (unsigned)jobBytes);
  Serial.printf("[RAW] Время передачи: %lu мс (%.1f КБ/с).\n", elapsedMs, kbPerSec);
  usbProfilePrint();

  if (jobBytes > 0) { totalJobsPrinted++; totalBytesPrinted += jobBytes; }
  jobInProgress = false; capabilityLastJob=millis();
  recomputeIdleLedState();
}

void servePrintClients() {
  WiFiClient client = rawServer.available();
  if (!client) return;
  if (!printerCanAcceptJob()) {
    Serial.println("[RAW] Принтер не готов принять задание (не подключен/занят/ошибка) — отклоняю соединение.");
    client.stop();
    return;
  }
  handleRawClient(client);
}

// ==================== TCP: LPR/LPD (порт 515) ====================

bool lprReadLine(WiFiClient &client, String &line, uint32_t timeoutMs = 5000) {
  line = "";
  unsigned long start = millis();
  while (millis() - start < timeoutMs) {
    if (client.available()) {
      char c = client.read();
      if (c == '\n') return true;
      line += c;
    } else {
      if (!client.connected()) return false;
      delay(1);
    }
  }
  return false;
}

void lprSendAck(WiFiClient &client) {
  uint8_t zero = 0;
  client.write(&zero, 1);
}

void handleLprClient(WiFiClient &client) {
  Serial.printf("[LPR] Клиент подключился: %s\n", client.remoteIP().toString().c_str());
  jobInProgress = true;smartTick(false);
  currentLedState = LED_STATE_PRINTING;

  int cmd = -1;
  {
    unsigned long start = millis();
    while (millis() - start < 3000 && !client.available()) {
      if (!client.connected()) { client.stop(); jobInProgress = false; capabilityLastJob=millis(); return; }
      delay(1);
    }
    if (client.available()) cmd = client.read();
  }
  if (cmd != 0x02) {
    client.stop();
    jobInProgress = false; capabilityLastJob=millis();
    return;
  }
  String queue;
  lprReadLine(client, queue);
  Serial.printf("[LPR] Очередь: \"%s\"\n", queue.c_str());
  lprSendAck(client);

  size_t totalJobBytes = 0;
  // Any wait below gives up after JOB_IDLE_TIMEOUT_MS without data, so a
  // silent client cannot block loop() forever.
  unsigned long lastDataMs = millis();
  usbProfileReset();

  while (client.connected() || client.available()) {
    updateLed();
    if (!client.available()) {
      if (!client.connected()) break;
      if (millis() - lastDataMs > JOB_IDLE_TIMEOUT_MS) {
        Serial.println("[LPR] Клиент молчит 60 с — закрываю соединение.");
        break;
      }
      delay(1);
      continue;
    }
    int sub = client.read();
    lastDataMs = millis();
    if (sub == 0x01) {
      Serial.println("[LPR] Клиент запросил abort.");
      break;
    }
    if (sub != 0x02 && sub != 0x03) break;

    String header;
    if (!lprReadLine(client, header)) break;
    int sp = header.indexOf(' ');
    long declaredSize = sp > 0 ? header.substring(0, sp).toInt() : -1;

    if (sub == 0x02) {
      // Control file — нам не нужно его содержимое, просто вычитываем и отбрасываем.
      Serial.printf("[LPR] Control file, размер=%ld: %s\n", declaredSize, header.c_str());
      lprSendAck(client);
      long remaining = declaredSize;
      uint8_t buf[256];
      while (remaining > 0) {
        if (!client.available()) {
          if (!client.connected()) break;
          if (millis() - lastDataMs > JOB_IDLE_TIMEOUT_MS) break;
          delay(1);
          continue;
        }
        int toRead = remaining < (long)sizeof(buf) ? (int)remaining : (int)sizeof(buf);
        int n = client.read(buf, toRead);
        if (n <= 0) break;
        remaining -= n;
        lastDataMs = millis();
      }
      unsigned long tstart = millis();
      while (millis() - tstart < 500) {
        if (client.available()) { client.read(); break; }
        if (!client.connected()) break;
        delay(1);
      }
      lprSendAck(client);
    } else {
      // Data file — реальное задание печати. Windows LPR-клиент печально
      // известен тем, что может врать про размер (шлёт огромное число,
      // не зная реальный объём заранее) — поэтому не доверяем размеру
      // слепо: если он выглядит неправдоподобно большим, переключаемся
      // в потоковый режим (льём до отключения клиента), и каждый кусок
      // сразу уходит в принтер, а не после накопления целого чанка.
      Serial.printf("[LPR] Data file (задание печати), размер=%ld: %s\n", declaredSize, header.c_str());
      lprSendAck(client);

      bool streaming = (declaredSize <= 0) || (declaredSize > 100L * 1024 * 1024);
      long remaining = declaredSize;
      size_t received = 0;
      uint8_t buf[512];
      while (true) {
        if (!client.available()) {
          if (!client.connected()) break;
          if (!streaming && remaining <= 0) break;
          if (millis() - lastDataMs > JOB_IDLE_TIMEOUT_MS) {
            Serial.println("[LPR] Данные не приходят 60 с — прерываю приём.");
            break;
          }
          delay(1);
          continue;
        }
        int want = streaming ? (int)sizeof(buf) : (remaining < (long)sizeof(buf) ? (int)remaining : (int)sizeof(buf));
        if (want <= 0) break;
        int n = client.read(buf, want);
        if (n <= 0) break;
        received += n;
        totalJobBytes += n;
        lastDataMs = millis();
        if (!streaming) remaining -= n;
        if (!sendToPrinter(buf, n)) {
          Serial.println("[LPR] Ошибка отправки на принтер — прерываем задание.");
          break;
        }
        if (!streaming && remaining <= 0) break;
      }
      Serial.printf("[LPR] Data file принят: %u байт.\n", (unsigned)received);

      unsigned long tstart = millis();
      while (millis() - tstart < 500) {
        if (client.available()) { client.read(); break; }
        if (!client.connected()) break;
        delay(1);
      }
      lprSendAck(client);
    }
  }

  if (printerReady) {
    ch375DoBulkOutTransfer(printerOutEndpoint, nullptr, 0);
  }
  client.stop();
  jobInProgress = false; capabilityLastJob=millis();
  recomputeIdleLedState();
  Serial.printf("[LPR] Job завершён. Байт задания печати: %u\n", (unsigned)totalJobBytes);
  usbProfilePrint();
  Serial.println("[LPR] Соединение закрыто.");

  if (totalJobBytes > 0) { totalJobsPrinted++; totalBytesPrinted += totalJobBytes; }
}

void serveLprClients() {
  WiFiClient client = lprServer.available();
  if (!client) return;
  if (!printerCanAcceptJob()) {
    client.stop();
    return;
  }
  handleLprClient(client);
}

bool mobileWrite(const uint8_t *data, size_t len) { return sendToPrinter(data, len); }
bool mobileReady() { return printerReady && !jobInProgress && (usbPortStatus < 0 || (usbPortStatus & 0x38) == 0x18); }
bool mobileFlush() {
  return printerReady && ch375DoBulkOutTransfer(printerOutEndpoint, nullptr, 0);
}
void mobileActivity(bool active) {
  jobInProgress = active;
  if (active) { usbProfileReset(); currentLedState = LED_STATE_PRINTING; }
  else { capabilityLastJob=millis(); usbProfilePrint(); recomputeIdleLedState(); }
}

// ==================== SETUP / LOOP ====================

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n\n=== ESP32-C6 + CH375B Print Server (параллельный режим) ===");

  pinMode(RESET_BUTTON_PIN, INPUT_PULLUP);
  pinMode(CH375_INT_PIN, INPUT_PULLUP);

#if CH375_FAST_BUS
  ch375FastBusInit();
  Serial.printf("[USB] CH375_FAST_BUS=%d\n",CH375_FAST_BUS);
#if CH375_FAST_BUS == 3
  Serial.printf("[USB] Mode 3 timing: CPU=%u MHz, setup=%u ns, pulse=%u ns, data gap=%u ns, cmd gap=%u ns\n",unsigned(getCpuFrequencyMhz()),unsigned(ch375fast::setupNs),unsigned(ch375fast::pulseNs),unsigned(ch375fast::dataGapNs),unsigned(ch375fast::commandGapNs));
#endif
#endif
  makeApPassword();
  Serial.printf("[AP] Пароль точки доступа настройки \"%s\": %s\n", AP_SSID, apPassword.c_str());

  pixel.begin();
  pixel.setBrightness(60);
  pixel.show(); // гасим на всякий случай перед стартом

  pinMode(CH375_A0_PIN, OUTPUT);
  digitalWrite(CH375_A0_PIN, LOW);
  pinMode(CH375_RD_PIN, OUTPUT);
  digitalWrite(CH375_RD_PIN, HIGH);
  pinMode(CH375_WR_PIN, OUTPUT);
  digitalWrite(CH375_WR_PIN, HIGH);
  ch375BusSetInput();

  // RST of the CH375 module is an output, not an input: the chip resets
  // itself on power-up, so there is nothing to drive here.
  delay(100);

#ifdef ENABLE_OLED_DISPLAY
  oledInit();
#endif

  Serial.println("[USB] Проверяем связь с CH375 (параллельный режим)...");
  {
    uint8_t testByte = 0x5A;
    ch375SendCommand(CH375_CMD_CHECK_EXIST);
    ch375SendData(testByte);
    uint8_t resp = ch375Receive();
    if (resp == (uint8_t)(~testByte)) {
      Serial.printf("[USB] CH375 версия чипа: 0x%02X. Связь в порядке.\n", ch375GetChipVersion());
    } else {
      Serial.printf("[USB] CH375 не отвечает — отправили 0x%02X, ожидали 0x%02X, получили 0x%02X.\n",
                    testByte, (uint8_t)(~testByte), resp);
      Serial.println("[USB] Проверьте: TXD чипа на GND (режим Parallel), CS# на GND, распайку D0-D7/RD#/WR#/A0.");
    }
  }

  smartLoad();
  prefs.begin("capability",true);capabilityAuto=prefs.getBool("auto",true);prefs.end();
  prefs.begin("mobileprint", true);
  airprintEnabled = prefs.getBool("air", true);
  mobileProfile = prefs.getString("profile", "auto");
  mobileDuplex = prefs.getString("duplex", "auto"); mobileLanguage=prefs.getString("language","auto"); prefs.end();
  refreshMobilePrintProfile();
  loadWifiCredentials();
  // Without a saved or reachable network the setup AP runs; it returns once
  // the saved network is reachable again.
  if (!connectWiFi()) startConfigPortal();
  startNetworkServices();
  Serial.printf("[TCP] RAW print server слушает порт %u\n", RAW_PORT);
  Serial.printf("[TCP] LPR/LPD print server слушает порт %u\n", LPR_PORT);
}

void loop() {
  checkResetButton();
  if (WiFi.status() != WL_CONNECTED) {
    mobileIpp.abort();
    Serial.println("[WiFi] Соединение потеряно, переподключаемся...");
    if (!connectWiFi()) startConfigPortal();
    startNetworkServices();
  }
  checkPrinterConnection();
  pollPrinterStatus();
  refreshMobilePrintProfile();
    mobileIpp.poll();
    smartTick();
  pollPrinterDiscovery();
  configServer.handleClient();
  ssdpLoop();
  servePrintClients();
  serveLprClients();
  capabilityTick();
#ifdef ENABLE_OLED_DISPLAY
  oledUpdate();
#endif
  // While an IPP document streams in, loop() must not idle between passes.
  if (!mobileIpp.busy()) delay(2);
}
