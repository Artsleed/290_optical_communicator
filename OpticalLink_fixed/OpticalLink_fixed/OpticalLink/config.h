// config.h : every pin, timing value and secret in one place.
#pragma once

// ---------------------------------------------------------------------------
// Identity. Flash 0 on one board and 1 on the other. It is part of the Ascon
// nonce, so two boards sharing the same key can never reuse a nonce.
// ---------------------------------------------------------------------------
#ifndef DEVICE_ID
#define DEVICE_ID 1
#endif
#if DEVICE_ID != 0 && DEVICE_ID != 1
#error "Set DEVICE_ID to 0 or 1; use a different value on each board."
#endif

// ---------------------------------------------------------------------------
// Phone input over Bluetooth (ArduinoBLE). OFF by default, on purpose:
// the ArduinoBLE library on its own is reported to take 70-95 % of the Uno WiFi
// Rev2's 48 KB of flash, so it will not fit next to the display library,
// heatshrink and Ascon. With 0, messages come from the Serial Monitor.
// ---------------------------------------------------------------------------
#ifndef USE_BLE
#define USE_BLE 0
#endif

// Phone input over WiFi: the board makes its own hotspot and serves a web page
// (type a message / pick a photo). Needs the WiFiNINA library and about 15 KB of
// flash. Use this OR USE_BLE, not both. Join the hotspot, browse to 192.168.4.1.
#ifndef USE_WIFI
#define USE_WIFI 1
#endif
#if USE_BLE && USE_WIFI
#error "Enable only one phone interface."
#endif
#define WIFI_PASS "laser290!"      // at least 8 characters; change it

// ---------------------------------------------------------------------------
// Pins you gave me
// ---------------------------------------------------------------------------
// Final sketch pin map preserved. Standalone TFT test used different DC/RST pins.
// Verify actual wiring before changing these assignments.
#define PIN_TFT_CS    10
#define PIN_TFT_DC     8
#define PIN_TFT_RST    4
#define PIN_TFT_MOSI  11     // SDA
#define PIN_TFT_SCLK  13     // SCL

#define PIN_LED_R     9
                             // common-anode RGB: common goes to 5 V,
#define PIN_LED_G     5      // so a pin LOW = that colour ON
#define PIN_LED_B     6
#if (PIN_LED_R == PIN_TFT_DC) || (PIN_LED_G == PIN_TFT_DC) || (PIN_LED_B == PIN_TFT_DC)
#error "An LED pin is the same as the display DC pin. Fix the pins in config.h."
#endif

#define PIN_DETECTOR 2
#define PIN_LASER    3
#define PIN_BUZZER   7




#define LASER_ACTIVE_HIGH     1   // 1 = pin HIGH turns the laser on
#define DETECTOR_ACTIVE_HIGH  0   // 1 = detector output goes HIGH when it sees light
#define DETECTOR_PULLUP       0   // 1 = enable the internal pull-up on the detector pin

// Detector type:
//   0 = digital: a module with a comparator, or any clean 0/5 V output
//   1 = analog : a bare photodiode/phototransistor circuit, read with analogRead
#define DETECTOR_ANALOG       0
// Only used when DETECTOR_ANALOG = 1 (0..1023, after the polarity above is applied).
// Type /det in the Serial Monitor with the other board sending to see real values.
#define DET_THRESH_HIGH     600   // above this -> light
#define DET_THRESH_LOW      540   // below this -> dark

// ---------------------------------------------------------------------------
// Optical link timing
// ---------------------------------------------------------------------------
#ifndef BIT_US
#define BIT_US            1000UL  // one Manchester bit = 1 ms -> ~1 kbit/s raw
#endif
#if BIT_US < 200 || (BIT_US % 2) != 0
#error "BIT_US must be even and at least 200 microseconds."
#endif
#define PREAMBLE_BITS     24      // zeros sent first so the receiver can lock on
#define LOCK_EDGES        8       // regular falling edges needed to declare lock
#define SYNC_BYTE         0xB5    // marks the start of the frame after the preamble

// These scale with BIT_US, so slowing the link down (BIT_US 2000, 4000...)
// doesn't break the handshake.
#define IDLE_HUNT_MS     ((12UL * BIT_US + 999UL) / 1000UL)
#define ACTIVITY_HUNT_MS ((30UL * BIT_US + 999UL) / 1000UL)
// Receiver must leave CONFIRM wait before sender retries a lost ECHO.
#define CONFIRM_WAIT_MS  (350UL + (160UL * BIT_US + 999UL) / 1000UL)
#define ECHO_WAIT_MS     (1500UL + (256UL * BIT_US + 999UL) / 1000UL)
#define TURNAROUND_MS     30UL    // quiet gap before answering a frame
#define MAX_TRIES         3

// ---------------------------------------------------------------------------
// Pre-shared Ascon-128 key (16 bytes). Both boards MUST have the same one.
// Change it from this example before you demo anything.
// ---------------------------------------------------------------------------
#define LINK_KEY_INIT { 0x4F,0x70,0x74,0x69,0x4C,0x69,0x6E,0x6B, \
                        0x32,0x39,0x30,0x2D,0x4B,0x65,0x79,0x21 }
