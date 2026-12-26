#include "display.h"
#include "config.h"
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <math.h>

static const int   SW  = 128;                   // screen width = height in pixels
static const int   CW  = 88;                    // animation canvas 88x88 (15 KB) at (CX0, CY0)
static const int   CX0 = 20, CY0 = 30;
static const int   SPL = 120;                   // splash canvas 120x120 (29 KB), freed after the splash
static const float TAU = 6.2831853f;

static Adafruit_ST7735 tft(TFT_CS, TFT_DC, TFT_RST);   // hardware SPI
static GFXcanvas16*    canvas = nullptr;        // allocated only while an animation screen is up

static uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static inline float clamp01(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
static uint8_t  cl8(float v) { return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v)); }
static uint16_t rgbf(float r, float g, float b) { return rgb(cl8(r), cl8(g), cl8(b)); }

static const uint16_t C_BG   = 0x0000;
static const uint16_t C_FG   = 0xFFFF;
static const uint16_t C_DIM  = rgb(120, 120, 120);
static const uint16_t C_ACC  = rgb(0, 200, 160);
static const uint16_t C_RED  = rgb(230, 50, 50);
static const uint16_t C_PILL = rgb(245, 245, 245);

// ---- change cache: only redraw what changed (no full-screen flicker) ----
static int8_t   shown_ = -1;
static uint8_t  lastMin_, lastSec_, lastLeft_;
static bool     lastValid_;
static char     lastL1_[40], lastL2_[40], lastStatus_[24];
static uint32_t lastFrame_ = 0, enterMs_ = 0;

static void cache(char* dst, const char* src, size_t n) { strncpy(dst, src ? src : "", n - 1); dst[n - 1] = 0; }

static void centered(const char* s, int y, uint8_t size, uint16_t fg, bool clearBand) {
  if (clearBand) tft.fillRect(0, y, SW, 8 * size, C_BG);
  int w = strlen(s) * 6 * size;
  tft.setTextSize(size);
  tft.setTextColor(fg, C_BG);                   // opaque glyphs: overwrite without clearing
  tft.setCursor(w < SW ? (SW - w) / 2 : 0, y);
  tft.print(s);
}

static void freeCanvas() { if (canvas) { delete canvas; canvas = nullptr; } }

static void polar(int cx, int cy, float r, float a, int& x, int& y) {
  x = cx + (int)lroundf(cosf(a) * r);
  y = cy + (int)lroundf(sinf(a) * r);
}

void displayInit() {
  tft.initR(TFT_INIT_TAB);                      // 1.44" 128x128 ST7735
  tft.setRotation(TFT_ROTATION);
  tft.fillScreen(C_BG);
}

// ================= IDLE: time + status =================
static void drawIdle(const DisplayInfo& d) {
  bool full = (shown_ != (int8_t)Screen::IDLE);
  if (full) {
    tft.fillScreen(C_BG);
    shown_ = (int8_t)Screen::IDLE;
    lastMin_ = lastSec_ = lastLeft_ = 255; lastValid_ = !d.timeValid;
    lastL1_[0] = lastStatus_[0] = 0;
    freeCanvas();
  }
  char b[40];

  if (full || strcmp(d.status ? d.status : "", lastStatus_)) {
    cache(lastStatus_, d.status, sizeof lastStatus_);
    snprintf(b, sizeof b, "Wi-Fi: %s", lastStatus_);
    centered(b, 4, 1, C_DIM, true);
  }
  if (full || d.timeValid != lastValid_ || d.minute != lastMin_) {
    if (d.timeValid) snprintf(b, sizeof b, "%02u:%02u", d.hour, d.minute); else strcpy(b, "--:--");
    centered(b, 24, 4, C_FG, false);            // 5 chars x 24 px = 120 px
  }
  if (full || d.timeValid != lastValid_ || d.second != lastSec_) {
    if (d.timeValid) snprintf(b, sizeof b, "%02u", d.second); else strcpy(b, "  ");
    centered(b, 62, 2, C_DIM, false);
  }
  lastValid_ = d.timeValid; lastMin_ = d.minute; lastSec_ = d.second;

  if (full || strcmp(d.line1 ? d.line1 : "", lastL1_)) {
    cache(lastL1_, d.line1, sizeof lastL1_);
    centered(lastL1_, 88, 1, C_FG, true);       // up to 21 chars
  }
  if (full || d.compLeft != lastLeft_) {        // compartment dots: filled = still has a dose
    lastLeft_ = d.compLeft;
    tft.fillRect(0, 98, SW, 30, C_BG);
    int n = d.compTotal, gap = 18, x0 = (SW - (n - 1) * gap) / 2;
    for (int i = 0; i < n; i++) {
      if (i < d.compLeft) tft.fillCircle(x0 + i * gap, 106, 5, C_ACC);
      else                tft.drawCircle(x0 + i * gap, 106, 5, C_DIM);
    }
    snprintf(b, sizeof b, "Doses left: %u", d.compLeft);
    centered(b, 119, 1, C_DIM, false);
  }
}

