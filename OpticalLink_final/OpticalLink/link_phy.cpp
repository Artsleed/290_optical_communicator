#include "link_phy.h"
#include "hal.h"
#include "config.h"

#define HALF_US (BIT_US / 2)

// ------------------------------- transmit ----------------------------------

static void txHalf(bool on, uint32_t &t) {
  hal_laser(on);
  t += HALF_US;
  hal_wait_until_us(t);          // absolute schedule: no cumulative drift
}

static void txBit(bool b, uint32_t &t) {
  txHalf(!b, t);                 // 1: off then on.   0: on then off.
  txHalf(b, t);
}

static void txByte(uint8_t v, uint32_t &t) {
  for (int8_t i = 7; i >= 0; i--) txBit((v >> i) & 1, t);
}

void phy_tx(const uint8_t *data, size_t n) {
  uint32_t t = hal_micros() + 200;
  hal_wait_until_us(t);
  for (uint8_t i = 0; i < PREAMBLE_BITS; i++) txBit(0, t);
  txByte(SYNC_BYTE, t);
  for (size_t i = 0; i < n; i++) txByte(data[i], t);
  hal_laser(false);
}

// -------------------------------- receive ----------------------------------

// Time and level of the most recent mid-bit edge.
static uint32_t gT0;
static bool     gPrev;

bool phy_activity(void) {
  static bool last = false;
  bool now = hal_light();
  bool changed = (now != last);
  last = now;
  return changed;
}

// Wait for the next mid-bit edge and return the bit it encodes, or -1 if the
// signal stopped. Edges that arrive less than 3/4 of a bit after the previous
// mid-bit edge are the boundary edges between equal bits and are skipped.
static int rxBit(void) {
  uint32_t t0 = gT0;
  bool prev = gPrev;
  for (;;) {
    bool cur = hal_light();
    uint32_t now = hal_micros();
    uint32_t dt = now - t0;
    if (dt > BIT_US + BIT_US / 2) return -1;
    if (cur != prev) {
      prev = cur;
      if (dt >= (BIT_US * 3) / 4) {
        gT0 = now;
        gPrev = cur;
        return cur ? 1 : 0;      // rising = 1, falling = 0
      }
    }
  }
}

// After locking on the preamble, the tail of the preamble (zeros) is still
// coming; skip it and wait for the sync byte.
static bool findSync(void) {
  uint8_t sr = 0;
  for (uint8_t i = 0; i < 40; i++) {
    int b = rxBit();
    if (b < 0) return false;
    sr = (uint8_t)((sr << 1) | b);
    if (i >= 7 && sr == SYNC_BYTE) return true;
  }
  return false;
}

bool phy_hunt(uint32_t timeoutMs) {
  const uint32_t limit = timeoutMs * 1000UL;
  const uint32_t start = hal_micros();
  const uint32_t lo = (BIT_US * 85) / 100;
  const uint32_t hi = (BIT_US * 115) / 100;
  bool prev = hal_light();
  bool haveFall = false;
  uint32_t lastFall = 0;
  uint8_t good = 0;

  while ((uint32_t)(hal_micros() - start) < limit) {
    bool cur = hal_light();
    if (prev && !cur) {                       // falling edge
      uint32_t now = hal_micros();
      if (haveFall) {
        uint32_t dt = now - lastFall;
        if (dt >= lo && dt <= hi) {
          if (++good >= LOCK_EDGES) {         // steady 1 kHz square wave = preamble
            gT0 = now;
            gPrev = cur;
            if (findSync()) return true;
            // A noisy/false preamble must not terminate the entire hunt.
            haveFall = false; good = 0; prev = hal_light();
            continue;
          }
        } else {
          good = 0;
        }
      }
      lastFall = now;
      haveFall = true;
    }
    prev = cur;
  }
  return false;
}

bool phy_rx_byte(uint8_t *out) {
  uint8_t v = 0;
  for (uint8_t i = 0; i < 8; i++) {
    int b = rxBit();
    if (b < 0) return false;
    v = (uint8_t)((v << 1) | b);
  }
  *out = v;
  return true;
}
