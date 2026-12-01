/*
  OpticalLink: ELEC 290 laser communicator (Arduino Uno WiFi Rev2)

  phone --BLE--> [compress: heatshrink] -> [encrypt: Ascon-128] -> laser ~~~>
  ~~~> detector -> [decrypt + verify] -> [decompress] -> TFT + LED + buzzer

  Libraries to install (Library Manager):
    Adafruit GFX Library, Adafruit ST7735 and ST7789 Library
    (+ ArduinoBLE only if you turn USE_BLE on in config.h, see the note there)
  (heatshrink and Ascon-128 are already in the src/ folder.)

  Before flashing: set DEVICE_ID (0 on one board, 1 on the other) and check
  the "guessed" pins in config.h. Open the Serial Monitor at 115200 baud.

  Sending something:
    * Serial Monitor (115200 baud, "Newline" line ending): type text + Enter.
      "/img" sends a built-in 32x32 test image, "/det" prints the live
      detector reading, "/help" lists commands.
    * Phone over BLE (only with USE_BLE 1): connect to "OpticalLink-<id>" in
      nRF Connect / LightBlue and write text to the INPUT characteristic. A
      message ends with a newline, or after 0.6 s of silence (writes are
      limited to 20 bytes, so long text arrives in pieces). An image is raw
      bytes: 0x02, width, height, then the pixel rows (1 bit per pixel, MSB
      first, each row padded to a whole byte).

  Handshake (what you chose): DATA -> ECHO -> CONFIRM.
    The receiver only shows the message once the sender has confirmed that it
    got the echo, so both sides agree the message went through.
*/

#include <SPI.h>
#include <EEPROM.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "config.h"
#if USE_BLE
#include <ArduinoBLE.h>
#endif
#if USE_WIFI
#include <WiFiNINA.h>
#include "web_page.h"
#endif
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

#include "hal.h"
#include "link_phy.h"
#include "link_frame.h"
#include "link_pipeline.h"

// ------------------------------- hardware ----------------------------------

Adafruit_ST7789 tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_MOSI, PIN_TFT_SCLK, PIN_TFT_RST);  // software SPI
static const int HEADER_H = 26;

#define STR_(x) #x
#define STR(x) STR_(x)
#if USE_BLE
BLEService linkSvc("7D3C0000-5B1E-4C7A-9E0F-2A6D5B8E1C01");
BLECharacteristic inChar("7D3C0001-5B1E-4C7A-9E0F-2A6D5B8E1C01",
                         BLEWrite | BLEWriteWithoutResponse, 20);
BLECharacteristic statusChar("7D3C0002-5B1E-4C7A-9E0F-2A6D5B8E1C01",
                             BLERead | BLENotify, 20);
#endif
#if USE_BLE
static bool bleOk = false;
#else
static const bool bleOk = false;
#endif

// ------------------------------- LED / buzzer ------------------------------

struct Rgb { uint8_t r, g, b; };
static const Rgb LED_OFF   = {0, 0, 0};
static const Rgb LED_IDLE  = {0, 0, 150};     // blue = standby
static const Rgb LED_TX    = {255, 150, 0};   // yellow = sending
static const Rgb LED_RX    = {255, 150, 0};   // yellow = receiving
static const Rgb LED_OK    = {0, 255, 0};     // green
static const Rgb LED_ERR   = {255, 0, 0};     // red

static uint32_t ledHoldUntil = 0;
static bool ledHold = false;

static void setLed(const Rgb &c) {
  // Common anode: 255 on the pin = off, 0 = fully on.
  analogWrite(PIN_LED_R, 255 - c.r);
  analogWrite(PIN_LED_G, 255 - c.g);
  analogWrite(PIN_LED_B, 255 - c.b);
}

static void holdLed(const Rgb &c, uint32_t ms) {
  setLed(c);
  ledHold = true;
  ledHoldUntil = millis() + ms;
}

// Passive buzzer: needs tone() to make sound. Piezos are loudest around
// 2-4 kHz, so the tunes sit high on purpose.
// (On the Uno WiFi Rev2, tone() borrows timer TCB1, which also does PWM on
//  pin 3, so keep the RGB LED off pin 3.)
//
// A tune is a flat list of pairs: frequency (Hz), length (ms). 0 Hz = rest.
// (Plain uint16_t arrays on purpose: the Arduino IDE auto-generates function
//  prototypes above any struct, so a custom type in a signature won't compile.)