// ================= SETUP: how to join the Wi-Fi setup hotspot =================
static void drawSetup(const DisplayInfo& d) {
  bool full = (shown_ != (int8_t)Screen::SETUP) || strcmp(d.line1 ? d.line1 : "", lastL1_) || strcmp(d.line2 ? d.line2 : "", lastL2_);
  if (!full) return;
  shown_ = (int8_t)Screen::SETUP;
  cache(lastL1_, d.line1, sizeof lastL1_); cache(lastL2_, d.line2, sizeof lastL2_);
  freeCanvas();
  tft.fillScreen(C_BG);
  centered("WI-FI SETUP", 5, 1, C_ACC, false);
  tft.drawFastHLine(20, 16, 88, C_ACC);
  centered("1. Join this Wi-Fi:", 26, 1, C_DIM, false);
  centered(lastL1_, 38, 1, C_FG, false);
  centered("Password:", 58, 1, C_DIM, false);
  centered(lastL2_, 70, 1, C_FG, false);
  centered("2. Open this page:", 90, 1, C_DIM, false);
  centered("192.168.4.1", 102, 1, C_FG, false);
}

// ================= MEDICINE: glowing pill, orbiting sparks, countdown ring =================
// Colour follows urgency: cyan (plenty of time) -> amber (< 1/3 left) -> red (< 10% left).
static void urgency(float frac, float& r, float& g, float& b) {
  if (frac < 0 || frac > 0.33f) { r = 0;   g = 190; b = 255; }
  else if (frac > 0.10f)        { r = 255; g = 170; b = 0;   }
  else                          { r = 255; g = 60;  b = 40;  }
}

