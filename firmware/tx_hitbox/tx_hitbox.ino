// Transmitter: Hit Box (PS4-style HID pad on the MAX3421E) in, 2.4 GHz radio out.
// The on-board RGB LED shows charging and battery level (see showPower).
// Serial: "i" info, "w" battery and charger state, "v" toggle raw reports, "p <us>" poll period, "b <hex>" OR extra XInput buttons in (tests).
#include <Adafruit_TinyUSB.h>
#include <HitLink.h>
#include <Max3421Host.h>

extern "C" {
void HardFault_Handler(void) {  // a crash reboots into the bootloader, so the board stays flashable
  NRF_POWER->GPREGRET = 0x4E;
  NVIC_SystemReset();
}
}

static const uint8_t ADDR = 1;
static Max3421Host host;
static bool chipOk = false, running = false, verbose = false;
static uint8_t errRun = 0;  // errors since the last good report
static uint8_t cfg[256], mps0, epIn, toggle, raw[64], rawLen;
static uint16_t vid, pid, injected = 0;
static uint32_t pollUs = 250, lastPoll = 0, lastScan = 0, lastOk = 0;

static PadState hit = {}, sentPad = {};
static uint16_t seq = 0;
static uint8_t repeats = 0;
static uint32_t lastTx = 0;

struct Stats { uint32_t reports, naks, errors, changes, sent, enums, inSum, inMax, reactSum, reactMax, t0; int lastErr; };
static Stats st = {};

static inline uint32_t now() { return HitLink::cycles(); }
static inline uint32_t us(uint32_t cyc) { return cyc / HitLink::CYC_PER_US; }

static void transmit() { HitLink::send(seq++, sentPad); lastTx = now(); st.sent++; }

// Sends at once when the state changed. t0 is when the USB transaction that saw the change began.
static void update(uint32_t t0) {
  PadState p = hit;
  p.buttons |= injected;
  if (memcmp(&p, &sentPad, sizeof(p)) == 0) return;
  sentPad = p;
  transmit();
  repeats = 3;
  uint32_t d = us(now() - t0);
  st.changes++; st.reactSum += d; if (d > st.reactMax) st.reactMax = d;
}

static int16_t axis(uint8_t v) { int d = v - 128; return d < 0 ? d * 256 : d * 258; }
static int16_t axisUp(uint8_t v) { int d = -axis(v); return d > 32767 ? 32767 : d; }  // PS4 down is +, Xbox up is +

static bool parse(const uint8_t *r, int n, PadState &p) {
  if (n < 10 || r[0] != 0x01) return false;
  static const uint8_t HAT[] = {1, 9, 8, 10, 2, 6, 4, 5};  // up=1 down=2 left=4 right=8
  uint8_t hat = r[5] & 0x0F;
  uint16_t b = hat < 8 ? HAT[hat] : 0;
  if (r[5] & 0x10) b |= 0x4000;  // square   -> X
  if (r[5] & 0x20) b |= 0x1000;  // cross    -> A
  if (r[5] & 0x40) b |= 0x2000;  // circle   -> B
  if (r[5] & 0x80) b |= 0x8000;  // triangle -> Y
  if (r[6] & 0x01) b |= 0x0100;  // L1
  if (r[6] & 0x02) b |= 0x0200;  // R1
  if (r[6] & 0x10) b |= 0x0020;  // share    -> Back
  if (r[6] & 0x20) b |= 0x0010;  // options  -> Start
  if (r[6] & 0x40) b |= 0x0040;  // L3
  if (r[6] & 0x80) b |= 0x0080;  // R3
  if (r[7] & 0x01) b |= 0x0400;  // PS       -> Guide
  if (r[7] & 0x02) b |= 0x0020;  // touchpad -> Back/Select (Xbox pads have no touchpad)
  p.buttons = b;
  p.lt = (r[6] & 0x04) ? 255 : r[8];
  p.rt = (r[6] & 0x08) ? 255 : r[9];
  p.lx = axis(r[1]); p.ly = axisUp(r[2]);
  p.rx = axis(r[3]); p.ry = axisUp(r[4]);
  return true;
}

static void lose(const char *why) {  // release everything
  if (running && Serial) Serial.printf("LOST %s\n", why);
  running = false;
  host.stop();
  hit = {};
  update(now());
}