// Notes (Hz)
#define N_G5  784
#define N_FS5 740
#define N_F5  698
#define N_C7  2093
#define N_E7  2637
#define N_G7  3136
#define N_C8  4186
#define N_E8  5274

static const uint16_t *activeSong = nullptr;
static uint8_t songValues = 0, songIndex = 0;
static uint32_t nextNoteMs = 0;

static void stopSong() {
  if (activeSong) noTone(PIN_BUZZER);
  activeSong = nullptr;
}

static void pollSong() {
  if (!activeSong || (int32_t)(millis() - nextNoteMs) < 0) return;
  noTone(PIN_BUZZER);
  if (songIndex + 1 >= songValues) { activeSong = nullptr; return; }
  const uint16_t hz = activeSong[songIndex++], ms = activeSong[songIndex++];
  if (hz) tone(PIN_BUZZER, hz, ms);
  nextNoteMs = millis() + ms + ms / 6;
}

static void playNotes(const uint16_t *song, uint8_t values) {
  stopSong();
  activeSong = song; songValues = values; songIndex = 0; nextNoteMs = millis();
  pollSong();
}

static void beep(uint16_t ms) {
  tone(PIN_BUZZER, 2700, ms);
  delay(ms);
  noTone(PIN_BUZZER);
}

// Message received: quick "ding-ding" up.
static void beepOk() {
  static const uint16_t s[] = { N_C8, 70,  0, 30,  N_E8, 140 };
  playNotes(s, sizeof s / sizeof s[0]);
}

// Message SENT and confirmed: happy rising arpeggio, "ta-da!" (~0.6 s).
static void beepSent() {
  static const uint16_t s[] = {
    N_C7, 70,  N_E7, 70,  N_G7, 70,  N_C8, 140,  0, 40,  N_G7, 70,  N_C8, 220
  };
  playNotes(s, sizeof s / sizeof s[0]);
}

// Something failed: sad descending "wah-wah-wahhh" (~1.4 s).
static void beepErr() {
  static const uint16_t s[] = {
    N_G5, 260,  0, 60,  N_FS5, 260,  0, 60,  N_F5, 650
  };
  playNotes(s, sizeof s / sizeof s[0]);
}

// ------------------------------- display -----------------------------------

static void drawHeader(const char *txt, uint16_t fg, uint16_t bg) {
  tft.fillRect(0, 0, tft.width(), HEADER_H, bg);
  tft.setTextColor(fg);
  tft.setTextSize(2);
  tft.setCursor(6, 5);
  tft.print(txt);
}

static void clearBody() {
  tft.fillRect(0, HEADER_H, tft.width(), tft.height() - HEADER_H, ST77XX_BLACK);
}

static void showText(const uint8_t *s, size_t n) {
  clearBody();
  tft.setTextColor(ST77XX_WHITE);
  tft.setTextSize(n <= 80 ? 3 : 2);
  tft.setTextWrap(true);
  tft.setCursor(4, HEADER_H + 6);
  for (size_t i = 0; i < n; i++) {
    uint8_t c = s[i];
    tft.write((c == '\n' || (c >= 0x20 && c < 0x7F)) ? c : '?');
  }
}

// m = [MSG_IMG1][w][h][rows...]
static void showImage(const uint8_t *m, size_t n) {
  if (n < 3) return;
  const uint8_t w = m[1], h = m[2];
  const size_t rb = (w + 7) / 8;
  if (w == 0 || h == 0 || n != 3 + rb * h) {
    clearBody();
    tft.setCursor(4, HEADER_H + 6);
    tft.setTextColor(ST77XX_RED);
    tft.setTextSize(2);
    tft.print(F("bad image"));
    return;
  }
  clearBody();
  const int availW = tft.width(), availH = tft.height() - HEADER_H;
  int sc = min(availW / w, availH / h);
  if (sc < 1) sc = 1;
  const int ox = (availW - w * sc) / 2;
  const int oy = HEADER_H + (availH - h * sc) / 2;
  for (uint8_t y = 0; y < h; y++) {
    const uint8_t *row = m + 3 + (size_t)y * rb;
    uint8_t x = 0;
    while (x < w) {
      if (row[x >> 3] & (0x80 >> (x & 7))) {
        uint8_t x0 = x;
        while (x < w && (row[x >> 3] & (0x80 >> (x & 7)))) x++;
        tft.fillRect(ox + x0 * sc, oy + y * sc, (x - x0) * sc, sc, ST77XX_WHITE);
      } else {
        x++;
      }
    }
  }
}