static void renderMedicine(GFXcanvas16& c, uint32_t t, float ackFrac, int ackSecs) {
  const int cx = CW / 2, cy = CW / 2;
  float R, G, B;
  urgency(ackFrac, R, G, B);
  float pulse = 0.85f + 0.15f * sinf(t / 300.0f);
  c.fillScreen(C_BG);

  // countdown ring: dim track + bright arc that shrinks clockwise from 12 o'clock
  for (int r = 40; r <= 42; r++) c.drawCircle(cx, cy, r, rgb(22, 32, 42));
  float frac = ackFrac < 0 ? 1.0f : clamp01(ackFrac);
  int segs = (int)(frac * 120.0f + 0.5f);
  uint16_t arcCol = rgbf(R * pulse, G * pulse, B * pulse);
  for (int i = 0; i < segs; i++) {
    for (int k = 0; k < 2; k++) {                                   // two lines per 3 degrees = no gaps
      float a = -1.5707963f + i * TAU / 120.0f + k * (TAU / 240.0f);
      int x0, y0, x1, y1;
      polar(cx, cy, 37, a, x0, y0); polar(cx, cy, 42, a, x1, y1);
      c.drawLine(x0, y0, x1, y1, arcCol);
    }
  }
  if (ackFrac >= 0 && segs > 0 && segs < 120) {                     // bright head on the arc
    int x, y; polar(cx, cy, 39, -1.5707963f + segs * TAU / 120.0f, x, y);
    c.fillCircle(x, y, 2, C_FG);
  }

  // soft glow behind the pill
  for (int r = 26; r >= 10; r -= 3) {
    float f = (26 - r) / 16.0f;
    c.fillCircle(cx, cy, r, rgbf(R * f * 0.40f * pulse, G * f * 0.40f * pulse, B * f * 0.40f * pulse));
  }

  // 3 ripples
  for (int i = 0; i < 3; i++) {
    float ph = fmodf(t / 2000.0f + i / 3.0f, 1.0f);
    int r = 16 + (int)(ph * 18);
    float a = (1.0f - ph) * 0.8f;
    c.drawCircle(cx, cy, r, rgbf(R * a, G * a, B * a));
  }

  // twinkling sparkles
  for (int i = 0; i < 6; i++) {
    int x, y; polar(cx, cy, 26 + (i % 2) * 4, i * TAU / 6 + 0.5f, x, y);
    float b = sinf(t / 420.0f + i * 1.9f);
    if (b > 0) {
      uint16_t col = rgbf(255 * b, 255 * b, 255 * b);
      c.drawFastHLine(x - 1, y, 3, col);
      c.drawFastVLine(x, y - 1, 3, col);
    }
  }

  // 8 orbiting sparks with fading tails
  for (int i = 0; i < 8; i++) {
    for (int j = 0; j < 4; j++) {
      float br = 1.0f - j / 4.0f;
      int x, y; polar(cx, cy, 34, t * 0.0012f + i * TAU / 8 - j * 0.12f, x, y);
      c.fillCircle(x, y, j == 0 ? 2 : 1, rgbf((R * 0.5f + 120) * br, (G * 0.5f + 120) * br, (B * 0.5f + 120) * br));
    }
  }

  // spinning, breathing capsule: outline pass, colour pass, shading pass, seam
  float ang = t * 0.0018f;
  float sc = 1.0f + 0.07f * sinf(t / 260.0f);
  float half = 10.0f * sc;
  int rad = (int)(5.5f * sc + 0.5f);
  float dx = cosf(ang), dy = sinf(ang);
  const int N = 8;
  for (int s = 0; s <= N; s++) {
    float k = half * s / N;
    c.fillCircle(cx + (int)(dx * k), cy + (int)(dy * k), rad + 1, rgb(15, 18, 28));
    c.fillCircle(cx - (int)(dx * k), cy - (int)(dy * k), rad + 1, rgb(15, 18, 28));
  }
  for (int s = 0; s <= N; s++) {
    float k = half * s / N;
    c.fillCircle(cx + (int)(dx * k), cy + (int)(dy * k), rad, C_RED);
    c.fillCircle(cx - (int)(dx * k), cy - (int)(dy * k), rad, C_PILL);
  }
  for (int s = 0; s <= N; s += 2) {
    float k = half * s / N;
    c.fillCircle(cx + (int)(dx * k) - 1, cy + (int)(dy * k) - 2, 2, rgb(255, 150, 140));   // light from top-left on the red half
    c.fillCircle(cx - (int)(dx * k) + 2, cy - (int)(dy * k) + 2, 2, rgb(205, 210, 222));   // shade on the white half
  }
  c.drawLine(cx - (int)(dy * rad), cy + (int)(dx * rad), cx + (int)(dy * rad), cy - (int)(dx * rad), rgb(40, 45, 60));   // seam

  // time left in the acknowledge window
  if (ackSecs >= 0) {
    char b[10];
    snprintf(b, sizeof b, "%d:%02d", ackSecs / 60, ackSecs % 60);
    int w = strlen(b) * 6;
    c.fillRoundRect(cx - w / 2 - 3, cy + 19, w + 6, 11, 3, rgb(6, 10, 16));
    c.setTextWrap(false);
    c.setTextSize(1);
    c.setTextColor(rgbf(R, G, B));
    c.setCursor(cx - w / 2, cy + 21);
    c.print(b);
  }
}

static void drawMedicine(const DisplayInfo& d) {
  bool entering = (shown_ != (int8_t)Screen::MEDICINE);
  bool full = entering || strcmp(d.line1 ? d.line1 : "", lastL1_);
  if (full) {
    if (entering) {
      shown_ = (int8_t)Screen::MEDICINE; enterMs_ = millis();
      tft.fillScreen(C_BG);
      if (!canvas) canvas = new GFXcanvas16(CW, CW);               // may fail if RAM is short -> static text only
    }
    cache(lastL1_, d.line1, sizeof lastL1_);
    centered(lastL1_, 2, 2, C_ACC, true);                           // up to 10 chars
    centered("TAKE YOUR MEDICINE", 20, 1, C_FG, false);
    centered("press button", 120, 1, C_DIM, false);
  }
  uint32_t now = millis();
  if (canvas && canvas->getBuffer() && now - lastFrame_ >= 40) {   // ~25 fps
    lastFrame_ = now;
    renderMedicine(*canvas, now - enterMs_, d.ackFrac, d.ackSecs);
    tft.drawRGBBitmap(CX0, CY0, canvas->getBuffer(), CW, CW);      // one push, no flicker
  }
}

// ================= TAKEN / MISSED: result animations =================
static void stampLine(GFXcanvas16& c, float x0, float y0, float x1, float y1, float frac, int rad, uint16_t col) {
  const int n = 10;
  int m = (int)(clamp01(frac) * n + 0.5f);
  for (int i = 0; i <= m; i++) {
    float u = (float)i / n;
    c.fillCircle((int)(x0 + (x1 - x0) * u), (int)(y0 + (y1 - y0) * u), rad, col);
  }
}

