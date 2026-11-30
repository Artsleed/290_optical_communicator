// link_phy.h : physical layer. Manchester-coded on/off keying of the laser.
//
//   bit 1 = laser OFF for half a bit, then ON  (rising edge in the middle)
//   bit 0 = laser ON  for half a bit, then OFF (falling edge in the middle)
//
// Every bit has a mid-bit edge, so the receiver re-synchronises on every
// single bit and doesn't need a shared clock. Direction of that edge = the bit.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// Send preamble + sync + bytes. Blocking. Laser is OFF again when it returns.
void phy_tx(const uint8_t *data, size_t n);

// True if the detector level changed since the last call (cheap "something is
// happening" check for the idle loop).
bool phy_activity(void);

// Look for a preamble and the sync byte for up to timeoutMs. Blocking.
// On true, phy_rx_byte() returns the frame bytes that follow.
bool phy_hunt(uint32_t timeoutMs);

// Read the next byte of the frame. False = the signal disappeared.
bool phy_rx_byte(uint8_t *out);