// ------------------------------- state -------------------------------------

static uint8_t txMsg[MAX_MSG];        // outgoing message: [type][data...]
static size_t  txLen = 0;
static bool    txReady = false;

static uint8_t rxMsg[MAX_MSG + 1];    // incoming message after decompression
static uint8_t wire[WIRE_MAX];        // the frame on the wire (both directions)
static uint8_t ctl[CTL_MAX];          // small ECHO / CONFIRM frames

static uint32_t bootCount = 0;
static uint16_t nextSeq = 0;
static bool     peerKnown = false;
static uint32_t peerBoot = 0;
static uint16_t peerSeq = 0;
static uint32_t lastActivityMs = 0;

#if USE_WIFI
static char lastStatus[21] = "standby";
#endif
static void notify(const char *s) {
#if USE_WIFI
  strncpy(lastStatus, s, sizeof lastStatus - 1);
#endif
#if USE_BLE
  if (!bleOk) return;
  size_t n = strlen(s);
  if (n > 20) n = 20;
  statusChar.writeValue((const uint8_t *)s, (int)n);
#else
  (void)s;
#endif
}

static void status(const char *s, uint16_t fg, uint16_t bg) {
  drawHeader(s, fg, bg);
  notify(s);
  Serial.println(s);
}

// --------------------------- input assembly (BLE / Serial) -----------------

static size_t   inLen = 0;
static bool     inIsImage = false;
static uint32_t inLastMs = 0;

static void inputReset() { inLen = 0; inIsImage = false; }

static void inputFinish() {
  if (inLen > 1) { txLen = inLen; txReady = true; }
  inLen = 0;
  inIsImage = false;
}

static void inputAppend(const uint8_t *d, size_t n) {
  if (n == 0) return;
  if (inLen == 0 && n == 1 && (d[0] == '\r' || d[0] == '\n')) return;
  if (txReady) { notify("busy"); return; }       // previous message hasn't left yet
  inLastMs = millis();

  if (inLen == 0) {                              // first byte decides what this is
    inIsImage = (d[0] == MSG_IMG1);
    txMsg[0] = inIsImage ? MSG_IMG1 : MSG_TEXT;
    inLen = 1;
    if (inIsImage) { d++; n--; }                 // the phone's type byte replaces ours
  }
  while (n--) {
    uint8_t ch = *d++;
    if (!inIsImage) {
      if (ch == '\n') { inputFinish(); return; }
      if (ch == '\r') continue;
    }
    if (inLen >= MAX_MSG) { notify("too long"); inputReset(); return; }
    txMsg[inLen++] = ch;
  }
  if (inIsImage && inLen >= 3) {
    if (txMsg[1] == 0 || txMsg[2] == 0 ||
        3 + (size_t)((txMsg[1] + 7) / 8) * txMsg[2] > MAX_MSG) {
      notify("bad image"); inputReset(); return;
    }
    if (inLen == 3 + (size_t)((txMsg[1] + 7) / 8) * txMsg[2]) inputFinish();
  }
}

// A built-in 32x32 test picture: ring, two eyes and a smile.
static void makeTestImage() {
  const uint8_t W = 32, H = 32;
  txMsg[0] = MSG_IMG1; txMsg[1] = W; txMsg[2] = H;
  memset(txMsg + 3, 0, (W / 8) * H);
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      int cx = 2 * x - 31, cy = 2 * y - 31;          // centre = 0, range -31..31
      long d2 = (long)cx * cx + (long)cy * cy;
      long e1 = (long)(cx + 10) * (cx + 10) + (long)(cy + 8) * (cy + 8);
      long e2 = (long)(cx - 10) * (cx - 10) + (long)(cy + 8) * (cy + 8);
      bool on = (d2 >= 27L * 27 && d2 <= 30L * 30) ||
                e1 <= 36 || e2 <= 36 ||
                (cy > 4 && d2 >= 17L * 17 && d2 <= 20L * 20);
      if (on) txMsg[3 + y * (W / 8) + (x >> 3)] |= 0x80 >> (x & 7);
    }
  }
  txLen = 3 + (W / 8) * H;
  txReady = true;
}

