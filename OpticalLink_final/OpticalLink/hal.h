// hal.h : the only hardware the link code touches. On the Uno these are
// implemented in hal_arduino.cpp; the host test provides its own versions.
#pragma once
#include <stdint.h>
#include <stdbool.h>

void     hal_init(void);
uint32_t hal_micros(void);
void     hal_wait_until_us(uint32_t t);   // busy-wait until micros() >= t (wrap-safe)
bool     hal_light(void);                 // true while the detector sees the peer's laser
void     hal_laser(bool on);
