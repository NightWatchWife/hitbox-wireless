// One-way 2.4 GHz link carrying the full gamepad state (nRF52840 RADIO, no SoftDevice).
#pragma once
#include <Arduino.h>

struct __attribute__((packed)) PadState {  // same layout as the XInput report body
  uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry;
};
struct __attribute__((packed)) LinkPacket { uint8_t len; uint8_t version; uint16_t seq; PadState pad; };

namespace HitLink {
// Your own radio address: pick any values, the same on both boards. Avoid only-AA or only-55 patterns.
static const uint32_t ADDR_BASE = 0;  // e.g. four random bytes, 0x........
static const uint8_t ADDR_PREFIX = 0;  // e.g. one random byte, 0x..
static_assert(ADDR_BASE != 0 && ADDR_PREFIX != 0, "Set ADDR_BASE and ADDR_PREFIX in HitLink.h (docs/procedure.md, step 1)");

static const uint8_t VERSION = 1, CHANNEL = 78, LEN = sizeof(LinkPacket) - 1;
static LinkPacket buf __attribute__((aligned(4)));

// Cycle counter, not micros(): this core's micros() wraps every 67 s at a non power of two.
static const uint32_t CYC_PER_US = 64;
static inline uint32_t cycles() { return DWT->CYCCNT; }
static bool waitFor(volatile uint32_t &ev, uint32_t us) {
  uint32_t t = cycles();
  while (!ev) if (cycles() - t > us * CYC_PER_US) return false;
  return true;
}
static void disable() {
  if (NRF_RADIO->STATE == RADIO_STATE_STATE_Disabled) return;
  NRF_RADIO->EVENTS_DISABLED = 0;
  NRF_RADIO->TASKS_DISABLE = 1;
  waitFor(NRF_RADIO->EVENTS_DISABLED, 500);
}
static void begin() {
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;  // 1 us micros()
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  NRF_CLOCK->EVENTS_HFCLKSTARTED = 0;
  NRF_CLOCK->TASKS_HFCLKSTART = 1;
  waitFor(NRF_CLOCK->EVENTS_HFCLKSTARTED, 5000);
  disable();
  NRF_RADIO->MODE = RADIO_MODE_MODE_Ble_2Mbit;
  NRF_RADIO->MODECNF0 = RADIO_MODECNF0_RU_Fast << RADIO_MODECNF0_RU_Pos;
  NRF_RADIO->FREQUENCY = CHANNEL;
  NRF_RADIO->TXPOWER = RADIO_TXPOWER_TXPOWER_0dBm;
  NRF_RADIO->PCNF0 = (8 << RADIO_PCNF0_LFLEN_Pos) | (RADIO_PCNF0_PLEN_16bit << RADIO_PCNF0_PLEN_Pos);
  NRF_RADIO->PCNF1 = (LEN << RADIO_PCNF1_MAXLEN_Pos) | (4 << RADIO_PCNF1_BALEN_Pos) |
                     (RADIO_PCNF1_WHITEEN_Enabled << RADIO_PCNF1_WHITEEN_Pos);
  NRF_RADIO->DATAWHITEIV = CHANNEL;
  NRF_RADIO->BASE0 = ADDR_BASE;
  NRF_RADIO->PREFIX0 = ADDR_PREFIX;
  NRF_RADIO->TXADDRESS = 0;
  NRF_RADIO->RXADDRESSES = 1;
  // The address must be excluded from the CRC: with whitening on, including it always failed.
  NRF_RADIO->CRCCNF = RADIO_CRCCNF_LEN_Two | (RADIO_CRCCNF_SKIPADDR_Skip << RADIO_CRCCNF_SKIPADDR_Pos);
  NRF_RADIO->CRCPOLY = 0x11021;
  NRF_RADIO->CRCINIT = 0xFFFF;
  NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk | RADIO_SHORTS_END_DISABLE_Msk;
  NRF_RADIO->PACKETPTR = (uint32_t)&buf;
}
static void listen() {
  disable();
  NRF_RADIO->EVENTS_END = 0;
  __DMB();
  NRF_RADIO->TASKS_RXEN = 1;
}
static bool receive(LinkPacket &out) {
  if (!NRF_RADIO->EVENTS_END) return false;
  __DMB();
  bool ok = NRF_RADIO->CRCSTATUS == 1 && buf.len == LEN && buf.version == VERSION;
  if (ok) out = buf;
  listen();
  return ok;
}
static void send(uint16_t seq, const PadState &pad) {
  disable();
  buf = {LEN, VERSION, seq, pad};
  NRF_RADIO->EVENTS_DISABLED = 0;
  __DMB();
  NRF_RADIO->TASKS_TXEN = 1;
  waitFor(NRF_RADIO->EVENTS_DISABLED, 1000);
}
}  // namespace HitLink
