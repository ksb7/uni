// Display ECU: ESP32-3248S035. Shows the data received from the WT32 over UART.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "frame.h"

#define USB_TEST 1            // 1 = also accept frames typed over USB. Set 0 for the thesis demo.

constexpr int LINK_RX_PIN = 35;
constexpr int BACKLIGHT_PIN = 27;
constexpr uint32_t TIMEOUT_MS = 3000;

// Layout for 320x480 portrait
constexpr int LEFT = 30, RIGHT = 290, ODO_Y = 425;

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 panel;
  lgfx::Bus_SPI bus;
public:
  LGFX() {
    auto b = bus.config();
    b.spi_host   = HSPI_HOST;
    b.spi_mode   = 0;
    b.freq_write = 40000000;
    b.pin_sclk   = 14;
    b.pin_mosi   = 13;
    b.pin_miso   = 12;
    b.pin_dc     = 2;
    bus.config(b);
    panel.setBus(&bus);

    auto p = panel.config();
    p.pin_cs       = 15;
    p.pin_rst      = -1;      // tied to the ESP32 EN line
    p.pin_busy     = -1;
    p.panel_width  = 320;
    p.panel_height = 480;
    p.readable     = false;
    p.invert       = false;   // change if colours look inverted
    p.rgb_order    = false;   // change if red and blue are swapped
    panel.config(p);
    setPanel(&panel);
  }
};

LGFX lcd;
HardwareSerial ecuLink(2);

struct LineReader {
  char buf[FRAME_MAX];
  size_t len = 0;
  bool overflow = false;
};
LineReader ecuReader, usbReader;

uint32_t lastValidMs = 0;
VehicleData shown;
uint32_t rejected = 0;
bool hasData = false;

void drawText(const char *text, int x, int y, const lgfx::IFont *font,
              lgfx::textdatum_t datum, uint16_t color = TFT_WHITE) {
  lcd.setFont(font);
  lcd.setTextDatum(datum);
  lcd.setTextColor(color, TFT_BLACK);
  lcd.drawString(text, x, y);
}

void drawSeparator(int y) {
  lcd.fillRect(LEFT, y, RIGHT - LEFT, 2, TFT_WHITE);
}

// Clears one value area, then draws the new text inside it
void drawField(int boxX, int boxY, int boxW, int boxH, const char *text, int x, int y,
               const lgfx::IFont *font, lgfx::textdatum_t datum, uint16_t color) {
  lcd.fillRect(boxX, boxY, boxW, boxH, TFT_BLACK);
  drawText(text, x, y, font, datum, color);
}

void showClock(const char *t, uint16_t c) {
  drawField(55, 25, 180, 50, t, 60, 50, &fonts::FreeSans24pt7b, middle_left, c);
}
void showRange(const char *t, uint16_t c) {
  drawField(60, 235, 200, 50, t, 160, 260, &fonts::FreeSans24pt7b, middle_center, c);
}
void showTemp(const char *t, uint16_t c) {
  drawField(50, 305, 132, 48, t, 180, 330, &fonts::FreeSans24pt7b, middle_right, c);
}
void showOdometer(const char *t, uint16_t c) {
  drawField(LEFT, ODO_Y - 22, 160, 44, t, LEFT, ODO_Y, &fonts::FreeSans18pt7b, middle_left, c);
}
void showTrip(const char *t, uint16_t c) {
  drawField(192, ODO_Y - 22, RIGHT - 192, 44, t, RIGHT, ODO_Y, &fonts::FreeSans18pt7b, middle_right, c);
}

// Draws only the values that changed, which avoids flicker
void showData(const VehicleData &d, bool all) {
  char text[24];
  if (all || d.minuteOfDay != shown.minuteOfDay) {
    formatClock(d.minuteOfDay, text);
    showClock(text, TFT_WHITE);
  }
  if (all || d.rangeKm != shown.rangeKm) {
    snprintf(text, sizeof text, "%lu km", (unsigned long)d.rangeKm);
    showRange(text, TFT_WHITE);
  }
  if (all || d.tempTenths != shown.tempTenths) {
    long a = labs((long)d.tempTenths);
    snprintf(text, sizeof text, "%s%ld.%ld", d.tempTenths < 0 ? "-" : "", a / 10, a % 10);
    showTemp(text, TFT_WHITE);
  }
  if (all || d.odoKm != shown.odoKm) {
    snprintf(text, sizeof text, "%lu", (unsigned long)d.odoKm);
    showOdometer(text, TFT_WHITE);
  }
  if (all || d.tripTenths != shown.tripTenths) {
    snprintf(text, sizeof text, "%lu.%lu", (unsigned long)(d.tripTenths / 10),
             (unsigned long)(d.tripTenths % 10));
    showTrip(text, TFT_WHITE);
  }
  shown = d;
}

void showNoData() {
  showClock("--:--", TFT_RED);
  showRange("-- km", TFT_RED);
  showTemp("--.-", TFT_RED);
  showOdometer("NO DATA", TFT_RED);
  showTrip("--.-", TFT_RED);
}

void drawStaticScreen() {
  lcd.fillScreen(TFT_BLACK);
  drawSeparator(88);
  drawSeparator(298);

  // The font has no degree sign, so draw it as two small circles
  lcd.drawCircle(193, 319, 4, TFT_WHITE);
  lcd.drawCircle(193, 319, 3, TFT_WHITE);
  drawText("C", 200, 327, &fonts::FreeSans12pt7b, middle_left);
  drawSeparator(360);

  drawText("km", LEFT, 385, &fonts::FreeSans12pt7b, middle_left);
  drawText("trip", RIGHT, 385, &fonts::FreeSans12pt7b, middle_right);
}

// Kept off the screen so the layout stays clean
void reportRejected() {
  Serial.printf("Rejected frames: %lu\n", (unsigned long)rejected);
}

void handleLine(const char *line) {
  VehicleData d;
  if (!parseFrame(line, d)) {
    rejected++;
    reportRejected();
    return;
  }
  lastValidMs = millis();
  showData(d, !hasData);
  hasData = true;
}

void poll(Stream &in, LineReader &r) {
  for (int budget = 128; budget > 0 && in.available(); budget--) {
    char c = (char)in.read();
    if (c == '\r') continue;
    if (c == '\n') {
      r.buf[r.len] = '\0';
      if (r.overflow) { rejected++; reportRejected(); }
      else if (r.len > 0) handleLine(r.buf);
      r.len = 0;
      r.overflow = false;
    } else if (r.len < sizeof(r.buf) - 1) {
      r.buf[r.len++] = c;
    } else {
      r.overflow = true;
    }
  }
}

void setup() {
  Serial.begin(115200);
  ecuLink.begin(115200, SERIAL_8N1, LINK_RX_PIN, -1);   // receive only

  lcd.init();
  lcd.setRotation(0);                                   // portrait 320x480
  drawStaticScreen();
  showNoData();
  pinMode(BACKLIGHT_PIN, OUTPUT);
  digitalWrite(BACKLIGHT_PIN, HIGH);
}

void loop() {
  poll(ecuLink, ecuReader);
#if USB_TEST
  poll(Serial, usbReader);
#endif
  if (hasData && millis() - lastValidMs > TIMEOUT_MS) {
    hasData = false;
    showNoData();
  }
}