static void renderResult(GFXcanvas16& c, uint32_t t, bool ok) {
  const int cx = CW / 2, cy = CW / 2;
  float R = ok ? 40 : 255, G = ok ? 220 : 60, B = ok ? 120 : 50;
  c.fillScreen(C_BG);

  for (int i = 0; i < 3; i++) {                                     // shock rings
    float q = clamp01((t - i * 200.0f) / 900.0f);
    if (q <= 0 || q >= 1) continue;
    int r = 14 + (int)(q * 28);
    uint16_t col = rgbf(R * (1 - q), G * (1 - q), B * (1 - q));
    c.drawCircle(cx, cy, r, col);
    c.drawCircle(cx, cy, r - 1, col);
  }

  int rd = (int)(20 * clamp01(t / 350.0f));                         // disc pops in
  if (rd > 0) {
    c.fillCircle(cx, cy, rd, rgbf(R * 0.18f, G * 0.18f, B * 0.18f));
    c.drawCircle(cx, cy, rd, rgbf(R, G, B));
    c.drawCircle(cx, cy, rd - 1, rgbf(R, G, B));
  }

  float s = clamp01((t - 250) / 500.0f);                            // symbol draws itself
  if (ok) {                                                         // check mark: A -> B -> C
    stampLine(c, cx - 8, cy + 1, cx - 2, cy + 7, s / 0.32f, 2, C_FG);
    if (s > 0.32f) stampLine(c, cx - 2, cy + 7, cx + 9, cy - 6, (s - 0.32f) / 0.68f, 2, C_FG);
  } else {                                                          // cross
    stampLine(c, cx - 7, cy - 7, cx + 7, cy + 7, s / 0.5f, 2, C_FG);
    if (s > 0.5f) stampLine(c, cx + 7, cy - 7, cx - 7, cy + 7, (s - 0.5f) / 0.5f, 2, C_FG);
  }

  if (ok) {                                                         // confetti burst
    float q = clamp01((t - 250) / 1300.0f);
    if (q > 0 && q < 1) {
      for (int i = 0; i < 12; i++) {
        int x, y; polar(cx, cy, 15 + q * 26, i * TAU / 12 + 0.2f, x, y);
        float f = 1.0f - q;
        uint16_t col = (i % 3 == 0) ? rgbf(255 * f, 255 * f, 255 * f) : (i % 3 == 1) ? rgbf(R * f, G * f, B * f) : rgbf(255 * f, 190 * f, 0);
        c.fillCircle(x, y, 1, col);
      }
    }
  }
}

static void drawResult(const DisplayInfo& d, bool ok) {
  Screen me = ok ? Screen::TAKEN : Screen::MISSED;
  if (shown_ != (int8_t)me) {
    shown_ = (int8_t)me; enterMs_ = millis();
    tft.fillScreen(C_BG);
    if (!canvas) canvas = new GFXcanvas16(CW, CW);
    cache(lastL1_, d.line1, sizeof lastL1_);
    centered(ok ? "TAKEN" : "MISSED", 2, 2, ok ? rgb(40, 220, 120) : rgb(255, 60, 50), false);
    centered(lastL1_, 20, 1, C_FG, false);
    centered(ok ? "Good job!" : "Family notified", 120, 1, C_DIM, false);
  }
  uint32_t now = millis();
  if (canvas && canvas->getBuffer() && now - lastFrame_ >= 40) {
    lastFrame_ = now;
    renderResult(*canvas, now - enterMs_, ok);
    tft.drawRGBBitmap(CX0, CY0, canvas->getBuffer(), CW, CW);
  }
}

// ================= SPLASH: arc reactor power-up with "MEDIS" in the core =================
static void quadFill(GFXcanvas16& c, int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3, uint16_t col) {
  c.fillTriangle(x0, y0, x1, y1, x2, y2, col);
  c.fillTriangle(x0, y0, x2, y2, x3, y3, col);
}

