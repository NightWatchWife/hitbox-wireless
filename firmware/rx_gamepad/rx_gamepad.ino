// Receiver: radio link in, XInput gamepad + USB serial out.
// "u <hex>\n" sets buttons directly without radio (latency baseline), "i\n" info.
#include <Adafruit_TinyUSB.h>
#include <HitLink.h>
#include "device/usbd_pvt.h"

static const uint8_t EP_IN = 0x83, EP_OUT = 0x02, XINPUT_ITF = 2;  // CDC takes itf 0-1, IN 1-2, OUT 1
static const uint32_t LINK_TIMEOUT_MS = 100;

struct __attribute__((packed)) XReport { uint8_t type, size; PadState pad; uint8_t reserved[6]; };
static_assert(sizeof(XReport) == 20, "XInput report size");
static XReport report __attribute__((aligned(4))) = {0x00, 0x14, {}, {}};
static uint8_t outBuf[32] __attribute__((aligned(4)));
static volatile bool opened = false;

// ---- XInput interface descriptor ----
class XInputInterface : public Adafruit_USBD_Interface {
public:
  uint16_t getInterfaceDescriptor(uint8_t itf, uint8_t *buf, uint16_t size) override {
    const uint8_t d[] = {
      9, TUSB_DESC_INTERFACE, itf, 0, 2, 0xFF, 0x5D, 0x01, 0,
      17, 0x21, 0x00, 0x01, 0x01, 0x25, EP_IN, 0x14, 0, 0, 0, 0, 0x13, EP_OUT, 0x08, 0, 0,
      7, TUSB_DESC_ENDPOINT, 0x80, TUSB_XFER_INTERRUPT, 32, 0, 1,   // endpoint numbers are assigned by addInterface
      7, TUSB_DESC_ENDPOINT, 0x00, TUSB_XFER_INTERRUPT, 32, 0, 8};
    if (!buf) return sizeof(d);
    if (size < sizeof(d)) return 0;
    memcpy(buf, d, sizeof(d));
    return sizeof(d);
  }
};
static XInputInterface xinput;

// ---- TinyUSB class driver ----
static void xInit() {}
static void xReset(uint8_t) { opened = false; }
static uint16_t xOpen(uint8_t rhport, tusb_desc_interface_t const *itf, uint16_t maxLen) {
  if (itf->bInterfaceClass != 0xFF || itf->bInterfaceSubClass != 0x5D) return 0;
  const uint16_t len = 9 + 17 + 7 + 7;
  if (maxLen < len) return 0;
  uint8_t const *p = (uint8_t const *)itf + 9 + 17;
  if (!usbd_edpt_open(rhport, (tusb_desc_endpoint_t const *)p)) return 0;
  if (!usbd_edpt_open(rhport, (tusb_desc_endpoint_t const *)(p + 7))) return 0;
  usbd_edpt_xfer(rhport, EP_OUT, outBuf, sizeof(outBuf));
  opened = true;
  return len;
}
static bool xControl(uint8_t, uint8_t, tusb_control_request_t const *) { return false; }
static bool xXfer(uint8_t rhport, uint8_t ep, xfer_result_t, uint32_t) {
  if (ep == EP_OUT) usbd_edpt_xfer(rhport, EP_OUT, outBuf, sizeof(outBuf));  // LED/rumble: ignored
  return true;
}
static const usbd_class_driver_t driver = {
  .init = xInit, .reset = xReset, .open = xOpen, .control_xfer_cb = xControl, .xfer_cb = xXfer, .sof = nullptr};
extern "C" {
const usbd_class_driver_t *usbd_app_driver_get_cb(uint8_t *count) { *count = 1; return &driver; }
}

