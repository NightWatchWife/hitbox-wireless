// Minimal MAX3421E USB host: one full-speed device, control + interrupt transfers.
#pragma once
#include <Arduino.h>
#include <SPI.h>

class Max3421Host {
 public:
  enum Bus : uint8_t { BUS_NONE, BUS_FULL, BUS_LOW, BUS_BAD };
  // Results: >= 0 is a byte count, < 0 is -(HRSL result code). NAK is normal for interrupt IN.
  enum : int { ERR_NAK = -4, ERR_STALL = -5, ERR_TOGGLE = -6, ERR_BUS_TIMEOUT = -14, ERR_NO_DATA = -16, ERR_CHIP = -17 };

  bool begin(uint8_t cs, uint32_t hz = 8000000) {
    cs_ = cs; hz_ = hz;
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    digitalWrite(cs_, HIGH);
    pinMode(cs_, OUTPUT);
    SPI.begin();
    wr(PINCTL, 0x18);                 // full-duplex SPI, level INT
    wr(USBCTL, 0x20); delay(1); wr(USBCTL, 0x00);
    wr(PINCTL, 0x18);
    uint32_t t = millis();
    while (!(rd(USBIRQ) & 0x01)) if (millis() - t > 100) return false;
    wr(MODE, IDLE_MODE);
    wr(HIRQ, 0xF3);                   // not RCVDAV/SNDBAV: clearing them unasked swaps the double-buffered FIFOs
    addr_ = 0xFF;
    return true;
  }
  uint8_t revision() { return rd(REVISION); }
  Print* trace = nullptr;            // set to log each control IN packet

  Bus busState() {
    wr(HCTL, 0x04);                   // SAMPLEBUS
    uint32_t t = DWT->CYCCNT;
    while (rd(HCTL) & 0x04) if (DWT->CYCCNT - t > 2000 * 64) break;
    switch (rd(HRSL) & 0xC0) {
      case 0x80: return BUS_FULL;
      case 0x40: return BUS_LOW;
      case 0x00: return BUS_NONE;
      default: return BUS_BAD;
    }
  }
  bool connectionChanged() {
    if (!(rd(HIRQ) & 0x20)) return false;
    wr(HIRQ, 0x20);
    return true;
  }
  void stop() { wr(MODE, IDLE_MODE); }

  bool busReset() {
    wr(MODE, IDLE_MODE);
    wr(HCTL, 0x01);                   // BUSRST, about 50 ms
    uint32_t t = millis();
    while (rd(HCTL) & 0x01) if (millis() - t > 200) return false;
    wr(MODE, IDLE_MODE | 0x08);       // SOF on
    wr(HIRQ, 0x40);
    t = millis();
    while (!(rd(HIRQ) & 0x40)) if (millis() - t > 20) return false;
    delay(20);
    wr(HIRQ, 0x20);                   // the reset itself raises CONDET
    return true;
  }

  int control(uint8_t addr, uint8_t mps, uint8_t type, uint8_t req, uint16_t value, uint16_t index,
              uint16_t len, uint8_t* data) {
    uint8_t s[8] = {type, req, (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)index, (uint8_t)(index >> 8),
                    (uint8_t)len, (uint8_t)(len >> 8)};
    setAddr(addr);
    writeFifo(SUDFIFO, s, 8);
    int r = launch(0x10, 0);
    if (r) return -r;
    uint16_t got = 0;
    if (len && (type & 0x80)) {
      wr(HCTL, 0x20);                 // data stage starts with DATA1
      while (got < len) {
        r = launch(0x00, 500);
        if (r) return -r;
        int n = fetch(data + got, len - got);
        if (trace) { trace->print("[in n="); trace->print(n); trace->print(" hrsl="); trace->print(rd(HRSL), HEX); trace->print("] "); }
        if (n < 0) return n;
        got += n;
        if (n < mps) break;
      }
      r = launch(0xA0, 500);          // status OUT
    } else {
      if (len) {                      // short OUT data stage (len <= mps)
        wr(HCTL, 0x80);
        writeFifo(SNDFIFO, data, len);
        wr(SNDBC, len);
        r = launch(0x20, 0);
        if (r) return -r;
        got = len;
      }
      r = launch(0x80, 500);          // status IN
    }
    return r ? -r : got;
  }

  // One interrupt IN attempt. `toggle` is the endpoint's data toggle, start at 0.
  int in(uint8_t addr, uint8_t ep, uint8_t& toggle, uint8_t* buf, uint8_t cap) {
    setAddr(addr);
    wr(HCTL, toggle ? 0x20 : 0x10);
    int r = launch(ep & 0x0F, 0);
    if (r) return -r;
    toggle = (rd(HRSL) & 0x10) ? 1 : 0;
    return fetch(buf, cap);
  }

 private:
  enum : uint8_t {
    RCVFIFO = 0x08, SNDFIFO = 0x10, SUDFIFO = 0x20, RCVBC = 0x30, SNDBC = 0x38, USBIRQ = 0x68, USBCTL = 0x78,
    PINCTL = 0x88, REVISION = 0x90, HIRQ = 0xC8, MODE = 0xD8, PERADDR = 0xE0, HCTL = 0xE8, HXFR = 0xF0, HRSL = 0xF8,
    IDLE_MODE = 0xC1  // D+/D- pulldowns, host
  };
  uint8_t cs_ = 0, addr_ = 0xFF;
  uint32_t hz_ = 8000000;
  uint8_t io_[65];

  void burst(uint8_t n) {
    SPI.beginTransaction(SPISettings(hz_, MSBFIRST, SPI_MODE0));
    digitalWrite(cs_, LOW);
    SPI.transfer(io_, n);
    digitalWrite(cs_, HIGH);
    SPI.endTransaction();
  }
  uint8_t rd(uint8_t reg) { io_[0] = reg; io_[1] = 0; burst(2); return io_[1]; }
  void wr(uint8_t reg, uint8_t v) { io_[0] = reg | 0x02; io_[1] = v; burst(2); }
  void writeFifo(uint8_t reg, const uint8_t* p, uint8_t n) {
    io_[0] = reg | 0x02;
    memcpy(io_ + 1, p, n);
    burst(n + 1);
  }
  void setAddr(uint8_t a) { if (a != addr_) { wr(PERADDR, a); addr_ = a; } }

  // Returns the HRSL result code. NAKs are retried for nakMs; lost packets three times.
  int launch(uint8_t token, uint16_t nakMs) {
    uint32_t start = millis();
    uint8_t lost = 0;
    for (;;) {
      wr(HXFR, token);
      uint32_t t = DWT->CYCCNT;        // micros() wraps every 67 s on this core
      while (!(rd(HIRQ) & 0x80)) if (DWT->CYCCNT - t > 5000 * 64) return -ERR_CHIP;
      wr(HIRQ, 0x80);
      uint8_t r = rd(HRSL) & 0x0F;
      if (r == 4 && millis() - start < nakMs) continue;
      if (r == 14 && ++lost < 3) continue;
      return r;
    }
  }
  int fetch(uint8_t* dst, uint16_t room) {
    if (!(rd(HIRQ) & 0x04)) return ERR_NO_DATA;
    uint8_t n = rd(RCVBC);
    if (n > 64) n = 64;
    if (n) {
      memset(io_, 0, n + 1);
      io_[0] = RCVFIFO;
      burst(n + 1);
      memcpy(dst, io_ + 1, n < room ? n : room);
    }
    wr(HIRQ, 0x04);                   // release the FIFO
    return n < room ? n : room;
  }
};