static bool enumerate() {
  uint8_t d[18];
  if (!host.busReset()) return false;
  if (host.control(0, 64, 0x80, 6, 0x0100, 0, 8, d) < 8) return false;
  mps0 = d[7];
  if (host.control(0, mps0, 0x00, 5, ADDR, 0, 0, nullptr) < 0) return false;
  delay(10);
  if (host.control(ADDR, mps0, 0x80, 6, 0x0100, 0, 18, d) < 18) return false;
  vid = d[8] | (d[9] << 8); pid = d[10] | (d[11] << 8);
  if (host.control(ADDR, mps0, 0x80, 6, 0x0200, 0, 9, cfg) < 9) return false;
  uint16_t total = cfg[2] | (cfg[3] << 8);
  int n = host.control(ADDR, mps0, 0x80, 6, 0x0200, 0, total < sizeof(cfg) ? total : sizeof(cfg), cfg);
  if (n < 9 || host.control(ADDR, mps0, 0x00, 9, cfg[5], 0, 0, nullptr) < 0) return false;
  bool hid = false;
  uint8_t itf = 0;
  epIn = 0;
  for (int i = 0; i + 1 < n && cfg[i] && i + cfg[i] <= n && !epIn; i += cfg[i]) {
    const uint8_t *e = cfg + i;
    if (e[1] == 4) { hid = e[5] == 3; itf = e[2]; }
    if (e[1] == 5 && hid && (e[2] & 0x80) && (e[3] & 3) == 3) epIn = e[2];
  }
  if (!epIn) return false;
  host.control(ADDR, mps0, 0x21, 0x0A, 0, itf, 0, nullptr);  // SET_IDLE, optional
  toggle = 0;
  errRun = 0;
  lastOk = lastPoll = now();
  st.enums++;
  return true;
}

static void pollPad() {
  uint32_t t0 = now();
  if (t0 - lastPoll < pollUs * HitLink::CYC_PER_US) return;
  lastPoll = t0;
  if (host.connectionChanged()) { lose("disconnected"); return; }
  uint8_t r[64];
  int n = host.in(ADDR, epIn, toggle, r, sizeof(r));
  uint32_t d = us(now() - t0);
  st.inSum += d; if (d > st.inMax) st.inMax = d;
  if (n == Max3421Host::ERR_NAK) { st.naks++; lastOk = now(); return; }
  if (n < 0) {
    st.errors++; st.lastErr = n;
    // The pad does not reset its data toggle on SET_CONFIGURATION, so it can start out of step. The mismatched
    // packet was ACKed, so the pad has already moved on: keep our toggle, and flip only if that did not help.
    if (++errRun % 4 == 0 && n == Max3421Host::ERR_TOGGLE) toggle ^= 1;
    if (now() - lastOk > 50000 * HitLink::CYC_PER_US || errRun > 40) lose("no answer");
    return;
  }
  lastOk = now();
  errRun = 0;
  st.reports++;
  if (parse(r, n, hit)) update(t0);
  if (verbose && (n != rawLen || memcmp(r, raw, n))) {
    Serial.printf("R %lu ", millis());
    for (int i = 0; i < 12 && i < n; i++) Serial.printf("%02X ", r[i]);
    Serial.printf("| buttons=%04X lt=%d rt=%d\n", sentPad.buttons, sentPad.lt, sentPad.rt);
  }
  memcpy(raw, r, n); rawLen = n;
}

// ---- battery ----
static const uint8_t PIN_CHG = 23;  // P0.17, low while the charger IC is charging
enum Power { CHARGING, FULL, IDLE_USB, GOOD, LOW_BAT, EMPTY };
static const char *const POWER_NAME[] = {"charging", "full", "usb, not charging", "good", "low", "empty"};
static uint32_t batMv = 0;  // smoothed
static Power power = GOOD;

static bool usbPower() { return NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk; }

static uint32_t readBatMv() {  // 1M / 510k divider, 3.0 V reference, 12 bits
  return (uint32_t)((uint64_t)analogRead(PIN_VBAT) * 3000 * 1510 / 510 / 4096);
}

static void batteryBegin() {
  // Keep the divider enabled all the time (it costs 3 uA). The core leaves this pin high, which puts almost the
  // full battery voltage on P0.31 and can exceed its 3.6 V limit while charging.
  pinMode(VBAT_ENABLE, OUTPUT);
  digitalWrite(VBAT_ENABLE, LOW);
  pinMode(PIN_CHG, INPUT_PULLUP);
  analogReference(AR_INTERNAL_3_0);
  analogReadResolution(12);
  analogSampleTime(40);  // the divider is high impedance
  delay(5);
  readBatMv();
  batMv = readBatMv();
}

