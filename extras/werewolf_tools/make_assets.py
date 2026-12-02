#!/usr/bin/env python3
"""
THE WEREWOLF - asset generator (Zombi SS)
Builds ww_assets.h for the firmware:
  * 320x240 4-bit indexed splash (skull) + RGB565 palette
  * striped 84-style "WEREWOLF" wordmark (4-bit indexed, index 0 = transparent)
  * katakana strings as 1-bit bitmaps
Usage:  python3 make_assets.py  (run from this folder; needs Pillow + numpy)
"""
import numpy as np
from PIL import Image, ImageDraw, ImageFont
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT  = os.path.join(HERE, "..", "..", "examples", "TheWerewolf", "ww_assets.h")
SRC  = os.path.join(HERE, "splash_skull_src.png")
FONT_WORD = "/usr/share/fonts/opentype/inter/Inter-Black.otf"
FONT_JP   = "/usr/share/fonts/truetype/ipafont-gothic/ipag.ttf"

def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)

def kmeans(px, k, iters=25, seed=1):
    rng = np.random.default_rng(seed)
    # k-means++ init
    c = [px[rng.integers(len(px))]]
    for _ in range(1, k):
        d = np.min(((px[:, None, :] - np.array(c)[None]) ** 2).sum(-1), axis=1)
        c.append(px[rng.choice(len(px), p=d / d.sum())])
    c = np.array(c, dtype=np.float64)
    for _ in range(iters):
        lab = np.argmin(((px[:, None, :] - c[None]) ** 2).sum(-1), axis=1)
        for j in range(k):
            m = px[lab == j]
            if len(m): c[j] = m.mean(0)
    return c

def splash():
    im = Image.open(SRC).convert("RGB")
    W, H = 320, 240
    # fill width, crop height (keeps the full skull, trims sky/floor)
    sw = W
    sh = round(im.height * W / im.width)
    a = np.asarray(im).astype(np.float64)
    flat = a.reshape(-1, 3)
    samp = flat[np.random.default_rng(3).choice(len(flat), 40000, replace=False)]
    pal = kmeans(samp, 15)
    pal = np.vstack([[0, 0, 0], pal])          # index 0 forced pure black
    pal = pal[np.argsort(pal.sum(1))]           # dark -> bright
    lab = np.argmin(((flat[:, None, :] - pal[None]) ** 2).sum(-1), axis=1).reshape(im.height, im.width)
    # majority-vote downscale keeps pixel-art edges crisp
    out = np.zeros((sh, sw), dtype=np.uint8)
    ys = np.linspace(0, im.height, sh + 1).astype(int)
    xs = np.linspace(0, im.width, sw + 1).astype(int)
    for y in range(sh):
        blk_rows = lab[ys[y]:ys[y + 1]]
        for x in range(sw):
            blk = blk_rows[:, xs[x]:xs[x + 1]].ravel()
            out[y, x] = np.bincount(blk, minlength=16).argmax()
    top = (sh - H) // 2
    out = out[top:top + H]
    pal = np.clip(pal.round(), 0, 255).astype(int)
    prev = Image.fromarray(pal[out].astype(np.uint8))
    prev.save(os.path.join(HERE, "preview_splash.png"))
    packed = (out[:, 0::2] << 4) | out[:, 1::2]
    return pal, packed.astype(np.uint8)