// ---- Microsoft OS 2.0 descriptors: compatible ID XUSB10 makes Windows load its Xbox 360 driver ----
static const uint8_t MS_VENDOR_CODE = 0x20;
static const uint8_t msOs20[] = {
  10, 0, 0, 0, 0x00, 0x00, 0x03, 0x06, 46, 0,
  8, 0, 1, 0, 0, 0, 36, 0,
  8, 0, 2, 0, XINPUT_ITF, 0, 28, 0,
  20, 0, 3, 0, 'X', 'U', 'S', 'B', '1', '0', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static_assert(sizeof(msOs20) == 46, "MS OS 2.0 size");
static const uint8_t bos[] = {
  5, 0x0F, 33, 0, 1,
  28, 0x10, 0x05, 0, 0xDF, 0x60, 0xDD, 0xD8, 0x89, 0x45, 0xC7, 0x4C, 0x9C, 0xD2, 0x65, 0x9D, 0x9E, 0x64, 0x8A, 0x9F,
  0x00, 0x00, 0x03, 0x06, 46, 0, MS_VENDOR_CODE, 0};
static_assert(sizeof(bos) == 33, "BOS size");
// The library's WebUSB source already defines these callbacks, so build.ps1 redirects them with --wrap.
extern "C" {
const uint8_t *__wrap_tud_descriptor_bos_cb(void) { return bos; }
bool __wrap_tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *r) {
  if (stage != CONTROL_STAGE_SETUP) return true;
  if (r->bmRequestType == 0xC0 && r->bRequest == MS_VENDOR_CODE && r->wIndex == 7)
    return tud_control_xfer(rhport, r, (void *)msOs20, sizeof(msOs20));
  return false;
}
}

// ---- main ----
static PadState current = {}, sentPad = {};
static uint32_t lastRx = 0, packets = 0, lost = 0, reports = 0, timeouts = 0;
static uint16_t lastSeq = 0;
static bool linked = false, direct = false;

static void pushReport() {
  if (!opened || !tud_ready() || memcmp(&current, &sentPad, sizeof(PadState)) == 0) return;
  if (usbd_edpt_busy(0, EP_IN) || !usbd_edpt_claim(0, EP_IN)) return;
  report.pad = current;
  if (usbd_edpt_xfer(0, EP_IN, (uint8_t *)&report, sizeof(report))) { sentPad = current; reports++; }
  else usbd_edpt_release(0, EP_IN);
}

static void command(char *s) {
  if (s[0] == 'u') { direct = true; current = {}; current.buttons = strtoul(s + 1, nullptr, 16); }
  if (s[0] == 'r') { direct = false; current = {}; }
  if (s[0] == 'i') {
    Serial.printf("RX_GAMEPAD v1 usb=%d linked=%d packets=%lu lost=%lu timeouts=%lu reports=%lu buttons=%04X\n",
                  opened, linked, packets, lost, timeouts, reports, current.buttons);
    packets = lost = timeouts = reports = 0;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_BLUE, OUTPUT);
  TinyUSBDevice.setVersion(0x0210);
  TinyUSBDevice.setDeviceVersion(0x0201);
  TinyUSBDevice.setProductDescriptor("HitLink Receiver");
  TinyUSBDevice.addInterface(xinput);
  TinyUSBDevice.detach(); delay(50); TinyUSBDevice.attach();  // re-enumerate with the gamepad
  HitLink::begin();
  HitLink::listen();
}

void loop() {
  LinkPacket p;
  if (HitLink::receive(p)) {
    if (linked) lost += (uint16_t)(p.seq - lastSeq - 1);
    lastSeq = p.seq; lastRx = millis(); linked = true; packets++;
    if (!direct) current = p.pad;
  }
  if (linked && millis() - lastRx > LINK_TIMEOUT_MS) {  // never leave a button stuck
    linked = false; timeouts++;
    if (!direct) current = {};
  }
  pushReport();
  digitalWrite(LED_BLUE, linked ? LOW : HIGH);  // active low
  static char line[32]; static uint8_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { line[n] = 0; command(line); n = 0; }
    else if (n < sizeof(line) - 1) line[n++] = c;
  }
}