static void updatePower() {
  batMv = (batMv * 7 + readBatMv()) / 8;
  if (usbPower()) {
    power = digitalRead(PIN_CHG) == LOW ? CHARGING : batMv >= 4100 ? FULL : IDLE_USB;
    return;
  }
  // 50 mV of hysteresis, so the colour does not flicker at a limit.
  uint32_t lowAt = power == LOW_BAT || power == EMPTY ? 3800 : 3750, emptyAt = power == EMPTY ? 3650 : 3600;
  power = batMv < emptyAt ? EMPTY : batMv < lowAt ? LOW_BAT : GOOD;
}

static void led(bool r, bool g, bool b) {  // active low
  digitalWrite(LED_RED, !r); digitalWrite(LED_GREEN, !g); digitalWrite(LED_BLUE, !b);
}

// USB: blue = charging, green = full, red fast blink = plugged in but not charging.
// Battery: a short flash every 3 s, green = good, yellow = getting low; red every 0.5 s = charge now.
static void showPower() {
  static uint32_t lastRead = 0;
  uint32_t ms = millis();
  if (ms - lastRead >= 1000) { lastRead = ms; updatePower(); }
  bool flash = ms % 3000 < 250, fast = ms % 500 < 100;
  switch (power) {
    case CHARGING: led(0, 0, 1); break;
    case FULL:     led(0, 1, 0); break;
    case IDLE_USB: led(ms % 250 < 125, 0, 0); break;
    case GOOD:     led(0, flash, 0); break;
    case LOW_BAT:  led(flash, flash, 0); break;
    case EMPTY:    led(fast, 0, 0); break;
  }
}

static void command(char *s) {
  if (s[0] == 'w') Serial.printf("BAT %lu mV usb=%d chg=%d state=%s\n", batMv, usbPower(), digitalRead(PIN_CHG) == LOW, POWER_NAME[power]);
  if (s[0] == 'b') { injected = strtoul(s + 1, nullptr, 16); update(now()); }
  if (s[0] == 't') toggle ^= 1;             // test: knock the data toggle out of step
  if (s[0] == 'e') lose("test");            // test: force a full re-enumeration
  if (s[0] == 'v') { verbose = !verbose; Serial.printf("verbose=%d\n", verbose); }
  if (s[0] == 'p') { uint32_t v = strtoul(s + 1, nullptr, 10); if (v >= 100 && v <= 10000) pollUs = v; }
  if (s[0] == 'i' || s[0] == 'p') {
    uint32_t polls = st.reports + st.naks + st.errors, ms = millis() - st.t0;
    Serial.printf("TX_HITBOX v6 chip=%d pad=%d %04X:%04X pollUs=%lu ms=%lu reports=%lu nak=%lu err=%lu(%d) enums=%lu "
                  "changes=%lu sent=%lu in_us=%lu/%lu react_us=%lu/%lu\n",
                  chipOk, running, vid, pid, pollUs, ms, st.reports, st.naks, st.errors, st.lastErr, st.enums, st.changes,
                  st.sent, polls ? st.inSum / polls : 0, st.inMax, st.changes ? st.reactSum / st.changes : 0, st.reactMax);
    st = {}; st.t0 = millis();
  }
}

void setup() {
  Serial.begin(115200);
  batteryBegin();
  HitLink::begin();  // also starts the cycle counter
  chipOk = host.begin(1);
}

void loop() {
  if (running) pollPad();
  else if (chipOk && now() - lastScan > 200000 * HitLink::CYC_PER_US) {
    if (host.busState() == Max3421Host::BUS_FULL) running = enumerate();
    lastScan = now();
  }
  // Repeat a change 3 times at 1 ms, then keep a 10 ms heartbeat.
  uint32_t dt = us(now() - lastTx);
  if (repeats && dt >= 1000) { transmit(); repeats--; }
  else if (dt >= 10000) transmit();
  showPower();

  static char line[32]; static uint8_t n = 0;
  while (Serial.available()) {  // never read() without available(): it breaks enumeration on this TinyUSB
    char c = Serial.read();
    if (c == '\n') { line[n] = 0; command(line); n = 0; }
    else if (n < sizeof(line) - 1) line[n++] = c;
  }
}
