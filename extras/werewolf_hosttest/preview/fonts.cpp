// glyph rendering using LovyanGFX's real font tables (fetched by build_preview.sh)
#include "LovyanGFX.hpp"
#define PROGMEM
namespace glcd { 
#include "glcdfont.h"
}
#include "Font16.h"
#include "Font32rle.h"
namespace lgfx { inline namespace v1 { namespace fonts {
  const GLCDfont Font0 = {{0}}; const BMPfont Font2 = {{2}}; const RLEfont Font4 = {{4}};
}
int fontH(int k) { return k == 0 ? 8 : k == 2 ? chr_hgt_f16 : chr_hgt_f32; }
int glyphW(int k, uint8_t c) {
  if (k == 0) return 6;
  if (c < 32 || c > 127) c = 32;
  return k == 2 ? widtbl_f16[c - 32] : widtbl_f32[c - 32];
}
void drawGlyph(LGFXBase* g, int k, int x, int y, uint8_t c, uint32_t col) {
  if (k == 0) {
    if (c >= 176) c++;
    const unsigned char* d = glcd::font + c * 5;
    for (int i = 0; i < 5; i++) for (int b = 0; b < 8; b++) if (d[i] & (1 << b)) g->pset(x + i, y + b, col);
    return;
  }
  if (c < 32 || c > 127) return;
  int w = glyphW(k, c);
  if (k == 2) {
    const unsigned char* d = chrtbl_f16[c - 32]; int bw = (w + 6) >> 3;
    for (int r = 0; r < chr_hgt_f16; r++) for (int i = 0; i < w; i++) if (d[r * bw + (i >> 3)] & (0x80 >> (i & 7))) g->pset(x + i, y + r, col);
    return;
  }
  const unsigned char* d = chrtbl_f32[c - 32];
  int total = w * chr_hgt_f32, pos = 0;
  while (pos < total) { uint8_t run = *d++; int len = (run & 0x7F) + 1; bool on = run & 0x80;
    for (int i = 0; i < len && pos < total; i++, pos++) if (on) g->pset(x + pos % w, y + pos / w, col); }
}
}}