// t = ms since the splash started. Power-up: outer ring -> coil segments light up -> core glows -> "MEDIS" appears.
static void renderReactor(GFXcanvas16& c, uint32_t t) {
  const int cx = SPL / 2, cy = SPL / 2;
  float pulse  = 0.82f + 0.18f * sinf(t / 240.0f);
  float fOuter = clamp01(t / 400.0f);
  float segP   = clamp01((t - 300) / 1500.0f);
  float coreP  = clamp01((t - 1500) / 900.0f);
  float textP  = clamp01((t - 2200) / 800.0f);
  c.fillScreen(C_BG);

  // outer steel ring
  uint16_t steel = rgbf(80 * fOuter, 105 * fOuter, 120 * fOuter);
  for (int r = 57; r <= 59; r++) c.drawCircle(cx, cy, r, steel);

  // 10 coil segments, slowly rotating, lighting up one after another
  const int N = 10;
  float rot = t * 0.00035f;
  for (int i = 0; i < N; i++) {
    float a0 = rot + i * (TAU / N), a1 = a0 + 0.42f;
    int x0 = cx + (int)(cosf(a0) * 44), y0 = cy + (int)(sinf(a0) * 44);
    int x1 = cx + (int)(cosf(a1) * 44), y1 = cy + (int)(sinf(a1) * 44);
    int x2 = cx + (int)(cosf(a1) * 54), y2 = cy + (int)(sinf(a1) * 54);
    int x3 = cx + (int)(cosf(a0) * 54), y3 = cy + (int)(sinf(a0) * 54);
    float b = clamp01(segP * N - i);
    if (b > 0) b *= pulse;
    uint16_t fill = (b > 0) ? rgbf(25 * b, 205 * b, 255 * b) : rgb(8, 22, 32);
    quadFill(c, x0, y0, x1, y1, x2, y2, x3, y3, fill);
    if (b > 0.4f) c.drawLine(x2, y2, x3, y3, rgbf(150 * b, 235 * b, 255 * b));   // bright outer edge
  }

  // inner ring + rotating scanner tail
  uint16_t ring = rgbf(0, 150 * coreP, 200 * coreP);
  c.drawCircle(cx, cy, 41, ring);
  c.drawCircle(cx, cy, 40, ring);
  float sa = t / 500.0f;
  for (int k = 0; k < 12; k++) {
    float a = sa - k * 0.07f, f = coreP * (1.0f - k / 12.0f);
    c.drawLine(cx + (int)(cosf(a) * 35), cy + (int)(sinf(a) * 35), cx + (int)(cosf(a) * 39), cy + (int)(sinf(a) * 39),
               rgbf(120 * f, 235 * f, 255 * f));
  }

  // glowing core: radial gradient, dark centre disc, bright rim
  float g = coreP * pulse;
  for (int r = 37; r >= 32; r--) {
    float f = (37 - r) / 5.0f;
    c.fillCircle(cx, cy, r, rgbf(60 * f * g, 230 * f * g, 255 * f * g));
  }
  c.fillCircle(cx, cy, 31, rgb(2, 14, 24));
  c.drawCircle(cx, cy, 32, rgbf(190 * coreP, 245 * coreP, 255 * coreP));

  // "MEDIS" centred in the core (bold 9 pt font, ~55 px wide)
  if (textP > 0.02f) {                 // draw nothing before it fades in (black text would show on the dark disc)
    float v = textP * (0.85f + 0.15f * sinf(t / 200.0f));
    int16_t x1, y1; uint16_t w, h;
    c.setFont(&FreeSansBold9pt7b);
    c.setTextWrap(false);
    c.setTextSize(1);
    c.getTextBounds("MEDIS", 0, 0, &x1, &y1, &w, &h);
    c.setTextColor(rgbf(170 * v, 240 * v, 255 * v));
    c.setCursor(cx - (int)w / 2 - x1, cy - (int)h / 2 - y1);
    c.print("MEDIS");
    c.setFont();
  }
}

void displaySplash(uint32_t ms) {       // blocking: call once at boot, before Wi-Fi starts
  tft.fillScreen(C_BG);
  GFXcanvas16* sc = new GFXcanvas16(SPL, SPL);                      // 29 KB, freed right after
  if (!sc || !sc->getBuffer()) {                                    // out of RAM: static fallback
    centered("MEDIS", 56, 2, C_ACC, false);
    delay(ms);
    delete sc; shown_ = -1;
    return;
  }
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    renderReactor(*sc, millis() - t0);
    tft.drawRGBBitmap((SW - SPL) / 2, (SW - SPL) / 2, sc->getBuffer(), SPL, SPL);
    yield();
  }
  delete sc;
  shown_ = -1;                                                      // next displayUpdate() redraws fully
}

void displayUpdate(const DisplayInfo& d) {
  switch (d.screen) {
    case Screen::IDLE:     drawIdle(d);          break;
    case Screen::SETUP:    drawSetup(d);         break;
    case Screen::MEDICINE: drawMedicine(d);      break;
    case Screen::TAKEN:    drawResult(d, true);  break;
    case Screen::MISSED:   drawResult(d, false); break;
  }
}
