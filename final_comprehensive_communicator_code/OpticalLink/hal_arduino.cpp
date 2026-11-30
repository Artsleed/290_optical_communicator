#ifdef ARDUINO
#include <Arduino.h>
#include "config.h"
#include "hal.h"

void hal_init(void) {
  pinMode(PIN_LASER, OUTPUT);
  hal_laser(false);
  pinMode(PIN_DETECTOR, DETECTOR_PULLUP ? INPUT_PULLUP : INPUT);
}

uint32_t hal_micros(void) { return micros(); }

void hal_wait_until_us(uint32_t t) {
  while ((int32_t)(micros() - t) < 0) { }
}

void hal_laser(bool on) {
  bool level = LASER_ACTIVE_HIGH ? on : !on;
  digitalWrite(PIN_LASER, level ? HIGH : LOW);
}

bool hal_light(void) {
#if DETECTOR_ANALOG
  static bool state = false;                 // Schmitt trigger so noise can't chatter
  int v = analogRead(PIN_DETECTOR);
  if (!DETECTOR_ACTIVE_HIGH) v = 1023 - v;
  if (state) { if (v < DET_THRESH_LOW)  state = false; }
  else       { if (v > DET_THRESH_HIGH) state = true;  }
  return state;
#else
  bool high = (digitalRead(PIN_DETECTOR) == HIGH);
  return DETECTOR_ACTIVE_HIGH ? high : !high;
#endif
}
#endif  // ARDUINO