def wordmark(text="WEREWOLF", h=46, maxw=300):
    f = ImageFont.truetype(FONT_WORD, 120)
    bbox = f.getbbox(text)
    img = Image.new("L", (bbox[2] - bbox[0] + 20, bbox[3] - bbox[1] + 20), 0)
    ImageDraw.Draw(img).text((10 - bbox[0], 10 - bbox[1]), text, font=f, fill=255)
    img = img.crop(img.getbbox())
    # 84-style "extended" letterforms: stretch wide, then fit
    w = int(img.width * h / img.height * 1.35)
    if w > maxw: w = maxw
    img = img.resize((w, h), Image.LANCZOS)
    m = (np.asarray(img) > 110)
    # palette: 0 transparent, 1..13 gradient (white-pink top -> magenta -> deep purple)
    stops = [(255, 236, 248), (255, 120, 190), (255, 46, 136), (196, 24, 160), (110, 20, 150)]
    n = 13
    grad = []
    for i in range(n):
        t = i / (n - 1) * (len(stops) - 1)
        a, b = int(t), min(int(t) + 1, len(stops) - 1)
        fr = t - a
        grad.append(tuple(int(stops[a][c] * (1 - fr) + stops[b][c] * fr) for c in range(3)))
    idx = np.zeros(m.shape, dtype=np.uint8)
    for y in range(h):
        t = y / (h - 1)
        # stripes: none in the top 40 %, then gaps that widen toward the bottom
        if t > 0.40:
            period = 6 if t < 0.65 else 5 if t < 0.82 else 4
            gap = 1 if t < 0.65 else 2
            if (y % period) < gap:
                continue
        gi = 1 + min(n - 1, int(t * n))
        idx[y][m[y]] = gi
    pal = [(0, 0, 0)] + grad + [(0, 0, 0)] * (15 - n)
    prev = Image.fromarray(np.array(pal, dtype=np.uint8)[idx])
    prev.save(os.path.join(HERE, "preview_wordmark.png"))
    if w % 2: idx = np.hstack([idx, np.zeros((h, 1), np.uint8)]); w += 1
    packed = (idx[:, 0::2] << 4) | idx[:, 1::2]
    return w, h, pal, packed.astype(np.uint8)

def jp(text, size):
    f = ImageFont.truetype(FONT_JP, size)
    bbox = f.getbbox(text)
    img = Image.new("L", (bbox[2] - bbox[0] + 4, size + 4), 0)
    ImageDraw.Draw(img).text((2 - bbox[0], 2), text, font=f, fill=255)
    img = img.crop(img.getbbox())
    a = (np.asarray(img) > 100)
    h, w = a.shape
    wb = (w + 7) // 8
    out = np.zeros((h, wb), dtype=np.uint8)
    for y in range(h):
        for x in range(w):
            if a[y, x]: out[y, x // 8] |= 0x80 >> (x % 8)
    return w, h, out

def carr(name, arr, per=24):
    s = f"static const uint8_t {name}[{arr.size}] PROGMEM = {{\n"
    fl = arr.ravel()
    for i in range(0, len(fl), per):
        s += "  " + ",".join(f"0x{v:02X}" for v in fl[i:i + per]) + ",\n"
    return s + "};\n"

def main():
    spal, spix = splash()
    ww, wh, wpal, wpix = wordmark()
    k1 = jp("ウェアウルフ", 15)
    k2 = jp("ゾンビSS製", 12)
    h = ["// AUTO-GENERATED by extras/werewolf_tools/make_assets.py - do not edit by hand",
         "#pragma once", "#include <Arduino.h>", ""]
    h.append("// ---- Splash: 320x240, 4-bit indexed (2 px per byte, high nibble = left) ----")
    h.append("static const uint16_t WW_SPLASH_PAL[16] = {" + ",".join(f"0x{rgb565(*c):04X}" for c in spal) + "};")
    h.append(carr("WW_SPLASH", spix))
    h.append(f"// ---- Wordmark: {ww}x{wh}, 4-bit indexed, index 0 = transparent ----")
    h.append(f"#define WW_WORD_W {ww}\n#define WW_WORD_H {wh}")
    h.append("static const uint16_t WW_WORD_PAL[16] = {" + ",".join(f"0x{rgb565(*c):04X}" for c in wpal) + "};")
    h.append(carr("WW_WORD", wpix))
    for nm, (w, hh, a) in (("WW_KANA_WEREWOLF", k1), ("WW_KANA_ZOMBISS", k2)):
        h.append(f"// 1-bit, MSB first, row stride = (w+7)/8")
        h.append(f"#define {nm}_W {w}\n#define {nm}_H {hh}")
        h.append(carr(nm, a))
    open(OUT, "w").write("\n".join(h))
    print("wrote", OUT, "splash palette:", [tuple(c) for c in spal])

if __name__ == "__main__":
    main()
