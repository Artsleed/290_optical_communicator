// Hardware self-test: RGB LED, buzzer, 2.0" SPI TFT (ST7789 240x320 assumed)
// Board: Arduino Uno WiFi Rev2
// Libraries: Adafruit ST7735 and ST7789 Library, Adafruit GFX (Library Manager)

#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

// ---- Pins ----
#define BUZZER  7
#define LED_R   9
#define LED_G   5
#define LED_B   6
#define TFT_DC  8    // matches the working wiring: DC on D8
#define TFT_RST 4    // RST on D4
#define TFT_CS  10   // SCL(SCK)=D13, SDA(MOSI)=D11 are the hardware SPI pins

// Set true if the LED's long common leg goes to 5V instead of GND
const bool COMMON_ANODE = false;

// Software SPI: hardware SPI did not drive this display on this board, this does
#define TFT_MOSI 11
#define TFT_SCLK 13
Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_MOSI, TFT_SCLK, TFT_RST);

void setLed(uint8_t r, uint8_t g, uint8_t b) {
  if (COMMON_ANODE) { r = 255 - r; g = 255 - g; b = 255 - b; }
  analogWrite(LED_R, r);
  analogWrite(LED_G, g);
  analogWrite(LED_B, b);
}

// Fill the screen with a colour and print a label on it
void show(uint16_t bg, uint16_t fg, const char* line1, const char* line2) {
  tft.fillScreen(bg);
  tft.setTextColor(fg);
  tft.setTextSize(4);
  tft.setCursor(10, 90);
  tft.println(line1);
  tft.setTextSize(2);
  tft.setCursor(10, 150);
  tft.println(line2);
}

void setup() {
  Serial.begin(115200);
  pinMode(BUZZER, OUTPUT);
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  setLed(0, 0, 0);

  tft.init(240, 320);      // ST7789 2.0" native resolution
  tft.setRotation(1);      // landscape; try 0-3 if the image is rotated
  show(ST77XX_BLACK, ST77XX_WHITE, "SELF TEST", "starting...");
  delay(1000);
}

void loop() {
  show(ST77XX_RED,   ST77XX_WHITE, "RED",   "LED R (D9)");
  setLed(255, 0, 0); tone(BUZZER, 700, 250);  delay(1000);

  show(ST77XX_GREEN, ST77XX_BLACK, "GREEN", "LED G (D5)");
  setLed(0, 255, 0); tone(BUZZER, 1000, 250); delay(1000);

  show(ST77XX_BLUE,  ST77XX_WHITE, "BLUE",  "LED B (D6)");
  setLed(0, 0, 255); tone(BUZZER, 1500, 250); delay(1000);

  show(ST77XX_WHITE, ST77XX_BLACK, "WHITE", "all LEDs");
  setLed(255, 255, 255);                      delay(800);

  // Buzzer sweep
  show(ST77XX_BLACK, ST77XX_YELLOW, "BUZZER", "D7 sweep");
  setLed(0, 0, 0);
  for (int f = 400; f <= 2000; f += 200) { tone(BUZZER, f, 80); delay(100); }
  delay(500);

  // Geometry test: border + diagonals, checks edges and orientation
  tft.fillScreen(ST77XX_BLACK);
  tft.drawRect(0, 0, tft.width(), tft.height(), ST77XX_WHITE);
  tft.drawLine(0, 0, tft.width() - 1, tft.height() - 1, ST77XX_CYAN);
  tft.drawLine(tft.width() - 1, 0, 0, tft.height() - 1, ST77XX_MAGENTA);
  delay(1500);
}
