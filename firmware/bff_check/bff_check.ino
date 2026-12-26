// Solder-joint check for XIAO nRF52840 + Adafruit USB Host BFF (MAX3421E).
// Needs USB power only: the MAX3421E logic runs from 3V3, so no 5V link is required.
// Prints a full report every 3 s.
#include <Adafruit_TinyUSB.h>
#include <SPI.h>

static const uint8_t PIN_CS_ = 1;   // BFF A1
static const uint8_t PIN_IRQ_ = 2;  // BFF A2
static const uint8_t PIN_COUNT = 11;

// MAX3421E command bytes: (reg << 3), write = |2
static const uint8_t R_USBIRQ = 0x68, R_USBIEN = 0x70, R_USBCTL = 0x78, R_CPUCTL = 0x80;
static const uint8_t R_PINCTL = 0x88, R_REVISION = 0x90, R_GPINPOL = 0xC0;

static uint32_t spiHz = 1000000;

static uint8_t xfer(uint8_t cmd, uint8_t val) {
  SPI.beginTransaction(SPISettings(spiHz, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS_, LOW);
  SPI.transfer(cmd);
  uint8_t r = SPI.transfer(val);
  digitalWrite(PIN_CS_, HIGH);
  SPI.endTransaction();
  return r;
}
static void wr(uint8_t reg, uint8_t val) { xfer(reg | 0x02, val); }
static uint8_t rd(uint8_t reg) { return xfer(reg, 0); }

static void allInputs(uint8_t mode) {
  for (uint8_t i = 0; i < PIN_COUNT; i++) pinMode(i, mode);
  delay(2);
}

static void checkPins() {
  allInputs(INPUT_PULLUP);
  Serial.print("stuck LOW (with pull-up):");
  for (uint8_t i = 0; i < PIN_COUNT; i++) if (!digitalRead(i)) { Serial.print(" D"); Serial.print(i); }
  Serial.println();

  allInputs(INPUT_PULLDOWN);
  Serial.print("reads HIGH (with pull-down):");
  for (uint8_t i = 0; i < PIN_COUNT; i++) if (digitalRead(i)) { Serial.print(" D"); Serial.print(i); }
  Serial.println();

  // Pull one line low at a time. CS and IRQ are only observed, never driven here:
  // CS low would enable MISO, and IRQ is an output of the MAX3421E.
  allInputs(INPUT_PULLUP);
  Serial.print("bridged pairs:");
  for (uint8_t i = 0; i < PIN_COUNT; i++) {
    if (i == PIN_CS_ || i == PIN_IRQ_) continue;
    if (!digitalRead(i)) continue;
    digitalWrite(i, LOW);
    pinMode(i, OUTPUT);
    delayMicroseconds(50);
    uint16_t low = 0;
    for (uint8_t j = 0; j < PIN_COUNT; j++) if (j != i && !digitalRead(j)) low |= 1u << j;
    pinMode(i, INPUT_PULLUP);
    delayMicroseconds(200);
    for (uint8_t j = 0; j < PIN_COUNT; j++) {
      if ((low & (1u << j)) && digitalRead(j)) {
        Serial.print(" D"); Serial.print(i); Serial.print("-D"); Serial.print(j);
      }
    }
  }
  Serial.println();
}

static uint32_t registerErrors(uint32_t hz) {
  spiHz = hz;
  uint32_t bad = 0;
  for (int round = 0; round < 20; round++) {
    for (int v = 0; v < 256; v++) {
      wr(R_GPINPOL, v);
      if (rd(R_GPINPOL) != v) bad++;
    }
  }
  wr(R_GPINPOL, 0);
  return bad;
}

static void checkChip() {
  digitalWrite(PIN_CS_, HIGH);
  pinMode(PIN_CS_, OUTPUT);
  pinMode(PIN_IRQ_, INPUT_PULLUP);
  SPI.begin();
  spiHz = 1000000;

  wr(R_PINCTL, 0x18);  // full-duplex SPI, level-triggered INT (open drain)
  uint8_t rev = rd(R_REVISION);
  Serial.print("revision: 0x"); Serial.println(rev, HEX);
  bool revOk = (rev == 0x01 || rev == 0x12 || rev == 0x13);

  uint32_t slow = registerErrors(1000000);
  uint32_t fast = registerErrors(8000000);
  spiHz = 1000000;
  Serial.print("register errors /5120: 1MHz="); Serial.print(slow);
  Serial.print(" 8MHz="); Serial.println(fast);

  // Reset the chip, then wait for its 12 MHz crystal.
  wr(R_USBCTL, 0x20);
  delay(1);
  wr(R_USBCTL, 0x00);
  wr(R_PINCTL, 0x18);
  uint32_t t0 = micros();
  bool osc = false;
  while (micros() - t0 < 100000) {
    if (rd(R_USBIRQ) & 0x01) { osc = true; break; }
  }
  Serial.print("oscillator: "); Serial.print(osc ? "ok " : "FAIL ");
  Serial.print(micros() - t0); Serial.println(" us");

  // INT line: OSCOK is still pending, so enabling it must pull INT low.
  wr(R_USBIEN, 0x00);
  wr(R_CPUCTL, 0x01);
  delayMicroseconds(100);
  bool idleHigh = digitalRead(PIN_IRQ_);
  wr(R_USBIEN, 0x01);
  delayMicroseconds(100);
  bool activeLow = !digitalRead(PIN_IRQ_);
  wr(R_USBIEN, 0x00);
  wr(R_CPUCTL, 0x00);
  Serial.print("irq: idleHigh="); Serial.print(idleHigh);
  Serial.print(" activeLow="); Serial.println(activeLow);

  bool ok = revOk && slow == 0 && fast == 0 && osc && idleHigh && activeLow;
  Serial.println(ok ? "RESULT: PASS" : "RESULT: FAIL");
  SPI.end();
}

void setup() {
  Serial.begin(115200);
}

void loop() {
  if (Serial) {
    Serial.println("=== bff_check ===");
    checkPins();
    checkChip();
  }
  delay(3000);
}