// ------------------------------- WiFi phone page ---------------------------
#if USE_WIFI
WiFiServer web(80);
static bool wifiOk = false;

static bool readLine(WiFiClient &c, char *buf, size_t cap, uint32_t timeoutMs) {
  size_t n = 0;
  uint32_t end = millis() + timeoutMs;
  while ((int32_t)(end - millis()) > 0) {
    if (!c.available()) { if (!c.connected()) break; continue; }
    char ch = (char)c.read();
    if (ch == '\n') { buf[n] = 0; return true; }
    if (ch != '\r' && n < cap - 1) buf[n++] = ch;
  }
  buf[n] = 0;
  return false;
}

static void reply(WiFiClient &c, const char *code, const char *body) {
  c.print(F("HTTP/1.1 ")); c.print(code);
  c.print(F("\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n"));
  c.print(body);
}

// HTTP header names are ASCII case-insensitive. Avoid the nonstandard strings.h.
static bool httpHeaderStartsWith(const char *line, const char *prefix) {
  while (*prefix) {
    char c = *line++;
    if (c == '\0') return false;
    if (c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
    if (c != *prefix++) return false;
  }
  return true;
}

static void wifiPoll() {
  WiFiClient c = web.available();
  if (!c) return;
  char line[64], first[24];
  if (!readLine(c, first, sizeof first, 1000)) { c.stop(); return; }
  long len = 0;
  for (;;) {                                         // headers
    if (!readLine(c, line, sizeof line, 1000)) { c.stop(); return; }
    if (line[0] == 0) break;
    if (httpHeaderStartsWith(line, "content-length:")) len = atol(line + 15);
  }
  if (!strncmp(first, "GET / ", 6)) {
    sendPage(c);
  } else if (!strncmp(first, "GET /s ", 7)) {
    reply(c, "200 OK", lastStatus);
  } else if (!strncmp(first, "POST /", 6) && (first[6] == 't' || first[6] == 'i')) {
    bool isText = (first[6] == 't');
    if (len <= 0 || len > (isText ? MAX_MSG - 1 : MAX_MSG)) {
      reply(c, "400 Bad Request", "too long or empty");
    } else if (txReady || inLen > 0) {
      reply(c, "503 Busy", "busy, try again in a moment");
    } else {
      // Read the entire HTTP body before queuing. Preserve embedded newlines.
      size_t used = isText ? 1 : 0;
      if (isText) txMsg[0] = MSG_TEXT;
      long left = len;
      uint32_t end = millis() + 3000;
      while (left > 0 && (int32_t)(end - millis()) > 0) {
        int n = c.read(txMsg + used, (size_t)left);
        if (n <= 0) { if (!c.connected()) break; continue; }
        used += (size_t)n; left -= n;
      }
      bool valid = left == 0;
      if (!isText) valid = valid && used >= 3 && txMsg[0] == MSG_IMG1 &&
        txMsg[1] && txMsg[2] && used == 3 + (size_t)((txMsg[1] + 7) / 8) * txMsg[2];
      if (valid) {
        txLen = used; txReady = true;
        strcpy(lastStatus, "queued"); reply(c, "200 OK", "queued");
      } else { inputReset(); reply(c, "400 Bad Request", "could not read it"); }
    }
  } else {
    reply(c, "404 Not Found", "no");
  }
  c.stop();
}
#endif

// ------------------------------- serial commands ---------------------------

static void printDetector() {
#if DETECTOR_ANALOG
  Serial.println(F("detector (raw 0-1023 / seen-as-light), 8 s:"));
#else
  Serial.println(F("detector (digital 0/1 / seen-as-light), 8 s:"));
#endif
  for (uint8_t i = 0; i < 80; i++) {
#if DETECTOR_ANALOG
    Serial.print(analogRead(PIN_DETECTOR));
#else
    Serial.print(digitalRead(PIN_DETECTOR));
#endif
    Serial.print(F("  "));
    Serial.println(hal_light() ? F("LIGHT") : F("dark"));
    delay(100);
  }
}

static void runCommand(const char *c) {
  if (!strcmp(c, "img")) {
    if (txReady || inLen) { Serial.println(F("busy")); return; }
    makeTestImage(); Serial.println(F("queued test image"));
  }
  else if (!strcmp(c, "det")) printDetector();
  else if (!strcmp(c, "on")) {                    // steady laser, for aiming and /det tests
    Serial.println(F("laser ON for 10 s - never look into the beam, aim it at the other detector"));
    hal_laser(true); delay(10000); hal_laser(false);
    Serial.println(F("laser off"));
  }
  else Serial.println(F("commands: /img  /det  /on   (anything else is sent as text)"));
}

static char    cmdBuf[16];
static uint8_t cmdLen = 0;
static bool    cmdMode = false;

static void serialPoll() {
  while (Serial.available()) {
    uint8_t ch = (uint8_t)Serial.read();
    if (!cmdMode && inLen == 0 && ch == '/') { cmdMode = true; cmdLen = 0; continue; }
    if (cmdMode) {
      if (ch == '\n' || ch == '\r') {
        if (cmdLen) { cmdBuf[cmdLen] = 0; runCommand(cmdBuf); }
        cmdMode = false; cmdLen = 0;
      } else if (cmdLen < sizeof(cmdBuf) - 1) {
        cmdBuf[cmdLen++] = (char)ch;
      }
      continue;
    }
    inputAppend(&ch, 1);
  }
}

// ------------------------------- link: shared ------------------------------

static bool rdByte(uint8_t *b) { return phy_rx_byte(b); }

// Keep the preamble detector running during a handshake; slicing reset its lock.
static bool waitLock(uint32_t totalMs) {
  return phy_hunt(totalMs);
}

static void deliver(const DataHdr &h, int n) {
  char hdr[32];
  snprintf(hdr, sizeof hdr, "RX #%u OK", (unsigned)h.seq);
  if (rxMsg[0] == MSG_TEXT)      showText(rxMsg + 1, (size_t)n - 1);
  else if (rxMsg[0] == MSG_IMG1) showImage(rxMsg, (size_t)n);
  else { clearBody(); }
  status(hdr, ST77XX_BLACK, ST77XX_GREEN);
  if (rxMsg[0] == MSG_TEXT) {                    // tell the phone what arrived
    Serial.print(F("message: ")); Serial.write(rxMsg + 1, (size_t)n - 1); Serial.println();
    char b[21]; size_t k = (size_t)n - 1; if (k > 20) k = 20;
    memcpy(b, rxMsg + 1, k); b[k] = 0; notify(b);
  }
  holdLed(LED_OK, 3000);
  beepOk();
}

static void fail(const char *why) {
  status(why, ST77XX_WHITE, ST77XX_RED);
  holdLed(LED_ERR, 3000);
  beepErr();
}

// ------------------------------- link: receive -----------------------------

// Returns true if a frame started (so the caller knows the line was busy).
static bool handleIncoming() {
  if (!phy_hunt(phy_activity() ? ACTIVITY_HUNT_MS : IDLE_HUNT_MS)) return false;
  // Read immediately after sync. LED/PWM work can steal a Manchester edge.
  int n = frame_read(rdByte, wire, sizeof wire);
  stopSong();
  setLed(LED_RX);
  if (n < 0) {
    Serial.print(F("rx frame error ")); Serial.println(n);
    setLed(LED_IDLE);
    return true;
  }
  if (wire[0] != FT_DATA) { setLed(LED_IDLE); return true; }   // stray ECHO/CONFIRM

  const uint16_t dataCrc = frame_crc_field(wire, (size_t)n);
  DataHdr h;
  int m = pipe_open_data(wire, (size_t)n, rxMsg, MAX_MSG, &h);
  if (m < 0) {
    Serial.print(F("rx open failed ")); Serial.println(m);   // -2 = wrong key / tampered
    fail(m == -2 ? "AUTH FAILED" : "BAD FRAME");
    return true;
  }
  if (h.sender == DEVICE_ID) { setLed(LED_IDLE); return true; }  // our own reflection
  if (peerKnown && !(h.boot > peerBoot || (h.boot == peerBoot && h.seq > peerSeq))) {
    Serial.println(F("replay/duplicate dropped"));
    setLed(LED_IDLE);
    return true;
  }
  Serial.print(F("rx ok: frame ")); Serial.print(n);
  Serial.print(F(" B -> message ")); Serial.print(m); Serial.println(F(" B"));

  // 2) ECHO
  delay(TURNAROUND_MS);
  setLed(LED_TX);
  size_t e = frame_make_echo(ctl, DEVICE_ID, h.seq, dataCrc);
  phy_tx(ctl, e);
  setLed(LED_RX);

  // 3) wait for CONFIRM
  bool confirmed = false;
  uint32_t end = millis() + CONFIRM_WAIT_MS;
  while (!confirmed) {
    int32_t left = (int32_t)(end - millis());
    if (left <= 0 || !waitLock((uint32_t)left)) break;
    int k = frame_read(rdByte, ctl, sizeof ctl);
    if (k == 6 && ctl[0] == FT_CONF && ctl[1] == h.sender &&
        (uint16_t)(ctl[2] | ((uint16_t)ctl[3] << 8)) == h.seq)
      confirmed = true;
  }
  if (!confirmed) {
    // Return to listening immediately: the sender may retry a lost ECHO.
    status("NO CONFIRM", ST77XX_WHITE, ST77XX_RED);
    holdLed(LED_ERR, 3000);
    return true;
  }

  peerKnown = true; peerBoot = h.boot; peerSeq = h.seq;
  deliver(h, m);
  return true;
}

// ------------------------------- link: send --------------------------------

static void doSend() {
  stopSong();
  if (nextSeq == UINT16_MAX) {
    if (bootCount == UINT32_MAX) { txReady = false; fail("COUNTER FULL"); return; }
    ++bootCount; EEPROM.put(0, bootCount); nextSeq = 0;
  }
  const uint16_t seq = ++nextSeq;
  size_t flen = pipe_build_data(wire, txMsg, txLen, DEVICE_ID, bootCount, seq);
  txReady = false;                               // txMsg is free again
  if (flen == 0) { fail("TOO BIG"); return; }

  Serial.print(F("tx: message ")); Serial.print(txLen);
  Serial.print(F(" B -> frame ")); Serial.print(flen);
  Serial.print(F(" B (~")); Serial.print((flen + 4 + PREAMBLE_BITS / 8) * 8UL * BIT_US / 1000UL);
  Serial.println(F(" ms on air)"));

  const uint16_t myCrc = frame_crc_field(wire, flen);
  status("SENDING...", ST77XX_BLACK, ST77XX_YELLOW);

  bool ok = false;
  for (uint8_t attempt = 1; attempt <= MAX_TRIES && !ok; attempt++) {
    setLed(LED_TX);
    phy_tx(wire, flen);                          // 1) DATA
    setLed(LED_RX);

    uint32_t end = millis() + ECHO_WAIT_MS;      // 2) wait for ECHO
    while (!ok) {
      int32_t left = (int32_t)(end - millis());
      if (left <= 0 || !waitLock((uint32_t)left)) break;
      int k = frame_read(rdByte, ctl, sizeof ctl);
      if (k == 8 && ctl[0] == FT_ECHO && ctl[1] != DEVICE_ID &&
          (uint16_t)(ctl[2] | ((uint16_t)ctl[3] << 8)) == seq &&
          (uint16_t)(ctl[4] | ((uint16_t)ctl[5] << 8)) == myCrc)
        ok = true;
    }
    if (!ok) {
      Serial.print(F("no echo, attempt ")); Serial.println(attempt);
      delay(random(40, 200));                    // random backoff against collisions
    }
  }

  if (!ok) { fail("NO ECHO"); notify("failed"); return; }

  // 3) CONFIRM, sent twice so one lost frame doesn't leave the receiver hanging
  size_t c = frame_make_conf(ctl, DEVICE_ID, seq);
  for (uint8_t i = 0; i < 2; i++) {
    delay(TURNAROUND_MS);
    setLed(LED_TX);
    phy_tx(ctl, c);
  }
  // No final ACK in DATA/ECHO/CONFIRM: cannot prove receiver got CONFIRM.
  status("CONFIRM SENT", ST77XX_BLACK, ST77XX_GREEN);
  notify("confirm sent");
  holdLed(LED_OK, 3000);
  beepSent();
}

// ------------------------------- arduino -----------------------------------

void setup() {
  Serial.begin(115200);                          // don't wait for the monitor

  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  setLed(LED_OFF);
  hal_init();

  tft.init(240, 320);                            // try init(240, 320, SPI_MODE3) if blank
  tft.setRotation(1);                            // landscape, 320 x 240
  tft.fillScreen(ST77XX_BLACK);

  // Boot counter in EEPROM: part of the nonce, so a reboot can't repeat one.
  EEPROM.get(0, bootCount);
  if (bootCount == 0xFFFFFFFFUL) bootCount = 0;  // fresh chip
  bootCount++;
  EEPROM.put(0, bootCount);

  randomSeed((uint32_t)analogRead(A5) + micros() + DEVICE_ID * 7919UL);

#if USE_BLE
  bleOk = BLE.begin();
  if (bleOk) {
    BLE.setLocalName("OpticalLink-" STR(DEVICE_ID));
    BLE.setAdvertisedService(linkSvc);
    linkSvc.addCharacteristic(inChar);
    linkSvc.addCharacteristic(statusChar);
    BLE.addService(linkSvc);
    BLE.advertise();
  } else {
    Serial.println(F("BLE failed to start (check NINA firmware). Serial input still works."));
  }
#endif

#if USE_WIFI
  drawHeader("STARTING WIFI", ST77XX_BLACK, ST77XX_YELLOW);
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println(F("WiFi module not found"));
  } else {
    wifiOk = (WiFi.beginAP("OpticalLink-" STR(DEVICE_ID), WIFI_PASS) != WL_AP_FAILED);
    if (wifiOk) { web.begin(); Serial.println(F("WiFi hotspot up: join it, browse to 192.168.4.1")); }
    else Serial.println(F("WiFi hotspot failed to start"));
  }
#endif
  drawHeader("STANDBY", ST77XX_WHITE, ST77XX_BLUE);
  tft.setCursor(6, HEADER_H + 10);
  tft.setTextColor(ST77XX_WHITE);
  tft.setTextSize(2);
  tft.print(F("OpticalLink-" STR(DEVICE_ID)));
#if USE_WIFI
  if (wifiOk) { tft.setCursor(6, HEADER_H + 40); tft.setTextSize(2); tft.print(F("WiFi: 192.168.4.1")); }
#endif

  Serial.print(F("OpticalLink-")); Serial.print(DEVICE_ID);
  Serial.print(F(" ready, boot #")); Serial.println(bootCount);
  Serial.println(F("type text + Enter to send, /help for commands"));
  setLed(LED_IDLE);
}

