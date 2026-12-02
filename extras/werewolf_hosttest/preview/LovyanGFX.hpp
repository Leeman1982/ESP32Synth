// THE WEREWOLF - host preview rasterizer: implements the subset of the LovyanGFX v1 API that ww_ui.cpp
// uses, drawing into RGB888 framebuffers, with LovyanGFX's real Font0/Font2/Font4 glyph data.
// Colour typing follows LovyanGFX: 1-byte RGB332, 2-byte RGB565, 4-byte unsigned RGB888, 4-byte signed RGB565.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <type_traits>
#include <algorithm>
#define SPI2_HOST 1
#define SPI_DMA_CH_AUTO 3
extern uint32_t* g_previewFB;
namespace lgfx { inline namespace v1 {
  namespace textdatum { enum textdatum_t : uint8_t { top_left = 0, top_center = 1, top_right = 2, middle_left = 4, middle_center = 5, middle_right = 6 }; }
  using namespace textdatum;
  struct IFont { int kind; };
  struct GLCDfont : IFont {}; struct BMPfont : IFont {}; struct RLEfont : IFont {};
  namespace fonts { extern const GLCDfont Font0; extern const BMPfont Font2; extern const RLEfont Font4; }
  int  glyphW(int kind, uint8_t c);
  int  fontH(int kind);
  void drawGlyph(class LGFXBase* g, int kind, int x, int y, uint8_t c, uint32_t col);
  template <typename T> inline uint32_t toRGB(const T& c) {
    if (sizeof(T) == 1) { uint32_t v = (uint8_t)c; return ((v >> 5) * 255 / 7) << 16 | (((v >> 2) & 7) * 255 / 7) << 8 | ((v & 3) * 255 / 3); }
    if (sizeof(T) == 2 || std::is_signed<T>::value) { uint32_t v = (uint16_t)c; return ((v >> 11) * 255 / 31) << 16 | (((v >> 5) & 63) * 255 / 63) << 8 | ((v & 31) * 255 / 31); }
    return (uint32_t)c & 0xFFFFFF;
  }
  class LGFXBase { public:
    uint32_t* fb = nullptr; int W = 0, H = 0; int cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0;
    const IFont* font = nullptr; uint8_t datum = 0; uint32_t tcol = 0xFFFFFF;
    void pset(int x, int y, uint32_t c) { if (fb && x >= cx0 && x < cx1 && y >= cy0 && y < cy1) fb[y * W + x] = c; }
    void rect(int x, int y, int w, int h, uint32_t c) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) pset(i, j, c); }
    void line(int x0, int y0, int x1, int y1, uint32_t c) { int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
      for (;;) { pset(x0, y0, c); if (x0 == x1 && y0 == y1) break; int e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; } } }
    template<typename T> void fillScreen(const T& c) { rect(0, 0, W, H, toRGB(c)); }
    template<typename T> void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, const T& c) { rect(x, y, w, h, toRGB(c)); }
    template<typename T> void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, const T& c) { uint32_t k = toRGB(c); rect(x, y, w, 1, k); rect(x, y + h - 1, w, 1, k); rect(x, y, 1, h, k); rect(x + w - 1, y, 1, h, k); }
    template<typename T> void drawFastHLine(int32_t x, int32_t y, int32_t w, const T& c) { rect(x, y, w, 1, toRGB(c)); }
    template<typename T> void drawFastVLine(int32_t x, int32_t y, int32_t h, const T& c) { rect(x, y, 1, h, toRGB(c)); }
    template<typename T> void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, const T& c) { line(x0, y0, x1, y1, toRGB(c)); }
    template<typename T> void drawPixel(int32_t x, int32_t y, const T& c) { pset(x, y, toRGB(c)); }
    template<typename T> void drawCircle(int32_t xc, int32_t yc, int32_t r, const T& c) { uint32_t k = toRGB(c); int x = r, y = 0, e = 1 - r;
      while (x >= y) { pset(xc+x,yc+y,k); pset(xc+y,yc+x,k); pset(xc-y,yc+x,k); pset(xc-x,yc+y,k); pset(xc-x,yc-y,k); pset(xc-y,yc-x,k); pset(xc+y,yc-x,k); pset(xc+x,yc-y,k);
        y++; if (e < 0) e += 2 * y + 1; else { x--; e += 2 * (y - x) + 1; } } }
    template<typename T> void fillCircle(int32_t xc, int32_t yc, int32_t r, const T& c) { uint32_t k = toRGB(c); for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) if (x*x + y*y <= r*r) pset(xc + x, yc + y, k); }
    template<typename T> void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, const T& c) { uint32_t k = toRGB(c);
      int minx = std::min({x0,x1,x2}), maxx = std::max({x0,x1,x2}), miny = std::min({y0,y1,y2}), maxy = std::max({y0,y1,y2});
      for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++) { long a = (long)(x1-x0)*(y-y0)-(long)(y1-y0)*(x-x0), b = (long)(x2-x1)*(y-y1)-(long)(y2-y1)*(x-x1), d = (long)(x0-x2)*(y-y2)-(long)(y0-y2)*(x-x2);
        if ((a >= 0 && b >= 0 && d >= 0) || (a <= 0 && b <= 0 && d <= 0)) pset(x, y, k); } }
    template<typename T> void drawBitmap(int32_t x, int32_t y, const uint8_t* bm, int32_t w, int32_t h, const T& c) { uint32_t k = toRGB(c); int bw = (w + 7) / 8;
      for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (bm[j * bw + i / 8] & (0x80 >> (i & 7))) pset(x + i, y + j, k); }
    template<typename T> void setTextColor(T c) { tcol = toRGB(c); }
    void setClipRect(int32_t x, int32_t y, int32_t w, int32_t h) { cx0 = std::max(0, x); cy0 = std::max(0, y); cx1 = std::min(W, x + w); cy1 = std::min(H, y + h); }
    void clearClipRect() { cx0 = cy0 = 0; cx1 = W; cy1 = H; }
    void setFont(const IFont* f) { font = f; } void setTextDatum(uint8_t d) { datum = d; } void setTextDatum(textdatum_t d) { datum = (uint8_t)d; }
    int32_t textWidth(const char* s) { int k = font ? font->kind : 0, w = 0; for (; *s; s++) w += glyphW(k, (uint8_t)*s); return w; }
    int32_t fontHeight() const { return fontH(font ? font->kind : 0); }
    size_t drawString(const char* s, int32_t x, int32_t y) { int k = font ? font->kind : 0; int w = textWidth(s), h = fontH(k);
      if ((datum & 3) == 1) x -= w / 2; else if ((datum & 3) == 2) x -= w;
      if ((datum & 12) == 4) y -= h / 2; else if ((datum & 12) == 8) y -= h;
      for (; *s; s++) { drawGlyph(this, k, x, y, (uint8_t)*s, tcol); x += glyphW(k, (uint8_t)*s); } return w; }
    int32_t width() const { return W; }
  };
  class LovyanGFX : public LGFXBase {};
  struct IBus {}; struct ILight {}; struct ITouch {};
  class Bus_SPI : public IBus { public: struct config_t { uint32_t freq_write, freq_read; int16_t pin_sclk, pin_miso, pin_mosi, pin_dc; uint8_t spi_mode; bool spi_3wire, use_lock; uint8_t dma_channel; int spi_host; };
    config_t config() const { return config_t(); } void config(const config_t&) {} };
  class Light_PWM : public ILight { public: struct config_t { uint32_t freq; int16_t pin_bl; uint8_t pwm_channel; bool invert; }; config_t config() const { return config_t(); } void config(const config_t&) {} };
  class Touch_XPT2046 : public ITouch { public: struct config_t { uint32_t freq; uint16_t x_min, x_max, y_min, y_max; bool bus_shared; int16_t pin_int; uint8_t offset_rotation;
      union { struct { int8_t spi_host; int16_t pin_sclk; int16_t pin_mosi; int16_t pin_miso; }; }; int16_t pin_cs; };
    config_t config() const { return config_t(); } void config(const config_t&) {} };
  class Panel_Device { public: struct config_t { int16_t pin_cs, pin_rst, pin_busy; uint16_t panel_width, panel_height, offset_x, offset_y; uint8_t offset_rotation, dummy_read_pixel, dummy_read_bits;
      bool readable, invert, rgb_order, dlen_16bit, bus_shared; };
    config_t config() const { return config_t(); } void config(const config_t&) {} void setBus(IBus*) {} void setLight(ILight*) {} void setTouch(ITouch*) {} };
  struct Panel_ILI9341 : public Panel_Device {};
  class LGFX_Device : public LovyanGFX { public:
    LGFX_Device() { W = 320; H = 240; fb = (uint32_t*)calloc(W * H, 4); g_previewFB = fb; clearClipRect(); }
    bool init() { return true; } void setRotation(uint8_t) {} void setBrightness(uint8_t) {} void setPanel(Panel_Device*) {}
    template<typename T> uint_fast8_t getTouch(T*, T*, uint_fast8_t = 0) { return 0; }
    template<typename T> void calibrateTouch(uint16_t*, const T&, const T&, uint8_t = 10) {}
    void setTouchCalibrate(uint16_t*) {} };
  class LGFX_Sprite : public LovyanGFX { public: LovyanGFX* parent; LGFX_Sprite(LovyanGFX* p) : parent(p) {}
    void setColorDepth(int) {} void setPsram(bool) {}
    void* createSprite(int32_t w, int32_t h) { free(fb); W = w; H = h; fb = (uint32_t*)calloc(w * h, 4); clearClipRect(); return fb; }
    void deleteSprite() { free(fb); fb = nullptr; W = H = 0; }
    template<typename T> void fillSprite(const T& c) { rect(0, 0, W, H, toRGB(c)); }
    void pushSprite(int32_t x, int32_t y) { for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) parent->pset(x + i, y + j, fb[j * W + i]); }
  };
}}
namespace fonts { using namespace lgfx::v1::fonts; }
using namespace lgfx::textdatum;
using LovyanGFX = lgfx::LovyanGFX;
using LGFX_Device = lgfx::LGFX_Device;
using LGFX_Sprite = lgfx::LGFX_Sprite;
