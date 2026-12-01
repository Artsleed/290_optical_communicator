# OpticalLink firmware review and patch

For Arduino Uno WiFi Rev2. The main sketch is `OpticalLink/OpticalLink.ino`.

## Install

1. Back up your original sketch folder. Copy the files in `OpticalLink/` into that folder (or copy the original `src/` directory into this `OpticalLink/` folder). The upload did not include `src/heatshrink` or `src/ascon`; retain the exact original libraries and source files. Do not put standalone test sketches in the same folder as the main sketch.
2. Use Arduino IDE, select Arduino Uno WiFi Rev2, and keep the original Adafruit GFX, ST7789 and WiFiNINA libraries. ArduinoBLE is only needed if enabled instead of WiFi.
3. Compile/upload with `DEVICE_ID 0` on board A and `DEVICE_ID 1` on board B, keeping the same key, bit timing, and polarity settings. Both boards should receive this patch. Do not change pin assignments unless they differ from your actual wiring.
4. Open Serial Monitor at 115200 baud. Test short text and then longer text, in both directions, under your approved optical safety setup. For a receiver-only diagnostic, `/det` now prints actual digital input 0/1 when digital mode is selected. It blocks normal operation for eight seconds, so do not use it during a normal message transfer.

## Changes

- `config.h`: retained main pin assignments, active-low detector, pull-up setting and 1000 us bit duration. Shorter confirmation wait and longer ECHO wait to prevent retries overlapping the previous confirmation wait. Reject incompatible interface settings and invalid device IDs.
- `OpticalLink.ino`: continuous preamble search during handshakes, periodic idle scanning, read immediately after sync before LED updates, nonblocking buzzer patterns, no blocking failure tune on missing confirmation, full HTTP body validation (including multiline text), digital-mode diagnostic, protection against sequence wrap within one boot counter, corrected sender status (`CONFIRM SENT`).
- `link_phy.cpp`: resume searching after false preamble/sync failure.
- `link_frame.cpp`: reject insufficient DATA header capacity before writing, reject oversized lengths before arithmetic and reading, unsigned CRC shift.
- `link_pipeline.cpp`: validate ciphertext length and encryption result; unsigned sequence shift.
- `web_page.h`: update terminal status and stop polling on HTTP submission errors.

## Important limitations

- The three-stage DATA/ECHO/CONFIRM protocol is retained. Since no final acknowledgment returns from the receiver, CONFIRM SENT does not prove delivery. An optical link with mounting problems still requires a mechanical fix. No laser power, pulse rate, pin mapping, or beam geometry changes were made.
- WiFi/HTTP, TFT drawing, and the explicit diagnostic commands can still block reception. This patch is not an interrupt-based real-time receive implementation. Hardware testing is required to determine whether further changes are necessary.
- Original `ir-detector-test` toggles D9 and enables an internal pull-up; main firmware toggles D3 and has the pull-up disabled. Original `tft_test2.ino` uses DC D9 and RST D8; main firmware uses DC D8 and RST D4. These are configuration differences, not proof of incorrect final wiring. Standalone sketches are intentionally not bundled in this main sketch folder.
- Full Arduino compilation and encryption/compression tests were not possible: Arduino toolchain and bundled source libraries were not provided. No claim of hardware verification is made.

## Host tests

From this folder on a system with g++:

    g++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined -I OpticalLink tests/host_test.cpp OpticalLink/link_frame.cpp OpticalLink/link_phy.cpp -o host_test
    ./host_test

Passed in the review environment at 1000 us per bit (ASan/UBSan), and at 2000 and 4000 us per bit (without sanitizers): CRC known vector, control frames, truncated/oversized frames, guard bytes, maximum payload, corrupted CRC, 13 simulated receive start offsets, and false-preamble recovery. These are simulated ideal digital signals, not physical measurements.

## Header compatibility fix

`<string.h>` remains explicitly included in the main sketch and link_pipeline.cpp. It is a standard C toolchain header, not an Arduino library or project file. The nonstandard `<strings.h>` and its `strncasecmp` call have been removed; HTTP header matching uses a small local ASCII case-insensitive helper. If the compiler cannot find `<string.h>` itself, reinstall the Arduino megaAVR Boards package via Boards Manager and select Arduino Uno WiFi Rev2. Do not create a project-local imitation of the compiler header. Original src/heatshrink and src/ascon are still required.