void loop() {
  // Poll the optical channel before slower phone/UI work, even if a single
  // sample did not see an edge.
  if (handleIncoming()) { lastActivityMs = millis(); return; }
  pollSong();
#if USE_BLE
  BLE.poll();
  if (bleOk && inChar.written()) {
    uint8_t buf[20];
    int n = inChar.valueLength();
    if (n > 20) n = 20;
    n = inChar.readValue(buf, n);
    if (n > 0) inputAppend(buf, (size_t)n);
  }
#endif
  serialPoll();
#if USE_WIFI
  if (wifiOk) wifiPoll();
#endif

  uint32_t now = millis();
  if (inLen > 1 && !inIsImage && now - inLastMs > 600) inputFinish();      // text, no newline
  if (inLen > 0 && now - inLastMs > 4000) { notify("input timeout"); inputReset(); }

  if (handleIncoming()) { lastActivityMs = millis(); return; }
  if (phy_activity()) lastActivityMs = millis();
  if (txReady && millis() - lastActivityMs > 100) doSend();   // only talk on a quiet line

  if (ledHold && (int32_t)(millis() - ledHoldUntil) >= 0) {
    ledHold = false;
    setLed(LED_IDLE);
    drawHeader("STANDBY", ST77XX_WHITE, ST77XX_BLUE);   // message stays on screen below
  }
}