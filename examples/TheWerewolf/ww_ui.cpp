// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_ui.cpp
//  "Future retro" 84-style UI: near-black CRT background, neon outlines with a fake glow,
//  striped wordmarks, "> " terminal prompts and loading-bar value meters.
//  Every tab has its own neon colour so you always know where you are on a dark stage.
//
//  Screen (320x240 landscape)
//   y   0..17   header : part tag, patch name, transport / BPM / BT / MIDI / CPU, toasts
//   y  18..213  page   : strip (title + sub-pages) + graph + up to 3 rows x 4 parameter cells
//   y 214..239  tabs   : HOME OSC FILT ENV MOD FX SEQ PLAY
//
//  Hands-on rules
//   * 12 fixed pots always do the same job (cutoff, reso, env, drive, ADSR, LFO, space, volume)
//   * Q1..Q4 pots follow the highlighted cell row on screen (tap a row to move them)
//   * pots use soft takeover: an amber tick shows where the pot is until it "picks up"
// =====================================================================================
#include "ww_ui.h"
#include "ww_gfx.h"
#include "ww_engine.h"
#include "ww_params.h"
#include "ww_storage.h"
#include "ww_io.h"
#include "ww_assets.h"
#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <math.h>

namespace ui {

volatile bool     bleConnected = false;
volatile uint32_t midiActivityMs = 0;

static LGFX        lcd;
static LGFX_Sprite hdr(&lcd);     // 320 x 18
static LGFX_Sprite cel(&lcd);     // 78 x 44 (also buttons)
static LGFX_Sprite gfx(&lcd);     // 318 x 88 graphs / scope / big name
static LGFX_Sprite rowS(&lcd);    // 320 x 1 image rows
static LGFX_Sprite box(&lcd);     // 156 x 42 HOME part boxes
static LGFX_Sprite stp(&lcd);     // 39 x 30 sequencer steps
static LGFX_Sprite xyS(&lcd);     // 222 x 178 XY pad (only with PSRAM)
static bool        xySpr = false;
static QueueHandle_t reqQ = nullptr;

// ------------------------------------------------------------------ palette (RGB888)
static const uint32_t C_BG     = 0x07040C;
static const uint32_t C_PANEL  = 0x0E0919;
static const uint32_t C_GRID   = 0x1E1434;
static const uint32_t C_DIM    = 0x6A5A88;
static const uint32_t C_TXT    = 0xF2EEF8;
static const uint32_t C_PINK   = 0xFF2E88;
static const uint32_t C_CYAN   = 0x22E5DA;
static const uint32_t C_PURPLE = 0xA35BFF;
static const uint32_t C_AMBER  = 0xFFB13B;
static const uint32_t C_GREEN  = 0x3BFF8A;
static const uint32_t C_RED    = 0xFF3B5C;
static const uint32_t C_BLUE   = 0x4D8DFF;
static const uint32_t C_MAGEN  = 0xFF4FD8;

static uint32_t dimc(uint32_t c, int pct) {
    uint32_t r = ((c >> 16) & 255) * pct / 100, g = ((c >> 8) & 255) * pct / 100, b = (c & 255) * pct / 100;
    return (r << 16) | (g << 8) | b;
}
static uint32_t lerpc(uint32_t a, uint32_t b, float t) {
    int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
    int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    uint32_t r = (uint32_t)(ar + (br - ar) * t), g = (uint32_t)(ag + (bg - ag) * t), bl = (uint32_t)(ab + (bb - ab) * t);
    return (r << 16) | (g << 8) | bl;
}
static inline uint32_t partCol(uint8_t p) { return p ? C_CYAN : C_PINK; }

// ------------------------------------------------------------------ text helpers
template <typename G, typename F>
static void txt(G& g, const char* s, int x, int y, uint32_t col, const F* f, uint8_t datum) {
    g.setFont(f);
    g.setTextDatum(datum);
    g.setTextColor(col);
    g.drawString(s, x, y);
}
#define F0 (&fonts::Font0)
#define F2 (&fonts::Font2)
#define F4 (&fonts::Font4)
#define D_TL ((uint8_t)textdatum_t::top_left)
#define D_TC ((uint8_t)textdatum_t::top_center)
#define D_TR ((uint8_t)textdatum_t::top_right)
#define D_ML ((uint8_t)textdatum_t::middle_left)
#define D_MC ((uint8_t)textdatum_t::middle_center)
#define D_MR ((uint8_t)textdatum_t::middle_right)

// neon rectangle: bright line + dim halo outside
template <typename G>
static void neonRect(G& g, int x, int y, int w, int h, uint32_t c, bool glow) {
    if (glow) g.drawRect(x - 1, y - 1, w + 2, h + 2, dimc(c, 30));
    g.drawRect(x, y, w, h, c);
}
// 84-style striped text (scanline cuts in the lower half, vertical colour gradient)
template <typename F>
static void stripedText(LGFX_Sprite& s, const char* str, int x, int y, const F* f, uint32_t top, uint32_t bot) {
    s.setFont(f);
    s.setTextDatum(D_TL);
    int h = s.fontHeight();
    for (int r = 0; r < h; r++) {
        float t = (float)r / (float)(h > 1 ? h - 1 : 1);
        if (t > 0.45f && (r % 4) == 3) continue;
        if (t > 0.75f && (r % 4) == 1) continue;
        s.setClipRect(0, y + r, s.width(), 1);
        s.setTextColor(lerpc(top, bot, t));
        s.drawString(str, x, y);
    }
    s.clearClipRect();
}

// ------------------------------------------------------------------ pages
enum Tab : uint8_t { T_HOME = 0, T_OSC, T_FILT, T_ENV, T_MOD, T_FX, T_SEQ, T_PLAY, T_COUNT };
enum Graph : uint8_t { GR_NONE = 0, GR_WAVE, GR_FILTER, GR_ENV, GR_LFO1, GR_LFO2, GR_FX, GR_VOICES, GR_ARP };
enum Custom : uint8_t { CU_NONE = 0, CU_HOME, CU_SEQ, CU_XY, CU_KEYS };
enum Special : uint8_t { SP_NONE = 0, SP_PATCH, SP_SYS, SP_NAME, SP_PICK };

struct CRef { uint8_t sc, id; };
struct Sub  { const char* name; uint8_t graph, rows, custom; CRef c[3][4]; };
#define PC(i) {SC_CUR, (uint8_t)(i)}
#define PG(i) {SC_GLOBAL, (uint8_t)(i)}
#define PN    {0xFF, 0}

static const Sub SUBS_HOME[] = {{"PERFORM", GR_NONE, 0, CU_HOME, {}}};
static const Sub SUBS_OSC[] = {
    {"OSC", GR_WAVE, 3, CU_NONE, {{PC(P_O1WAVE), PC(P_O1PW), PC(P_O1LVL), PC(P_SUBLVL)},
                                  {PC(P_O2WAVE), PC(P_O2SEMI), PC(P_O2FINE), PC(P_O2LVL)},
                                  {PC(P_NOISE), PC(P_PMSRC), PC(P_PMDST), PC(P_PMAMT)}}},
    {"VOICE", GR_VOICES, 3, CU_NONE, {{PC(P_MODE), PC(P_UNISON), PC(P_UDETUNE), PC(P_USPREAD)},
                                      {PC(P_GLIDE), PC(P_BEND), PC(P_DRIFT), PC(P_OCTAVE)},
                                      {PC(P_LEVEL), PC(P_PAN), PC(P_VELAMP), PC(P_CHORD)}}}};
static const Sub SUBS_FILT[] = {
    {"FILTER", GR_FILTER, 2, CU_NONE, {{PC(P_FTYPE), PC(P_CUTOFF), PC(P_RESO), PC(P_FDRIVE)},
                                       {PC(P_FENV), PC(P_FKEY), PC(P_FVEL), PC(P_PMAMT)}}}};
static const Sub SUBS_ENV[] = {
    {"ENVELOPES", GR_ENV, 2, CU_NONE, {{PC(P_AA), PC(P_AD), PC(P_AS), PC(P_AR)},
                                       {PC(P_FA), PC(P_FD), PC(P_FS), PC(P_FR)}}}};
static const Sub SUBS_MOD[] = {
    {"LFO 1", GR_LFO1, 3, CU_NONE, {{PC(P_L1WAVE), PC(P_L1RATE), PC(P_L1SYNC), PC(P_L1DEPTH)},
                                    {PC(P_L1DEST), PC(P_L1KEY), PC(P_L1DELAY), PN},
                                    {PC(P_MWDEST), PC(P_MWAMT), PC(P_ATDEST), PC(P_ATAMT)}}},
    {"LFO 2", GR_LFO2, 3, CU_NONE, {{PC(P_L2WAVE), PC(P_L2RATE), PC(P_L2SYNC), PC(P_L2DEPTH)},
                                    {PC(P_L2DEST), PN, PN, PN},
                                    {PC(P_BEND), PC(P_GLIDE), PC(P_VELAMP), PC(P_FVEL)}}}};
static const Sub SUBS_FX[] = {
    {"PART FX", GR_FX, 3, CU_NONE, {{PC(P_COLOR), PC(P_COLAMT), PC(P_COLTONE), PC(P_WIDTH)},
                                    {PC(P_MODFX), PC(P_MODRATE), PC(P_MODDEPTH), PC(P_MODMIX)},
                                    {PC(P_EQLOW), PC(P_EQHIGH), PC(P_REVSEND), PC(P_SPACE)}}},
    {"DELAY", GR_FX, 3, CU_NONE, {{PC(P_DLYTIME), PC(P_DLYSYNC), PC(P_DLYFBK), PC(P_DLYMIX)},
                                  {PC(P_DLYPP), PC(P_DLYDAMP), PC(P_REVSEND), PC(P_SPACE)},
                                  {PG(G_BPM), PG(G_SWING), PG(G_STUTDIV), PG(G_VOLUME)}}},
    {"MASTER", GR_FX, 3, CU_NONE, {{PG(G_REVDECAY), PG(G_REVSIZE), PG(G_REVDAMP), PG(G_REVPRE)},
                                   {PG(G_REVWIDTH), PG(G_REVMOD), PG(G_SATMODE), PG(G_SATDRIVE)},
                                   {PG(G_SATMIX), PG(G_COMP), PG(G_CEIL), PG(G_VOLUME)}}}};
static const Sub SUBS_SEQ[] = {
    {"ARP", GR_ARP, 3, CU_NONE, {{PC(P_ARPON), PC(P_ARPMODE), PC(P_ARPDIV), PC(P_ARPOCT)},
                                 {PC(P_ARPGATE), PG(G_SWING), PC(P_CHORD), PG(G_BPM)},
                                 {PG(G_KBMODE), PG(G_SPLIT), PG(G_CLOCK), PG(G_STUTDIV)}}},
    {"STEP SEQ", GR_NONE, 0, CU_SEQ, {}}};
static const Sub SUBS_PLAY[] = {{"XY PAD", GR_NONE, 0, CU_XY, {}}, {"KEYS", GR_NONE, 0, CU_KEYS, {}}};
static const Sub SUB_SYS = {"SYSTEM", GR_NONE, 3, CU_NONE, {{PG(G_KBMODE), PG(G_SPLIT), PG(G_CHA), PG(G_CHB)},
                                                           {PG(G_CLOCK), PG(G_CLKOUT), PG(G_NOTEOUT), PG(G_VELCRV)},
                                                           {PG(G_TAKEOVER), PG(G_BRIGHT), PG(G_SCALE), PG(G_ROOT)}}};

struct TabDef { const char* name; uint32_t col; const Sub* subs; uint8_t n; };
static const TabDef TABS[T_COUNT] = {
    {"HOME", C_PINK,   SUBS_HOME, 1}, {"OSC",  C_CYAN,   SUBS_OSC,  2}, {"FILT", C_MAGEN, SUBS_FILT, 1},
    {"ENV",  C_GREEN,  SUBS_ENV,  1}, {"MOD",  C_AMBER,  SUBS_MOD,  2}, {"FX",   C_BLUE,  SUBS_FX,   3},
    {"SEQ",  C_RED,    SUBS_SEQ,  2}, {"PLAY", C_PURPLE, SUBS_PLAY, 2}};

// ------------------------------------------------------------------ UI state
static uint8_t  curTab = T_HOME, special = SP_NONE;
static uint8_t  curSub[T_COUNT];
static int8_t   focusRow = 0, selCell = -1;
static bool     egFilter = false;                 // ADSR pots -> filter envelope
static bool     needFull = true, graphDirty = true, hdrDirty = true;
static uint16_t cellDirty = 0xFFFF;               // bit per cell (row*4+col)
static char     toastTxt[48];
static uint32_t toastUntil = 0, toastCol = C_TXT;
static int16_t  toastBar = -1;                    // 0..1000 or -1
static int16_t  ghost[4] = {-1, -1, -1, -1};      // pickup marker per Q pot (pos 0..1000)
static uint32_t lastEditMs = 0;
static bool     sessionDirty = false;

// pots: soft takeover
static bool     picked[io::POT_COUNT];
static int16_t  potPrev[io::POT_COUNT];
static int16_t  potWrote[io::POT_COUNT];

// custom-page state
static uint8_t  seqSel = 0;
static uint8_t  patSlot = 0;
static uint8_t  xyX = P_CUTOFF, xyY = P_RESO;
static bool     xySpring = true, xyActive = false;
static int16_t  xyOrigX, xyOrigY, xyTrail[12][2];
static uint8_t  xyTrailN = 0;
static bool     keysHold = false;
static int8_t   keysOct = 0;
static int8_t   keyDown = -1;
static uint32_t keysLatched = 0;
static int16_t  listTop = 0, listCur = 0;         // patch browser / picker
static uint8_t  patchTarget = 0;
static char     nameBuf[13];
static uint8_t  nameLen = 0;
static uint8_t  pickFor = 0;                      // 0..3 macro, 10 = XY X, 11 = XY Y
static uint32_t confirmUntil = 0;
static uint8_t  lastBright = 0;
static uint8_t  lastScale = 255, lastRoot = 255;

static const Sub& subDef() {
    if (special == SP_SYS) return SUB_SYS;
    const TabDef& t = TABS[curTab];
    return t.subs[curSub[curTab] < t.n ? curSub[curTab] : 0];
}
static uint32_t accent() { return special == SP_SYS ? C_GREEN : (special ? C_PINK : TABS[curTab].col); }
static bool cellsPage() { return special == SP_SYS || (special == SP_NONE && subDef().custom == CU_NONE); }
static int  graphH() { return subDef().rows == 3 ? 42 : 88; }
static int  rowsY0() { return special == SP_SYS ? 34 : (subDef().rows == 3 ? 76 : 122); }

// ------------------------------------------------------------------ toast / header
void toast(const char* msg) {
    strncpy(toastTxt, msg, sizeof(toastTxt) - 1);
    toastTxt[sizeof(toastTxt) - 1] = 0;
    toastUntil = millis() + 1500;
    toastCol = C_TXT;
    toastBar = -1;
    hdrDirty = true;
}
static void toastParam(uint8_t sc, uint8_t id, bool pickup, int dir) {
    const ParamDef& d = paramDef(sc == SC_CUR ? ww::curPart : sc, id);
    int16_t v = ww::getParam(sc, id);
    char val[16]; formatValue(d, v, val);
    if (pickup) snprintf(toastTxt, sizeof(toastTxt), "%s %s %s", d.label, dir > 0 ? ">>" : "<<", val);
    else        snprintf(toastTxt, sizeof(toastTxt), "%s %s", d.label, val);
    toastCol = pickup ? C_AMBER : accent();
    toastBar = (int16_t)((int32_t)(v - d.minV) * 1000 / (d.maxV - d.minV ? d.maxV - d.minV : 1));
    toastUntil = millis() + 1200;
    hdrDirty = true;
}

static void drawHeader() {
    hdr.fillSprite(C_BG);
    uint8_t p = ww::curPart;
    uint32_t pc = partCol(p);
    hdr.fillRect(0, 1, 18, 16, pc);
    txt(hdr, p ? "B" : "A", 9, 9, C_BG, F2, D_MC);
    char nm[20];
    snprintf(nm, sizeof(nm), "%s", ww::part[p].name);
    txt(hdr, nm, 22, 1, C_TXT, F2, D_TL);
    int nx = 22 + hdr.textWidth(nm);
    if (ww::part[p].edited) txt(hdr, "*", nx + 2, 1, C_AMBER, F2, D_TL);
    uint32_t now = millis();
    if (now < toastUntil) {
        int x0 = 150;
        hdr.drawFastVLine(x0 - 4, 2, 14, dimc(toastCol, 50));
        txt(hdr, "> ", x0, 5, toastCol, F0, D_TL);
        txt(hdr, toastTxt, x0 + 10, 5, toastCol, F0, D_TL);
        if (toastBar >= 0) {
            hdr.drawRect(262, 5, 56, 8, dimc(toastCol, 60));
            hdr.fillRect(264, 7, toastBar * 52 / 1000, 4, toastCol);
        }
    } else {
        const ww::Telemetry& t = ww::telem();
        int x = 318;
        char b[16];
        snprintf(b, sizeof(b), "%d%%", (int)ww::cpuLoad());
        txt(hdr, b, x, 5, ww::cpuLoad() > 85 ? C_RED : C_DIM, F0, D_TR); x -= 30;
        bool midiOn = (now - midiActivityMs) < 120;
        hdr.fillRect(x - 6, 6, 6, 6, midiOn ? C_GREEN : C_GRID); x -= 12;
        txt(hdr, "BT", x, 5, bleConnected ? C_CYAN : C_GRID, F0, D_TR); x -= 18;
        snprintf(b, sizeof(b), "%d", (int)(t.bpm + 0.5f));
        txt(hdr, b, x, 1, C_TXT, F2, D_TR); x -= hdr.textWidth(b) + 4;
        if (t.playing) hdr.fillTriangle(x - 8, 4, x - 8, 13, x, 8, C_GREEN);
        else           hdr.fillRect(x - 8, 5, 8, 8, C_DIM);
        x -= 14;
        if (t.recording) { txt(hdr, "REC", x, 5, C_RED, F0, D_TR); x -= 22; }
        if (io::held(io::BTN_SHIFT)) { txt(hdr, "SHIFT", x, 5, C_AMBER, F0, D_TR); x -= 34; }
        if (egFilter) { txt(hdr, "EG:F", x, 5, C_MAGEN, F0, D_TR); }
    }
    hdr.drawFastHLine(0, 17, 320, dimc(accent(), 45));
    hdr.pushSprite(0, 0);
}

static void drawTabs() {
    for (int i = 0; i < T_COUNT; i++) {
        int x = i * 40;
        bool on = (special == SP_NONE && i == curTab) || (special == SP_SYS && i == T_HOME) || ((special == SP_PATCH || special == SP_NAME || special == SP_PICK) && i == T_HOME);
        uint32_t c = TABS[i].col;
        lcd.fillRect(x, 214, 40, 26, on ? c : C_BG);
        if (!on) { lcd.drawFastHLine(x + 2, 214, 36, dimc(c, 70)); lcd.drawFastVLine(x + 39, 218, 18, C_GRID); }
        txt(lcd, TABS[i].name, x + 20, 228, on ? C_BG : dimc(c, 85), F2, D_MC);
    }
}

static void drawStrip() {
    lcd.fillRect(0, 18, 320, 15, C_BG);
    uint32_t a = accent();
    char t[24];
    const char* title = special == SP_PATCH ? "PATCHES" : special == SP_NAME ? "NAME" : special == SP_PICK ? "ASSIGN" : subDef().name;
    snprintf(t, sizeof(t), "> %s", title);
    txt(lcd, t, 3, 21, a, F0, D_TL);
    if (special != SP_NONE) return;
    const TabDef& tb = TABS[curTab];
    if (tb.n > 1) {
        int x = 318;
        for (int i = tb.n - 1; i >= 0; i--) {
            int w = (int)strlen(tb.subs[i].name) * 6 + 8;
            x -= w;
            bool on = i == curSub[curTab];
            if (on) lcd.fillRect(x, 19, w - 2, 12, a); else lcd.drawRect(x, 19, w - 2, 12, dimc(a, 45));
            txt(lcd, tb.subs[i].name, x + (w - 2) / 2, 25, on ? C_BG : dimc(a, 80), F0, D_MC);
            x -= 2;
        }
    }
}

// ------------------------------------------------------------------ cells
static void drawCellSprite(const char* label, const char* value, float norm, bool bip, int enumN, int enumI,
                           bool focus, bool sel, int qIdx, int16_t ghostPos, uint32_t a) {
    cel.fillSprite(C_PANEL);
    uint32_t edge = focus ? a : dimc(a, 32);
    cel.drawRect(0, 0, 78, 44, edge);
    if (sel) cel.drawRect(1, 1, 76, 42, dimc(a, 70));
    txt(cel, label, 4, 4, focus ? a : dimc(a, 75), F0, D_TL);
    if (focus && qIdx >= 0) {
        cel.fillRect(62, 2, 14, 9, a);
        char q[3] = {'Q', (char)('1' + qIdx), 0};
        txt(cel, q, 69, 7, C_PANEL, F0, D_MC);
    }
    txt(cel, value, 74, 14, sel ? C_TXT : dimc(C_TXT, 88), F2, D_TR);
    // loading-bar meter
    cel.drawRect(3, 33, 72, 8, dimc(a, 45));
    if (enumN > 1 && enumN <= 13) {
        for (int i = 0; i < enumN; i++) {
            int x = 6 + i * 66 / (enumN - 1 ? enumN - 1 : 1);
            if (i == enumI) cel.fillRect(x - 2, 35, 5, 4, a); else cel.drawPixel(x, 37, dimc(a, 60));
        }
    } else {
        const int seg = 17;
        if (bip) {
            int c = seg / 2;
            int k = (int)lroundf(norm * 2.0f * (seg / 2)) - (seg / 2);
            int from = k < 0 ? c + k : c, to = k < 0 ? c : c + k;
            for (int i = 0; i < seg; i++) {
                bool on = i >= from && i <= to && (k != 0 || i == c);
                cel.fillRect(5 + i * 4, 35, 3, 4, on ? (i == c ? C_TXT : a) : dimc(a, 18));
            }
        } else {
            int k = (int)lroundf(norm * seg);
            for (int i = 0; i < seg; i++) cel.fillRect(5 + i * 4, 35, 3, 4, i < k ? a : dimc(a, 18));
        }
    }
    if (ghostPos >= 0) {
        int gx = 5 + ghostPos * 67 / 1000;
        cel.fillTriangle(gx - 3, 28, gx + 3, 28, gx, 32, C_AMBER);
    }
}

// push the top 'h' rows of the shared graph sprite
static void pushG(int x, int y, int h) {
    lcd.setClipRect(x, y, 318, h);
    gfx.pushSprite(x, y);
    lcd.clearClipRect();
}

static void cellXY(int r, int c, int& x, int& y) { x = 1 + c * 80; y = rowsY0() + r * 46; }

static void drawParamCell(int r, int c) {
    const Sub& s = subDef();
    int x, y; cellXY(r, c, x, y);
    CRef ref = s.c[r][c];
    if (ref.sc == 0xFF) {
        lcd.fillRect(x, y, 78, 44, C_BG);
        for (int i = 4; i < 78; i += 8) lcd.drawPixel(x + i, y + 22, C_GRID);
        return;
    }
    const ParamDef& d = paramDef(ref.sc == SC_CUR ? ww::curPart : ref.sc, ref.id);
    int16_t v = ww::getParam(ref.sc, ref.id);
    char val[16]; formatValue(d, v, val);
    float norm = (float)(v - d.minV) / (float)(d.maxV - d.minV ? d.maxV - d.minV : 1);
    bool focus = (r == focusRow);
    int16_t gp = (focus && c < 4) ? ghost[c] : -1;
    drawCellSprite(d.label, val, norm, d.minV < 0 && d.fmt != PF_SEMI, d.fmt == PF_ENUM ? (d.maxV - d.minV + 1) : 0,
                   v - d.minV, focus, selCell == r * 4 + c, focus ? c : -1, gp, accent());
    cel.pushSprite(x, y);
}

static void drawAllCells() {
    const Sub& s = subDef();
    for (int r = 0; r < s.rows; r++) for (int c = 0; c < 4; c++) drawParamCell(r, c);
    cellDirty = 0;
}

// ------------------------------------------------------------------ graphs
static void graphFrame(int h, uint32_t a) {
    gfx.fillSprite(C_BG);
    for (int x = 0; x < 318; x += 20) gfx.drawFastVLine(x, 0, h, C_GRID);
    for (int y = 0; y < h; y += 14) gfx.drawFastHLine(0, y, 318, dimc(C_GRID, 80));
    gfx.drawRect(0, 0, 318, h, dimc(a, 40));
    // HUD corner brackets
    uint32_t b = dimc(a, 90);
    gfx.drawFastHLine(0, 0, 10, b); gfx.drawFastVLine(0, 0, 10, b);
    gfx.drawFastHLine(308, 0, 10, b); gfx.drawFastVLine(317, 0, 10, b);
    gfx.drawFastHLine(0, h - 1, 10, b); gfx.drawFastVLine(0, h - 10, 10, b);
    gfx.drawFastHLine(308, h - 1, 10, b); gfx.drawFastVLine(317, h - 10, 10, b);
}
static void glowLine(int x0, int y0, int x1, int y1, uint32_t c) {
    gfx.drawLine(x0, y0 + 1, x1, y1 + 1, dimc(c, 30));
    gfx.drawLine(x0, y0, x1, y1, c);
}

static float waveAt(int w, float t, float pw) {
    t -= floorf(t);
    switch (w) {
        case 0: return 2.0f * t - 1.0f;
        case 1: return t < pw ? 1.0f : -1.0f;
        case 2: return 1.0f - 4.0f * fabsf(t - 0.5f);
        default: return sinf(t * 6.2831853f);
    }
}

static void graphWave(int h, uint32_t a) {
    const int16_t* p = ww::part[ww::curPart].p;
    float l1 = p[P_O1LVL] * 0.001f, l2 = p[P_O2LVL] * 0.001f, ls = p[P_SUBLVL] * 0.001f;
    float ratio = powf(2.0f, (p[P_O2SEMI] + p[P_O2FINE] * 0.01f) / 12.0f);
    float pw = p[P_O1PW] * 0.001f;
    float norm = l1 + l2 + ls; if (norm < 0.05f) norm = 1.0f;
    int py = 0;
    for (int x = 0; x < 240; x++) {
        float t = (float)x / 120.0f;                 // two cycles of OSC1
        float v = waveAt(p[P_O1WAVE], t, pw) * l1 + waveAt(p[P_O2WAVE], t * ratio, 0.5f) * l2 + waveAt(1, t * 0.5f, 0.5f) * ls;
        v /= norm;
        int y = h / 2 - (int)(v * (h / 2 - 5));
        if (x) glowLine(x + 3, py, x + 4, y, a);
        py = y;
    }
    char b[24];
    snprintf(b, sizeof(b), "O1 %s", EN_WAVE[p[P_O1WAVE]]); txt(gfx, b, 250, 6, a, F0, D_TL);
    snprintf(b, sizeof(b), "O2 %s", EN_WAVE[p[P_O2WAVE]]); txt(gfx, b, 250, 16, dimc(a, 75), F0, D_TL);
    snprintf(b, sizeof(b), "%+dst %+dc", p[P_O2SEMI], p[P_O2FINE]); txt(gfx, b, 250, 26, dimc(a, 60), F0, D_TL);
}

// rough analog-prototype magnitude response for the display
static float filterMagDb(int type, float w, float res) {
    float re, im;
    if (type == 0) {                       // 4-pole ladder: 1 / ((1+s)^4 + k)
        float k = 4.15f * res * 0.92f;
        float r2 = 1.0f - w * w, i2 = 2.0f * w;          // (1+s)^2
        float r4 = r2 * r2 - i2 * i2, i4 = 2.0f * r2 * i2;
        re = r4 + k; im = i4;
        float m = 1.0f / sqrtf(re * re + im * im) * (1.0f + k * 0.55f) / (1.0f + k);
        return 20.0f * log10f(m + 1e-6f) + 6.0f * res;
    }
    float K = (type == 1) ? (2.0f - 2.0f * res) : (2.0f - 1.95f * res);
    if (K < 0.06f) K = 0.06f;
    re = 1.0f - w * w; im = K * w;
    float den = sqrtf(re * re + im * im);
    float num = 1.0f;
    if (type == 3) num = K * w * 1.1f;
    else if (type == 4) num = w * w;
    return 20.0f * log10f(num / den + 1e-6f);
}

static void graphFilter(int h, uint32_t a) {
    const int16_t* p = ww::part[ww::curPart].p;
    float fcM = mapCutM(p[P_CUTOFF]);
    float fc = 440.0f * powf(2.0f, (fcM - 69.0f) / 12.0f);
    float res = p[P_RESO] * 0.001f;
    int type = p[P_FTYPE];
    int prevY = 0;
    for (int x = 0; x < 318; x++) {
        float f = 20.0f * powf(1000.0f, (float)x / 317.0f);
        float db = filterMagDb(type, f / fc, res);
        if (db > 18.0f) db = 18.0f;
        if (db < -42.0f) db = -42.0f;
        int y = (int)((18.0f - db) / 60.0f * (h - 6)) + 3;
        for (int yy = y + 2; yy < h - 1; yy += 3) gfx.drawPixel(x, yy, dimc(a, 22));
        if (x) glowLine(x - 1, prevY, x, y, a);
        prevY = y;
    }
    int cx = (int)(log10f(fc / 20.0f) / 3.0f * 317.0f);
    gfx.drawFastVLine(cx, 2, h - 4, dimc(C_TXT, 45));
    // envelope amount arrow
    float envSemi = (p[P_FENV] * 0.001f) * fabsf(p[P_FENV] * 0.001f) * 84.0f;
    float fe = fc * powf(2.0f, envSemi / 12.0f);
    int ex = (int)(log10f(fmaxf(20.0f, fminf(20000.0f, fe)) / 20.0f) / 3.0f * 317.0f);
    if (ex != cx) { gfx.drawLine(cx, 8, ex, 8, C_AMBER); gfx.fillTriangle(ex, 8, ex + (ex > cx ? -5 : 5), 5, ex + (ex > cx ? -5 : 5), 11, C_AMBER); }
    char b[32]; char fv[12]; formatValue(PART_DEFS[P_CUTOFF], p[P_CUTOFF], fv);
    snprintf(b, sizeof(b), "%s  %s  RES %d%%", EN_FILT[type], fv, p[P_RESO] / 10);
    txt(gfx, b, 6, h - 12, a, F0, D_TL);
    txt(gfx, "DRAG: X=CUTOFF Y=RESO", 312, h - 12, dimc(a, 50), F0, D_TR);
}

// envelope geometry shared by drawing and touch editing
static int envSegW(int16_t v) { float t = mapTime(v); return 6 + (int)(34.0f * sqrtf(t / 10.0f)); }
static int16_t envSegToVal(int w) {
    float u = (float)(w - 6) / 34.0f; if (u < 0) u = 0; if (u > 1) u = 1;
    float t = 10.0f * u * u;
    float x = cbrtf(fmaxf(0.0f, (t - 0.001f) / 10.0f));
    return (int16_t)(x * 1000.0f + 0.5f);
}
static void envPoints(int base, int x0, int h, int px[5], int py[5]) {
    const int16_t* p = ww::part[ww::curPart].p;
    int top = 12, bot = h - 6;
    float s = p[base + 2] * 0.001f;
    px[0] = x0;                         py[0] = bot;
    px[1] = px[0] + envSegW(p[base]);   py[1] = top;
    px[2] = px[1] + envSegW(p[base + 1]); py[2] = bot - (int)(s * (bot - top));
    px[3] = px[2] + 22;                 py[3] = py[2];
    px[4] = px[3] + envSegW(p[base + 3]); py[4] = bot;
}
static void graphEnv(int h, uint32_t) {
    const int bases[2] = {P_AA, P_FA};
    const uint32_t cols[2] = {C_GREEN, C_MAGEN};
    const char* names[2] = {"AMP", "FILTER"};
    for (int e = 0; e < 2; e++) {
        int x0 = e * 159 + 6;
        int px[5], py[5]; envPoints(bases[e], x0, h, px, py);
        uint32_t c = cols[e];
        bool active = (e == 1) == egFilter;
        if (!active) c = dimc(c, 55);
        for (int i = 0; i < 4; i++) glowLine(px[i], py[i], px[i + 1], py[i + 1], c);
        for (int i = 1; i < 5; i++) gfx.fillRect(px[i] - 2, py[i] - 2, 5, 5, i == 4 ? c : C_TXT);
        txt(gfx, names[e], x0, 2, c, F0, D_TL);
        if (active) txt(gfx, "<POTS", x0 + 40, 2, C_AMBER, F0, D_TL);
    }
    gfx.drawFastVLine(159, 4, h - 8, C_GRID);
}

static void graphLfo(int h, uint32_t a, bool two) {
    const int16_t* p = ww::part[ww::curPart].p;
    int w = two ? p[P_L2WAVE] : p[P_L1WAVE];
    int depth = two ? p[P_L2DEPTH] : p[P_L1DEPTH];
    int py = 0;
    uint32_t r = 12345;
    float hold = 0.0f;
    for (int x = 0; x < 230; x++) {
        float t = x / 57.5f;
        float v;
        float ph = t - floorf(t);
        switch (w) {
            case 0: v = sinf(ph * 6.2831853f); break;
            case 1: v = 1.0f - 4.0f * fabsf(ph - 0.5f); break;
            case 2: v = 2.0f * ph - 1.0f; break;
            case 3: v = ph < 0.5f ? 1.0f : -1.0f; break;
            default:
                if (x % 29 == 0) { r = r * 1103515245u + 12345u; hold = ((r >> 16) & 1023) / 511.5f - 1.0f; }
                v = hold; break;
        }
        v *= 0.25f + 0.75f * depth / 1000.0f;
        int y = h / 2 - (int)(v * (h / 2 - 5));
        if (x) glowLine(x + 3, py, x + 4, y, a);
        py = y;
    }
    char rate[12]; char b[24];
    int sync = two ? p[P_L2SYNC] : p[P_L1SYNC];
    if (sync) snprintf(rate, sizeof(rate), "%s", EN_SYNC[sync]);
    else formatValue(PART_DEFS[two ? P_L2RATE : P_L1RATE], two ? p[P_L2RATE] : p[P_L1RATE], rate);
    snprintf(b, sizeof(b), "> %s", EN_DEST[two ? p[P_L2DEST] : p[P_L1DEST]]);
    txt(gfx, rate, 240, 6, a, F0, D_TL);
    txt(gfx, b, 240, 17, dimc(a, 80), F0, D_TL);
    snprintf(b, sizeof(b), "AMT %d%%", depth / 10);
    txt(gfx, b, 240, 28, dimc(a, 60), F0, D_TL);
}

static void graphFx(int h, uint32_t a) {
    const int16_t* p = ww::part[ww::curPart].p;
    char dl[12];
    if (p[P_DLYSYNC]) snprintf(dl, sizeof(dl), "%s", EN_SYNC[p[P_DLYSYNC]]); else formatValue(PART_DEFS[P_DLYTIME], p[P_DLYTIME], dl);
    const char* labels[6] = {EN_COLOR[p[P_COLOR]], EN_MODFX[p[P_MODFX]], dl, "EQ", "VERB", "MASTER"};
    const char* heads[6]  = {"COLOR", "MOD", "DELAY", "TONE", "SEND", "OUT"};
    bool on[6] = {p[P_COLOR] != 0, p[P_MODFX] != 0, p[P_DLYMIX] > 0, p[P_EQLOW] != 0 || p[P_EQHIGH] != 0, p[P_REVSEND] > 0, true};
    for (int i = 0; i < 6; i++) {
        int x = 4 + i * 52, y = (h - 26) / 2;
        uint32_t c = on[i] ? a : dimc(a, 35);
        if (on[i]) gfx.fillRect(x, y, 44, 26, dimc(a, 18));
        neonRect(gfx, x, y, 44, 26, c, on[i]);
        txt(gfx, heads[i], x + 22, y + 6, dimc(c, 80), F0, D_MC);
        txt(gfx, labels[i], x + 22, y + 17, on[i] ? C_TXT : dimc(C_TXT, 40), F0, D_MC);
        if (i < 5) { gfx.drawFastHLine(x + 45, y + 13, 6, dimc(a, 60)); gfx.drawPixel(x + 50, y + 12, a); gfx.drawPixel(x + 50, y + 14, a); }
    }
}

static void graphVoices(int h, uint32_t a) {
    const ww::Telemetry& t = ww::telem();
    int n = WW_VOICES < 12 ? WW_VOICES : 12;
    int w = 314 / n;
    for (int v = 0; v < n; v++) {
        int x = 2 + v * w;
        float lv = t.voiceLvl[v];
        uint32_t c = partCol(t.voicePart[v]);
        gfx.drawRect(x, 3, w - 3, h - 6, lv > 0.001f ? dimc(c, 70) : C_GRID);
        int bh = (int)(lv * (h - 18));
        if (bh > 0) gfx.fillRect(x + 2, h - 5 - bh, w - 7, bh, dimc(c, 60));
        if (lv > 0.001f) { char nn[6]; noteName(t.voiceNote[v], nn); txt(gfx, nn, x + (w - 3) / 2, 8, C_TXT, F0, D_TC); }
    }
    (void)a;
}

static void graphArp(int h, uint32_t a) {
    const ww::Telemetry& t = ww::telem();
    uint8_t p = ww::curPart;
    bool on = ww::part[p].p[P_ARPON];
    txt(gfx, on ? "ARP ON" : "ARP OFF", 8, 6, on ? a : C_DIM, F2, D_TL);
    txt(gfx, t.latch[p] ? "LATCH" : "", 90, 8, C_AMBER, F0, D_TL);
    char b[32];
    snprintf(b, sizeof(b), "HELD %d", t.heldCount[p]);
    txt(gfx, b, 90, 20, C_DIM, F0, D_TL);
    txt(gfx, "SHIFT+ARP = LATCH   KB: CHORD MEMORY FEEDS THE ARP", 8, h - 12, dimc(a, 55), F0, D_TL);
    for (int i = 0; i < 16; i++) {
        bool lit = t.arpActive[p] && ((t.ticks / 24) % 16) == (uint32_t)i;
        gfx.fillRect(160 + i * 9, 10, 7, 7, lit ? a : C_GRID);
    }
}

static void drawGraph() {
    const Sub& s = subDef();
    if (s.graph == GR_NONE) { graphDirty = false; return; }
    int h = graphH();
    uint32_t a = accent();
    graphFrame(h, a);
    switch (s.graph) {
        case GR_WAVE:   graphWave(h, a); break;
        case GR_FILTER: graphFilter(h, a); break;
        case GR_ENV:    graphEnv(h, a); break;
        case GR_LFO1:   graphLfo(h, a, false); break;
        case GR_LFO2:   graphLfo(h, a, true); break;
        case GR_FX:     graphFx(h, a); break;
        case GR_VOICES: graphVoices(h, a); break;
        case GR_ARP:    graphArp(h, a); break;
        default: break;
    }
    pushG(1, 33, h);
    graphDirty = false;
}

// ------------------------------------------------------------------ HOME
static void homeName() {
    uint8_t p = ww::curPart;
    gfx.fillSprite(C_BG);
    stripedText(gfx, ww::part[p].name, 4, 3, F4, lerpc(C_TXT, partCol(p), 0.3f), dimc(C_PURPLE, 90));
    char b[40];
    const int16_t* pp = ww::part[p].p;
    snprintf(b, sizeof(b), "PART %c  #%02d  %s  %s", p ? 'B' : 'A', ww::part[p].slot + 1, EN_MODE[pp[P_MODE]], EN_FILT[pp[P_FTYPE]]);
    txt(gfx, b, 316, 6, dimc(partCol(p), 90), F0, D_TR);
    txt(gfx, "THE WEREWOLF // ZOMBI SS", 316, 18, C_GRID, F0, D_TR);
    pushG(1, 19, 34);
}

static void homePartBox(uint8_t p) {
    int x = p ? 162 : 2, y = 55;
    const ww::Telemetry& t = ww::telem();
    uint32_t c = partCol(p);
    bool sel = p == ww::curPart;
    box.fillSprite(sel ? dimc(c, 12) : C_PANEL);
    box.drawRect(0, 0, 156, 42, sel ? c : dimc(c, 40));
    box.fillRect(2, 2, 14, 14, c);
    txt(box, p ? "B" : "A", 9, 9, C_BG, F2, D_MC);
    txt(box, ww::part[p].name, 20, 1, sel ? C_TXT : dimc(C_TXT, 70), F2, D_TL);
    // voice fangs
    for (int v = 0; v < WW_VOICES && v < 16; v++) {
        float lv = (t.voicePart[v] == p) ? t.voiceLvl[v] : 0.0f;
        int bh = (int)(lv * 16.0f);
        box.drawRect(4 + v * 8, 21, 6, 18, C_GRID);
        if (bh > 0) box.fillRect(5 + v * 8, 38 - bh, 4, bh, c);
    }
    int bx = 74;
    auto badge = [&](const char* s, bool on, uint32_t col) {
        int w = (int)strlen(s) * 6 + 4;
        if (on) box.fillRect(bx, 22, w, 9, col); else box.drawRect(bx, 22, w, 9, C_GRID);
        txt(box, s, bx + w / 2, 27, on ? C_BG : C_GRID, F0, D_MC);
        bx += w + 2;
    };
    badge("ARP", ww::part[p].p[P_ARPON] != 0, C_RED);
    badge("LAT", t.latch[p], C_AMBER);
    badge("SEQ", t.seqOn[p], C_GREEN);
    char o[8]; snprintf(o, sizeof(o), "OCT%+d", (int)ww::octShift[p]);
    txt(box, o, 152, 33, ww::octShift[p] ? C_AMBER : C_GRID, F0, D_TR);
    box.pushSprite(x, y);
}

static void homeScope() {
    gfx.fillSprite(C_BG);
    const int W = 218, H = 55;
    uint32_t a = C_CYAN;
    for (int x = 0; x < W; x += 18) gfx.drawFastVLine(x, 0, H, dimc(C_GRID, 70));
    gfx.drawFastHLine(0, H / 2, W, C_GRID);
    gfx.drawFastHLine(0, 0, 12, a); gfx.drawFastVLine(0, 0, 12, a);
    gfx.drawFastHLine(W - 12, 0, 12, a); gfx.drawFastVLine(W - 1, 0, 12, a);
    gfx.drawFastHLine(0, H - 1, 12, a); gfx.drawFastVLine(0, H - 12, 12, a);
    gfx.drawFastHLine(W - 12, H - 1, 12, a); gfx.drawFastVLine(W - 1, H - 12, 12, a);
    const int16_t* sb = ww::scopeBuf();
    uint16_t w = ww::scopePos();
    int start = (int)w - 256;
    int trig = start;
    for (int i = start + 1; i < start + 40; i++) {
        if (sb[(i - 1) & 255] < 0 && sb[i & 255] >= 0) { trig = i; break; }
    }
    int py = H / 2;
    for (int x = 0; x < W - 4 && x < 214; x++) {
        int s = sb[(trig + x) & 255];
        int y = H / 2 - s * (H / 2 - 3) / 16384;
        if (y < 1) y = 1;
        if (y > H - 2) y = H - 2;
        if (x) { gfx.drawLine(x + 1, py + 1, x + 2, y + 1, dimc(a, 30)); gfx.drawLine(x + 1, py, x + 2, y, a); }
        py = y;
    }
    // right panel: BPM, beat, meters
    const ww::Telemetry& t = ww::telem();
    int rx = 224;
    char b[12];
    snprintf(b, sizeof(b), "%d", (int)(t.bpm + 0.5f));
    txt(gfx, b, rx, 0, C_TXT, F4, D_TL);
    txt(gfx, "BPM", rx + 2, 27, C_DIM, F0, D_TL);
    for (int i = 0; i < 4; i++) {
        bool on = t.playing && (t.beats & 3) == (uint32_t)i;
        gfx.fillRect(rx + 2 + i * 10, 40, 8, 8, on ? (i == 0 ? C_PINK : C_CYAN) : C_GRID);
    }
    if (t.playing) gfx.fillTriangle(rx + 46, 39, rx + 46, 49, rx + 54, 44, C_GREEN);
    // vertical meters
    int mx = 290;
    float pk[2] = {t.peakL, t.peakR};
    for (int c = 0; c < 2; c++) {
        int x = mx + c * 9;
        gfx.drawRect(x, 0, 7, H, C_GRID);
        int bh = (int)(pk[c] * (H - 2));
        for (int yy = 0; yy < bh; yy += 3) {
            float f = (float)yy / (H - 2);
            gfx.fillRect(x + 1, H - 2 - yy, 5, 2, f > 0.85f ? C_RED : f > 0.6f ? C_AMBER : C_GREEN);
        }
    }
    if (t.gr > 0.02f) gfx.fillRect(mx + 18, 0, 3, (int)(t.gr * H), C_RED);
    pushG(1, 99, H);
}

static void homeMacros() {
    for (int i = 0; i < 4; i++) {
        uint8_t id = store::macros[i];
        const ParamDef& d = PART_DEFS[id];
        int16_t v = ww::getParam(SC_CUR, id);
        char val[16]; formatValue(d, v, val);
        float norm = (float)(v - d.minV) / (float)(d.maxV - d.minV ? d.maxV - d.minV : 1);
        drawCellSprite(d.label, val, norm, d.minV < 0 && d.fmt != PF_SEMI, d.fmt == PF_ENUM ? d.maxV - d.minV + 1 : 0,
                       v - d.minV, true, false, i, ghost[i], C_PINK);
        cel.pushSprite(1 + i * 80, 166);
    }
}

static void drawHome(bool full) {
    if (full) {
        lcd.fillRect(0, 18, 320, 196, C_BG);
        homeName();
        txt(lcd, "MACROS Q1-Q4  (HOLD A CELL TO ASSIGN)", 4, 157, C_GRID, F0, D_TL);
        homeMacros();
    }
    homePartBox(0);
    homePartBox(1);
}

// ------------------------------------------------------------------ STEP SEQUENCER page
static void seqStepRect(int i, int& x, int& y) { x = 1 + (i & 7) * 40; y = 34 + (i >> 3) * 32; }
static void drawSeqStep(int i) {
    uint8_t p = ww::curPart;
    const Pattern& pt = ww::pattern[p];
    const SeqStep& s = pt.st[i];
    const ww::Telemetry& t = ww::telem();
    int x, y; seqStepRect(i, x, y);
    bool inLen = i < pt.len;
    bool playhead = t.playing && t.seqOn[p] && t.seqStep[p] == i;
    uint32_t a = C_RED;
    stp.fillSprite(inLen ? C_PANEL : C_BG);
    if (s.note != STEP_REST && inLen) {
        int vh = s.vel * 26 / 127;
        stp.fillRect(1, 29 - vh, 37, vh, dimc(a, 25 + (s.flags & SF_ACCENT ? 25 : 0)));
        char nn[6]; noteName(s.note, nn);
        txt(stp, nn, 19, 9, C_TXT, F0, D_MC);
        int gw = (s.gate >= STEP_TIE ? 35 : s.gate * 35 / 100);
        stp.fillRect(2, 24, gw, 2, s.gate >= STEP_TIE ? C_CYAN : C_TXT);
        if (s.flags & SF_ACCENT) txt(stp, "A", 3, 2, C_AMBER, F0, D_TL);
        if (s.flags & SF_SLIDE)  txt(stp, "S", 35, 2, C_CYAN, F0, D_TR);
        if (s.prob < 100) { char pr[6]; snprintf(pr, sizeof(pr), "%d", s.prob); txt(stp, pr, 19, 16, C_DIM, F0, D_MC); }
    } else if (inLen) {
        stp.drawFastHLine(14, 15, 11, C_GRID);
    }
    stp.drawRect(0, 0, 39, 30, playhead ? C_TXT : (i == seqSel ? a : (inLen ? dimc(a, 35) : C_GRID)));
    if (i == seqSel) stp.drawRect(1, 1, 37, 28, dimc(a, 80));
    if (t.recording && t.recPart == p && !t.playing && t.recStep == i) stp.fillRect(30, 22, 6, 6, C_RED);
    stp.pushSprite(x, y);
}
static void drawSeqFields() {
    uint8_t p = ww::curPart;
    const SeqStep& s = ww::pattern[p].st[seqSel];
    char v[12];
    for (int i = 0; i < 4; i++) {
        const char* lb = i == 0 ? "NOTE" : i == 1 ? "VELO" : i == 2 ? "GATE" : "PROB";
        float n = 0;
        if (i == 0) { if (s.note == STEP_REST) strcpy(v, "REST"); else noteName(s.note, v); n = s.note == STEP_REST ? 0 : s.note / 127.0f; }
        if (i == 1) { snprintf(v, sizeof(v), "%d", s.vel); n = s.vel / 127.0f; }
        if (i == 2) { if (s.gate >= STEP_TIE) strcpy(v, "TIE"); else snprintf(v, sizeof(v), "%d%%", s.gate); n = s.gate / 101.0f; }
        if (i == 3) { snprintf(v, sizeof(v), "%d%%", s.prob); n = s.prob / 100.0f; }
        char lab[12]; snprintf(lab, sizeof(lab), "%s %02d", lb, seqSel + 1);
        drawCellSprite(lab, v, n, false, 0, 0, true, false, i, -1, C_RED);
        cel.pushSprite(1 + i * 80, 100);
    }
}
static const char* SEQ_BTN[8] = {"SEQ", "REC", "ACC", "SLIDE", "TIE", "CLEAR", "LEN", "DIV"};
static const char* SEQ_BTN2[8] = {"PAT-", "", "PAT+", "LOAD", "SAVE", "TR-", "", "TR+"};
static void drawSeqButtons() {
    uint8_t p = ww::curPart;
    const ww::Telemetry& t = ww::telem();
    const Pattern& pt = ww::pattern[p];
    const SeqStep& s = pt.st[seqSel];
    for (int i = 0; i < 8; i++) {
        int x = 1 + i * 40, y = 146;
        bool on = (i == 0 && t.seqOn[p]) || (i == 1 && t.recording && t.recPart == p) ||
                  (i == 2 && (s.flags & SF_ACCENT)) || (i == 3 && (s.flags & SF_SLIDE)) || (i == 4 && s.gate >= STEP_TIE);
        uint32_t c = i == 1 ? C_RED : C_RED;
        lcd.fillRect(x, y, 38, 30, on ? c : C_PANEL);
        lcd.drawRect(x, y, 38, 30, on ? c : dimc(c, 45));
        char lb[10];
        if (i == 6) snprintf(lb, sizeof(lb), "LEN%d", pt.len);
        else if (i == 7) snprintf(lb, sizeof(lb), "%s", EN_DIV[pt.div < WW_NUM_DIVS ? pt.div : 9]);
        else snprintf(lb, sizeof(lb), "%s", SEQ_BTN[i]);
        txt(lcd, lb, x + 19, y + 15, on ? C_BG : C_TXT, F0, D_MC);
    }
    for (int i = 0; i < 8; i++) {
        int x = 1 + i * 40, y = 180;
        lcd.fillRect(x, y, 38, 30, C_BG);
        char lb[10];
        if (i == 1) snprintf(lb, sizeof(lb), "P%02d", patSlot + 1);
        else if (i == 6) snprintf(lb, sizeof(lb), "%+d", (int)(int8_t)pt.transpose);
        else snprintf(lb, sizeof(lb), "%s", SEQ_BTN2[i]);
        bool btn = SEQ_BTN2[i][0] != 0;
        if (btn) lcd.drawRect(x, y, 38, 30, dimc(C_RED, 45));
        txt(lcd, lb, x + 19, y + 15, btn ? C_DIM : C_TXT, F0, D_MC);
    }
}
static uint8_t seqDrawnStep[2] = {255, 255};
static void drawSeq(bool full) {
    if (full) {
        lcd.fillRect(0, 33, 320, 181, C_BG);
        for (int i = 0; i < WW_SEQ_STEPS; i++) drawSeqStep(i);
        drawSeqFields();
        drawSeqButtons();
    }
}

// ------------------------------------------------------------------ XY page (HUD)
template <typename G>
static void xyPadInto(G& g, int ox, int oy, int W, int H, uint32_t a) {
    g.fillRect(ox, oy, W, H, C_BG);
    for (int i = 1; i < 6; i++) { g.drawFastVLine(ox + i * W / 6, oy, H, C_GRID); g.drawFastHLine(ox, oy + i * H / 6, W, C_GRID); }
    g.drawCircle(ox + W / 2, oy + H / 2, 70, dimc(a, 35));
    g.drawCircle(ox + W / 2, oy + H / 2, 40, dimc(a, 25));
    g.drawFastHLine(ox, oy, 16, a); g.drawFastVLine(ox, oy, 16, a);
    g.drawFastHLine(ox + W - 16, oy, 16, a); g.drawFastVLine(ox + W - 1, oy, 16, a);
    g.drawFastHLine(ox, oy + H - 1, 16, a); g.drawFastVLine(ox, oy + H - 16, 16, a);
    g.drawFastHLine(ox + W - 16, oy + H - 1, 16, a); g.drawFastVLine(ox + W - 1, oy + H - 16, 16, a);
    const ParamDef& dx = PART_DEFS[xyX];
    const ParamDef& dy = PART_DEFS[xyY];
    int16_t vx = ww::getParam(SC_CUR, xyX), vy = ww::getParam(SC_CUR, xyY);
    int px = ox + (int)((int32_t)(vx - dx.minV) * (W - 1) / (dx.maxV - dx.minV ? dx.maxV - dx.minV : 1));
    int py = oy + H - 1 - (int)((int32_t)(vy - dy.minV) * (H - 1) / (dy.maxV - dy.minV ? dy.maxV - dy.minV : 1));
    int sx = ox - 2, sy = oy - 34;                     // trail is stored in screen coordinates
    for (int i = 0; i < xyTrailN; i++) g.fillRect(xyTrail[i][0] + sx - 1, xyTrail[i][1] + sy - 1, 3, 3, dimc(a, 20 + i * 5));
    g.drawFastHLine(ox, py, W, dimc(C_CYAN, 45));
    g.drawFastVLine(px, oy, H, dimc(C_CYAN, 45));
    g.drawCircle(px, py, 7, C_CYAN);
    g.fillCircle(px, py, 3, C_TXT);
}
static void drawXYPad(int X0, int Y0, int W, int H, uint32_t a) {
    if (xySpr) { xyPadInto(xyS, 0, 0, W, H, a); xyS.pushSprite(X0, Y0); }
    else xyPadInto(lcd, X0, Y0, W, H, a);
}

static void drawXY(bool full) {
    const int X0 = 2, Y0 = 34, W = 222, H = 178;
    uint32_t a = C_PURPLE;
    if (full) {
        lcd.fillRect(0, 33, 320, 181, C_BG);
        int bx = 230;
        txt(lcd, "X >", bx, 40, dimc(a, 70), F0, D_TL);
        txt(lcd, PART_DEFS[xyX].name, bx, 52, C_TXT, F0, D_TL);
        txt(lcd, "Y >", bx, 76, dimc(a, 70), F0, D_TL);
        txt(lcd, PART_DEFS[xyY].name, bx, 88, C_TXT, F0, D_TL);
        lcd.drawRect(bx - 2, 36, 90, 30, dimc(a, 40));
        lcd.drawRect(bx - 2, 72, 90, 30, dimc(a, 40));
        lcd.fillRect(bx - 2, 112, 90, 28, xySpring ? a : C_PANEL);
        lcd.drawRect(bx - 2, 112, 90, 28, a);
        txt(lcd, xySpring ? "SPRING ON" : "SPRING OFF", bx + 43, 126, xySpring ? C_BG : C_TXT, F0, D_MC);
        txt(lcd, "TAP X/Y TO", bx, 150, C_GRID, F0, D_TL);
        txt(lcd, "ASSIGN. Q1/Q2", bx, 160, C_GRID, F0, D_TL);
        txt(lcd, "MOVE THE DOT.", bx, 170, C_GRID, F0, D_TL);
    }
    // pad: drawn into a PSRAM sprite when available (no flicker), else straight to the LCD
    drawXYPad(X0, Y0, W, H, a);
    const ParamDef& dx = PART_DEFS[xyX];
    const ParamDef& dy = PART_DEFS[xyY];
    int16_t vx = ww::getParam(SC_CUR, xyX), vy = ww::getParam(SC_CUR, xyY);
    char v1[12], v2[12]; formatValue(dx, vx, v1); formatValue(dy, vy, v2);
    lcd.fillRect(230, 62, 86, 9, C_BG); txt(lcd, v1, 314, 62, a, F0, D_TR);
    lcd.fillRect(230, 98, 86, 9, C_BG); txt(lcd, v2, 314, 98, a, F0, D_TR);
}

// ------------------------------------------------------------------ KEYS page
static const uint8_t SCALES[11][12] = {
    {0,1,2,3,4,5,6,7,8,9,10,11}, {0,2,4,5,7,9,11}, {0,2,3,5,7,8,10}, {0,2,3,5,7,9,10}, {0,1,3,5,7,8,10},
    {0,2,4,6,7,9,11}, {0,2,4,5,7,9,10}, {0,2,3,5,7,8,11}, {0,2,4,7,9}, {0,3,5,7,10}, {0,3,5,6,7,10}};
static const uint8_t SCALE_N[11] = {12, 7, 7, 7, 7, 7, 7, 7, 5, 5, 6};
static int keyNote(int i) {      // pad 0 = bottom-left
    int sc = ww::gp[G_SCALE] < 11 ? ww::gp[G_SCALE] : 0;
    int n = SCALE_N[sc];
    int base = 48 + ww::gp[G_ROOT] + keysOct * 12;
    return base + (i / n) * 12 + SCALES[sc][i % n];
}
static void keyRect(int i, int& x, int& y) { int col = i & 3, row = 3 - (i >> 2); x = 2 + col * 79; y = 34 + row * 45; }
static void drawKey(int i) {
    int x, y; keyRect(i, x, y);
    int n = keyNote(i);
    bool root = ((n - ww::gp[G_ROOT]) % 12 + 12) % 12 == 0;
    bool on = (keyDown == i) || (keysLatched & (1u << i));
    uint32_t c = partCol(ww::curPart);
    lcd.fillRect(x, y, 76, 42, on ? c : (root ? dimc(c, 22) : C_PANEL));
    lcd.drawRect(x, y, 76, 42, on ? C_TXT : dimc(C_PURPLE, root ? 90 : 45));
    char nn[6]; noteName(n, nn);
    txt(lcd, nn, x + 38, y + 21, on ? C_BG : C_TXT, F2, D_MC);
}
static void drawKeys(bool full) {
    if (full) {
        lcd.fillRect(0, 33, 320, 181, C_BG);
        char b[40];
        snprintf(b, sizeof(b), "%s %s  OCT %+d", EN_ROOT[ww::gp[G_ROOT]], EN_SCALE[ww::gp[G_SCALE]], keysOct);
        lcd.fillRect(120, 19, 200, 13, C_BG);
        txt(lcd, b, 110, 21, C_PURPLE, F0, D_TL);
        const char* lb[3] = {"OCT-", "OCT+", "HOLD"};
        for (int i = 0; i < 3; i++) {
            int x = 222 + i * 33;
            bool on = i == 2 && keysHold;
            if (on) lcd.fillRect(x, 19, 31, 12, C_PURPLE); else lcd.drawRect(x, 19, 31, 12, dimc(C_PURPLE, 60));
            txt(lcd, lb[i], x + 15, 25, on ? C_BG : C_TXT, F0, D_MC);
        }
    }
    for (int i = 0; i < 16; i++) drawKey(i);
}

// ------------------------------------------------------------------ PATCH browser
static const char* PATCH_BTN[6] = {"SAVE", "SAVE AS", "RENAME", "INIT", "COPY A>B", "SAVE SET"};
static void drawPatchList() {
    for (int r = 0; r < 8; r++) {
        int slot = listTop + r;
        int y = 34 + r * 22;
        bool cur = slot == ww::part[patchTarget].slot;
        bool sel = slot == listCur;
        uint32_t c = partCol(patchTarget);
        lcd.fillRect(1, y, 222, 20, cur ? dimc(c, 25) : C_BG);
        if (sel) lcd.drawRect(1, y, 222, 20, c);
        char b[24];
        snprintf(b, sizeof(b), "%02d", slot + 1);
        txt(lcd, b, 6, y + 10, sel ? c : C_DIM, F0, D_ML);
        const char* nm = store::names[slot][0] ? store::names[slot] : "- empty -";
        txt(lcd, nm, 26, y + 2, store::names[slot][0] ? C_TXT : C_GRID, F2, D_TL);
    }
    // scrollbar
    lcd.fillRect(226, 34, 4, 176, C_GRID);
    lcd.fillRect(226, 34 + listTop * 176 / WW_PATCH_SLOTS, 4, 8 * 176 / WW_PATCH_SLOTS, C_PINK);
}
static void drawPatch(bool full) {
    if (full) {
        lcd.fillRect(0, 33, 320, 181, C_BG);
        lcd.fillRect(150, 19, 170, 13, C_BG);
        for (int i = 0; i < 2; i++) {
            int x = 262 + i * 28;
            bool on = patchTarget == i;
            uint32_t c = partCol(i);
            if (on) lcd.fillRect(x, 19, 26, 12, c); else lcd.drawRect(x, 19, 26, 12, dimc(c, 50));
            txt(lcd, i ? "B" : "A", x + 13, 25, on ? C_BG : c, F0, D_MC);
        }
        txt(lcd, "LOAD INTO", 258, 22, C_DIM, F0, D_TR);
        for (int i = 0; i < 6; i++) {
            int y = 34 + i * 30;
            lcd.drawRect(234, y, 84, 26, dimc(C_PINK, 55));
            txt(lcd, PATCH_BTN[i], 276, y + 13, C_TXT, F0, D_MC);
        }
    }
    drawPatchList();
}

// ------------------------------------------------------------------ NAME entry
static const char* KB_ROWS[4] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM _<"};
static void drawName(bool full) {
    if (full) {
        lcd.fillRect(0, 33, 320, 181, C_BG);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 10; c++) {
                int x = 1 + c * 32, y = 70 + r * 30;
                lcd.drawRect(x, y, 30, 28, dimc(C_PINK, 50));
                char k[2] = {KB_ROWS[r][c], 0};
                txt(lcd, k[0] == ' ' ? "SP" : k[0] == '<' ? "DEL" : k, x + 15, y + 14, C_TXT, F0, D_MC);
            }
        lcd.drawRect(220, 36, 46, 28, C_DIM); txt(lcd, "CANCEL", 243, 50, C_DIM, F0, D_MC);
        lcd.fillRect(270, 36, 48, 28, C_PINK); txt(lcd, "OK", 294, 50, C_BG, F2, D_MC);
    }
    lcd.fillRect(1, 36, 216, 28, C_PANEL);
    lcd.drawRect(1, 36, 216, 28, C_PINK);
    char b[16]; snprintf(b, sizeof(b), "%s_", nameBuf);
    txt(lcd, b, 8, 42, C_TXT, F2, D_TL);
}

// ------------------------------------------------------------------ PICK (assign param)
static uint8_t pickList[NUM_PART_PARAMS];
static int     pickN = 0;
static void buildPickList() {
    pickN = 0;
    for (int i = 0; i < NUM_PART_PARAMS; i++)
        if (PART_DEFS[i].fmt != PF_ENUM || pickFor < 4) pickList[pickN++] = (uint8_t)i;
}
static void drawPick(bool full) {
    if (full) lcd.fillRect(0, 33, 320, 181, C_BG);
    for (int r = 0; r < 8; r++) {
        int i = listTop + r;
        int y = 34 + r * 22;
        lcd.fillRect(1, y, 316, 20, i == listCur ? dimc(C_PINK, 25) : C_BG);
        if (i >= pickN) continue;
        if (i == listCur) lcd.drawRect(1, y, 316, 20, C_PINK);
        txt(lcd, PART_DEFS[pickList[i]].name, 8, y + 2, C_TXT, F2, D_TL);
    }
}

// ------------------------------------------------------------------ SYS actions
static const char* SYS_BTN[4] = {"SAVE SESSION", "CALIBRATE", "FACTORY RESET", "PANIC"};
static void drawSysActions() {
    for (int i = 0; i < 4; i++) {
        int x = 1 + i * 80, y = 174;
        lcd.drawRect(x, y, 78, 38, i == 2 ? dimc(C_RED, 70) : dimc(C_GREEN, 60));
        txt(lcd, SYS_BTN[i], x + 39, y + 19, i == 2 ? C_RED : C_TXT, F0, D_MC);
    }
}

// ------------------------------------------------------------------ full page draw
static void drawPage() {
    lcd.fillRect(0, 18, 320, 196, C_BG);
    drawStrip();
    if (special == SP_PATCH) drawPatch(true);
    else if (special == SP_NAME) drawName(true);
    else if (special == SP_PICK) drawPick(true);
    else if (special == SP_SYS) { drawAllCells(); drawSysActions(); }
    else {
        const Sub& s = subDef();
        switch (s.custom) {
            case CU_HOME: drawHome(true); break;
            case CU_SEQ:  drawSeq(true); break;
            case CU_XY:   drawXY(true); break;
            case CU_KEYS: drawKeys(true); break;
            default:      graphDirty = true; drawGraph(); drawAllCells(); break;
        }
    }
    drawTabs();
    hdrDirty = true;
    needFull = false;
    seqDrawnStep[0] = seqDrawnStep[1] = 255;
}

// ------------------------------------------------------------------ navigation
static void resetQPickup() {
    for (int i = io::POT_Q1; i <= io::POT_Q4; i++) picked[i] = false;
    for (int i = 0; i < 4; i++) ghost[i] = -1;
}
static void gotoTab(uint8_t t) {
    if (special == SP_NONE && t == curTab && TABS[t].n > 1) curSub[t] = (uint8_t)((curSub[t] + 1) % TABS[t].n);
    curTab = t; special = SP_NONE;
    focusRow = 0; selCell = -1;
    resetQPickup();
    needFull = true;
}
static void gotoSpecial(uint8_t sp) {
    special = sp; focusRow = 0; selCell = -1;
    resetQPickup();
    needFull = true;
}
static void selectPart(uint8_t p) {
    ww::curPart = p & 1;
    for (int i = 0; i < io::POT_COUNT; i++) picked[i] = false;
    patchTarget = ww::curPart;
    needFull = true;
}

// ------------------------------------------------------------------ pots
struct PotTarget { uint8_t sc, id; };          // sc 0xFE = seq field, 0xFD = list scroll, 0xFC = xy, 0xFF none
static PotTarget potTarget(uint8_t pot) {
    switch (pot) {
        case io::POT_CUTOFF:  return {SC_CUR, P_CUTOFF};
        case io::POT_RESO:    return {SC_CUR, P_RESO};
        case io::POT_FENV:    return {SC_CUR, P_FENV};
        case io::POT_DRIVE:   return {SC_CUR, P_FDRIVE};
        case io::POT_A:       return {SC_CUR, (uint8_t)(egFilter ? P_FA : P_AA)};
        case io::POT_D:       return {SC_CUR, (uint8_t)(egFilter ? P_FD : P_AD)};
        case io::POT_S:       return {SC_CUR, (uint8_t)(egFilter ? P_FS : P_AS)};
        case io::POT_R:       return {SC_CUR, (uint8_t)(egFilter ? P_FR : P_AR)};
        case io::POT_LFORATE: return {SC_CUR, P_L1RATE};
        case io::POT_LFOAMT:  return {SC_CUR, P_L1DEPTH};
        case io::POT_SPACE:   return {SC_CUR, P_SPACE};
        case io::POT_VOLUME:  return {SC_GLOBAL, G_VOLUME};
        default: break;
    }
    int q = pot - io::POT_Q1;
    if (special == SP_PATCH || special == SP_PICK) return {(uint8_t)(q == 0 ? 0xFD : 0xFF), 0};
    if (special == SP_SYS) { CRef r = SUB_SYS.c[focusRow][q]; return {r.sc, r.id}; }
    if (special != SP_NONE) return {0xFF, 0};
    const Sub& s = subDef();
    switch (s.custom) {
        case CU_HOME: return {SC_CUR, store::macros[q]};
        case CU_SEQ:  return {0xFE, (uint8_t)q};
        case CU_XY:   return {(uint8_t)(q < 2 ? 0xFC : 0xFF), (uint8_t)q};
        case CU_KEYS: return {0xFF, 0};
        default: break;
    }
    if (focusRow >= s.rows) return {0xFF, 0};
    CRef r = s.c[focusRow][q];
    return {r.sc, r.id};
}

static void markEdited() { lastEditMs = millis(); sessionDirty = true; }

static void onPot(uint8_t pot, int16_t pos) {
    PotTarget t = potTarget(pot);
    int16_t prev = potPrev[pot];
    potPrev[pot] = pos;
    if (t.sc == 0xFF) return;
    if (t.sc == 0xFD) {                                     // list scroll
        int n = (special == SP_PICK) ? pickN : WW_PATCH_SLOTS;
        listCur = (int16_t)(pos * (n - 1) / 1000);
        if (listCur < listTop) listTop = listCur;
        if (listCur > listTop + 7) listTop = (int16_t)(listCur - 7);
        if (special == SP_PATCH) drawPatchList(); else drawPick(false);
        return;
    }
    if (t.sc == 0xFE) {                                     // step sequencer fields (direct)
        SeqStep& s = ww::pattern[ww::curPart].st[seqSel];
        switch (t.id) {
            case 0: s.note = pos < 15 ? (uint8_t)STEP_REST : (uint8_t)(24 + (pos - 15) * 72 / 985); break;
            case 1: s.vel  = (uint8_t)(1 + pos * 126 / 1000); break;
            case 2: s.gate = (uint8_t)(5 + pos * 96 / 1000); if (s.gate > STEP_TIE) s.gate = STEP_TIE; break;
            case 3: s.prob = (uint8_t)(pos / 10); break;
        }
        drawSeqStep(seqSel); drawSeqFields();
        markEdited();
        return;
    }
    if (t.sc == 0xFC) {                                     // XY by pots
        uint8_t id = t.id == 0 ? xyX : xyY;
        const ParamDef& d = PART_DEFS[id];
        ww::setParam(SC_CUR, id, (int16_t)(d.minV + (int32_t)pos * (d.maxV - d.minV) / 1000), SRC_POT);
        drawXY(false);
        return;
    }
    uint8_t scope = t.sc == SC_CUR ? ww::curPart : t.sc;
    const ParamDef& d = paramDef(scope, t.id);
    int32_t range = d.maxV - d.minV;
    int16_t want = (int16_t)(d.minV + ((int32_t)pos * range + 500) / 1000);
    int16_t cur = ww::getParam(scope, t.id);
    if (cur != potWrote[pot]) picked[pot] = false;          // something else moved the param
    bool jump = ww::gp[G_TAKEOVER] == 0;
    int qi = pot >= io::POT_Q1 ? pot - io::POT_Q1 : -1;
    if (!jump && !picked[pot]) {
        int curPos = range ? (int)((int32_t)(cur - d.minV) * 1000 / range) : 0;
        bool crossed = (prev <= curPos && pos >= curPos) || (prev >= curPos && pos <= curPos);
        if (abs(pos - curPos) <= 18 || (prev >= 0 && crossed)) picked[pot] = true;
        else {
            if (qi >= 0) { ghost[qi] = pos; cellDirty = 0xFFFF; }
            toastParam(t.sc, t.id, true, curPos > pos ? 1 : -1);
            return;
        }
    }
    if (qi >= 0 && ghost[qi] >= 0) { ghost[qi] = -1; cellDirty = 0xFFFF; }
    ww::setParam(scope, t.id, want, SRC_POT);
    potWrote[pot] = ww::getParam(scope, t.id);
    toastParam(t.sc, t.id, false, 0);
    markEdited();
}

// ------------------------------------------------------------------ patch helpers
static void loadSlot(uint8_t part, int slot) {
    if (slot < 0) slot = WW_PATCH_SLOTS - 1;
    if (slot >= WW_PATCH_SLOTS) slot = 0;
    store::loadPatch(slot, part);
    for (int i = 0; i < io::POT_COUNT; i++) picked[i] = false;
    char b[32]; snprintf(b, sizeof(b), "%c%02d %s", part ? 'B' : 'A', slot + 1, ww::part[part].name);
    toast(b);
    needFull = true;
    markEdited();
}
static void stepPatch(int dir) {
    int s = ww::part[ww::curPart].slot;
    for (int k = 0; k < WW_PATCH_SLOTS; k++) {
        s += dir;
        if (s < 0) s = WW_PATCH_SLOTS - 1;
        if (s >= WW_PATCH_SLOTS) s = 0;
        if (store::slotUsed(s)) { loadSlot(ww::curPart, s); return; }
    }
}
static void quickSave() {
    uint8_t p = ww::curPart;
    if (ww::part[p].slot < 0) { patchTarget = p; listCur = 0; gotoSpecial(SP_PATCH); toast("PICK A SLOT, THEN SAVE AS"); return; }
    bool ok = store::savePatch(ww::part[p].slot, p, ww::part[p].name);
    char b[32]; snprintf(b, sizeof(b), ok ? "SAVED %02d %s" : "SAVE FAILED", ww::part[p].slot + 1, ww::part[p].name);
    toast(b);
    hdrDirty = true;
}

// ------------------------------------------------------------------ buttons
static uint32_t tapTimes[4];
static uint8_t  tapN = 0;
static void tapTempo() {
    uint32_t now = millis();
    if (tapN && now - tapTimes[(tapN - 1) & 3] > 2000) tapN = 0;
    tapTimes[tapN & 3] = now; tapN++;
    if (tapN >= 2) {
        int n = tapN < 4 ? tapN : 4;
        uint32_t first = tapTimes[(tapN - n) & 3];
        float avg = (float)(now - first) / (float)(n - 1);
        int bpm = (int)(60000.0f / avg + 0.5f);
        ww::setParam(SC_GLOBAL, G_BPM, (int16_t)bpm, SRC_UI);
        char b[24]; snprintf(b, sizeof(b), "TAP %d BPM", ww::gp[G_BPM]); toast(b);
    } else toast("TAP...");
}

static void post(uint8_t type, uint8_t part, uint8_t a) { Event e = {type, part, a, 0, SRC_UI}; ww::post(e); }

static void onButton(uint8_t b, uint8_t kind) {
    bool shift = io::held(io::BTN_SHIFT);
    uint8_t p = ww::curPart;
    if (kind == io::IN_RELEASE) {
        if (b == io::BTN_STUTTER) ww::perf[PERF_STUTTER] = false;
        if (b == io::BTN_THROW)   ww::perf[PERF_THROW] = false;
        if (b == io::BTN_HOWL)    ww::perf[PERF_HOWL] = false;
        if (b == io::BTN_FREEZE)  ww::perf[PERF_FREEZE] = false;
        if (b == io::BTN_SHIFT)   hdrDirty = true;
        return;
    }
    if (kind == io::IN_LONG) {
        if (b == io::BTN_HOME && !shift) { patchTarget = p; listCur = ww::part[p].slot < 0 ? 0 : ww::part[p].slot; listTop = listCur > 3 ? listCur - 3 : 0; gotoSpecial(SP_PATCH); }
        return;
    }
    switch (b) {
        case io::BTN_SHIFT: hdrDirty = true; break;
        case io::BTN_PART:
            if (shift) { ww::setParam(SC_GLOBAL, G_KBMODE, (int16_t)((ww::gp[G_KBMODE] + 1) % 3), SRC_UI);
                         char t[24]; snprintf(t, sizeof(t), "KEYBOARD %s", EN_KBMODE[ww::gp[G_KBMODE]]); toast(t); }
            else selectPart(!p);
            break;
        case io::BTN_PAGE:
            if (shift) gotoTab((uint8_t)((curTab + 1) % T_COUNT));
            else if (special != SP_NONE) gotoTab(curTab);
            else { const TabDef& t = TABS[curTab]; if (t.n > 1) { curSub[curTab] = (uint8_t)((curSub[curTab] + 1) % t.n); focusRow = 0; selCell = -1; resetQPickup(); needFull = true; }
                   else gotoTab((uint8_t)((curTab + 1) % T_COUNT)); }
            break;
        case io::BTN_HOME:
            if (shift) quickSave();
            else gotoTab(T_HOME);
            break;
        case io::BTN_PREV: if (shift) loadSlot(p, (ww::part[p].slot < 0 ? 0 : ww::part[p].slot) - 8); else stepPatch(-1); break;
        case io::BTN_NEXT: if (shift) loadSlot(p, (ww::part[p].slot < 0 ? 0 : ww::part[p].slot) + 8); else stepPatch(1); break;
        case io::BTN_OCTDN: case io::BTN_OCTUP: {
            int d = (b == io::BTN_OCTUP) ? 1 : -1;
            char t[24];
            if (shift) { Pattern& pt = ww::pattern[p]; int tr = (int8_t)pt.transpose + d; if (tr < -24) tr = -24; if (tr > 24) tr = 24;
                         pt.transpose = (uint8_t)(int8_t)tr; snprintf(t, sizeof(t), "SEQ TRANSPOSE %+d", tr); }
            else { int o = ww::octShift[p] + d; if (o < -3) o = -3; if (o > 3) o = 3; ww::octShift[p] = (int8_t)o;
                   snprintf(t, sizeof(t), "OCTAVE %+d", o); }
            toast(t);
        } break;
        case io::BTN_PLAY:
            if (shift) { post(EV_SEQ_REC, p, 2); toast("SEQ RECORD"); }
            else post(EV_TRANSPORT, 0, 2);
            break;
        case io::BTN_ARP:
            if (shift) { post(EV_LATCH, p, 2); toast("ARP LATCH"); }
            else { ww::setParam(SC_CUR, P_ARPON, ww::part[p].p[P_ARPON] ? 0 : 1, SRC_UI);
                   toast(ww::part[p].p[P_ARPON] ? "ARP ON" : "ARP OFF"); }
            break;
        case io::BTN_TAP:
            if (shift) { post(EV_SEQ_ON, p, 2); toast("SEQ ON/OFF"); }
            else tapTempo();
            break;
        case io::BTN_EG:
            if (shift) gotoSpecial(SP_SYS);
            else { egFilter = !egFilter;
                   for (int i = io::POT_A; i <= io::POT_R; i++) picked[i] = false;
                   toast(egFilter ? "ADSR POTS > FILTER ENV" : "ADSR POTS > AMP ENV");
                   if (subDef().graph == GR_ENV) graphDirty = true; }
            break;
        case io::BTN_STUTTER: ww::perf[PERF_STUTTER] = true; break;
        case io::BTN_THROW:   ww::perf[PERF_THROW] = true; break;
        case io::BTN_HOWL:    ww::perf[PERF_HOWL] = true; break;
        case io::BTN_FREEZE:
            if (shift) { post(EV_PANIC, 0, 0); for (int i = 0; i < PERF_COUNT; i++) ww::perf[i] = false; toast("PANIC - ALL NOTES OFF"); }
            else ww::perf[PERF_FREEZE] = true;
            break;
    }
    hdrDirty = true;
}

// ------------------------------------------------------------------ touch
static bool     tDown = false;
static int16_t  tx = 0, ty = 0, tx0 = 0, ty0 = 0;
static uint32_t tDownMs = 0, lastTapMs = 0;
static int      lastTapCell = -1;
static bool     tMoved = false, tLongDone = false;
static int16_t  dragStartVal = 0;
static int      envDragNode = -1;
static uint8_t  noTouchCount = 0;

static int cellAt(int x, int y) {
    if (!cellsPage()) return -1;
    const Sub& s = subDef();
    int y0 = rowsY0();
    if (y < y0) return -1;
    int r = (y - y0) / 46, c = x / 80;
    if (r >= s.rows || c > 3) return -1;
    return r * 4 + c;
}

static void setCellParam(int cell, int16_t v) {
    const Sub& s = subDef();
    CRef r = s.c[cell / 4][cell % 4];
    if (r.sc == 0xFF) return;
    ww::setParam(r.sc, r.id, v, SRC_UI);
    toastParam(r.sc, r.id, false, 0);
    markEdited();
}

static void touchDownCells(int x, int y) {
    int cell = cellAt(x, y);
    const Sub& s = subDef();
    if (cell >= 0) {
        CRef r = s.c[cell / 4][cell % 4];
        if (r.sc == 0xFF) return;
        if (focusRow != cell / 4) { focusRow = (int8_t)(cell / 4); resetQPickup(); }
        selCell = (int8_t)cell;
        dragStartVal = ww::getParam(r.sc, r.id);
        cellDirty = 0xFFFF;
        uint32_t now = millis();
        if (cell == lastTapCell && now - lastTapMs < 350) {        // double tap = default
            const ParamDef& d = paramDef(r.sc == SC_CUR ? ww::curPart : r.sc, r.id);
            setCellParam(cell, d.defV);
            lastTapCell = -1;
        } else { lastTapCell = cell; lastTapMs = now; }
        return;
    }
    // graphs
    if (s.graph == GR_ENV && y >= 33 && y < 33 + graphH()) {
        int half = x >= 160 ? 1 : 0;
        if ((half == 1) != egFilter) { egFilter = half == 1; for (int i = io::POT_A; i <= io::POT_R; i++) picked[i] = false; }
        int px[5], py[5]; envPoints(half ? P_FA : P_AA, half * 159 + 6, graphH(), px, py);
        int best = -1, bd = 1 << 30;
        for (int i = 1; i < 5; i++) { int d = (px[i] + 1 - x) * (px[i] + 1 - x) + (py[i] + 33 - y) * (py[i] + 33 - y); if (d < bd) { bd = d; best = i; } }
        envDragNode = (bd < 30 * 30) ? best : -1;
        graphDirty = true;
    }
}

static void touchMoveCells(int x, int y) {
    const Sub& s = subDef();
    if (selCell >= 0 && cellAt(tx0, ty0) == selCell) {
        CRef r = s.c[selCell / 4][selCell % 4];
        const ParamDef& d = paramDef(r.sc == SC_CUR ? ww::curPart : r.sc, r.id);
        if (d.fmt == PF_ENUM) return;
        int dy = ty0 - y;
        if (abs(dy) < 4 && !tMoved) return;
        tMoved = true;
        int32_t range = d.maxV - d.minV;
        int16_t v = clampParam(d, dragStartVal + (int32_t)dy * range / 140);
        if (v != ww::getParam(r.sc, r.id)) { setCellParam(selCell, v); cellDirty |= 1u << selCell; }
        return;
    }
    if (s.graph == GR_FILTER && ty0 >= 33 && ty0 < 33 + graphH()) {
        int16_t cut = (int16_t)(x * 1000 / 318);
        int16_t res = (int16_t)((33 + graphH() - y) * 1000 / graphH());
        ww::setParam(SC_CUR, P_CUTOFF, clampParam(PART_DEFS[P_CUTOFF], cut), SRC_UI);
        ww::setParam(SC_CUR, P_RESO, clampParam(PART_DEFS[P_RESO], res), SRC_UI);
        toastParam(SC_CUR, P_CUTOFF, false, 0);
        markEdited();
        return;
    }
    if (s.graph == GR_ENV && envDragNode > 0) {
        int half = egFilter ? 1 : 0;
        int base = half ? P_FA : P_AA;
        int px[5], py[5]; envPoints(base, half * 159 + 6, graphH(), px, py);
        int lx = x - 1, ly = y - 33;
        int h = graphH(), top = 12, bot = h - 6;
        switch (envDragNode) {
            case 1: ww::setParam(SC_CUR, (uint8_t)base, envSegToVal(lx - px[0]), SRC_UI); break;
            case 2: ww::setParam(SC_CUR, (uint8_t)(base + 1), envSegToVal(lx - px[1]), SRC_UI);
                    ww::setParam(SC_CUR, (uint8_t)(base + 2), clampParam(PART_DEFS[base + 2], (bot - ly) * 1000 / (bot - top)), SRC_UI); break;
            case 3: ww::setParam(SC_CUR, (uint8_t)(base + 2), clampParam(PART_DEFS[base + 2], (bot - ly) * 1000 / (bot - top)), SRC_UI); break;
            case 4: ww::setParam(SC_CUR, (uint8_t)(base + 3), envSegToVal(lx - px[3]), SRC_UI); break;
        }
        markEdited();
    }
}

static void touchUpCells(int x, int y) {
    (void)x; (void)y;
    envDragNode = -1;
    if (selCell < 0 || tMoved) return;
    const Sub& s = subDef();
    CRef r = s.c[selCell / 4][selCell % 4];
    if (r.sc == 0xFF) return;
    const ParamDef& d = paramDef(r.sc == SC_CUR ? ww::curPart : r.sc, r.id);
    if (d.fmt == PF_ENUM && lastTapCell == selCell) {                // tap cycles enums
        int16_t v = ww::getParam(r.sc, r.id) + 1;
        if (v > d.maxV) v = d.minV;
        setCellParam(selCell, v);
    }
}

static void homeTouch(int x, int y, bool down, bool up) {
    if (down && y >= 55 && y < 97) { selectPart(x >= 160 ? 1 : 0); return; }
    if (down && y >= 19 && y < 53) { patchTarget = ww::curPart; listCur = ww::part[patchTarget].slot < 0 ? 0 : ww::part[patchTarget].slot;
                                     listTop = listCur > 3 ? listCur - 3 : 0; gotoSpecial(SP_PATCH); return; }
    if (y >= 166 && y < 210) {
        int q = x / 80;
        if (!down && !up && !tLongDone && millis() - tDownMs > 700 && !tMoved) {   // long press = assign
            tLongDone = true; pickFor = (uint8_t)q; buildPickList(); listCur = 0; listTop = 0; gotoSpecial(SP_PICK);
        }
    }
}

static void seqTouch(int x, int y) {
    uint8_t p = ww::curPart;
    Pattern& pt = ww::pattern[p];
    if (y >= 34 && y < 98) {
        int i = (x / 40) + ((y - 34) / 32) * 8;
        if (i < 0 || i >= WW_SEQ_STEPS) return;
        uint32_t now = millis();
        uint8_t old = seqSel;
        seqSel = (uint8_t)i;
        if (i == lastTapCell + 100 && now - lastTapMs < 350) {      // double tap: toggle rest
            SeqStep& s = pt.st[i];
            if (s.note == STEP_REST) { s.note = (uint8_t)(48 + ww::gp[G_ROOT]); if (s.vel == 0) s.vel = 100; if (s.gate < 5) s.gate = 60; s.prob = 100; }
            else s.note = STEP_REST;
            markEdited();
            lastTapCell = -1;
        } else { lastTapCell = i + 100; lastTapMs = now; }
        drawSeqStep(old); drawSeqStep(i); drawSeqFields(); drawSeqButtons();
        return;
    }
    if (y >= 146 && y < 176) {
        int b = x / 40;
        SeqStep& s = pt.st[seqSel];
        switch (b) {
            case 0: post(EV_SEQ_ON, p, 2); break;
            case 1: post(EV_SEQ_REC, p, 2); break;
            case 2: s.flags ^= SF_ACCENT; break;
            case 3: s.flags ^= SF_SLIDE; break;
            case 4: s.gate = s.gate >= STEP_TIE ? 60 : STEP_TIE; break;
            case 5: s.note = STEP_REST; break;
            case 6: pt.len = (uint8_t)(pt.len % WW_SEQ_STEPS + 1); break;
            case 7: { static const uint8_t divs[5] = {6, 8, 9, 10, 11}; int k = 0; for (int i = 0; i < 5; i++) if (divs[i] == pt.div) k = i;
                      pt.div = divs[(k + 1) % 5]; } break;
        }
        markEdited();
        vTaskDelay(pdMS_TO_TICKS(30));     // let the engine apply SEQ/REC before redraw
        drawSeq(true);
        return;
    }
    if (y >= 180 && y < 210) {
        int b = x / 40;
        char t[24];
        switch (b) {
            case 0: patSlot = (uint8_t)((patSlot + WW_PATTERN_SLOTS - 1) % WW_PATTERN_SLOTS); break;
            case 2: patSlot = (uint8_t)((patSlot + 1) % WW_PATTERN_SLOTS); break;
            case 3: store::loadPattern(patSlot, p); snprintf(t, sizeof(t), "LOADED PATTERN %02d", patSlot + 1); toast(t); break;
            case 4: store::savePattern(patSlot, p); snprintf(t, sizeof(t), "SAVED PATTERN %02d", patSlot + 1); toast(t); break;
            case 5: { int tr = (int8_t)pt.transpose - 1; if (tr >= -24) pt.transpose = (uint8_t)(int8_t)tr; } break;
            case 7: { int tr = (int8_t)pt.transpose + 1; if (tr <= 24) pt.transpose = (uint8_t)(int8_t)tr; } break;
        }
        drawSeqButtons();
        if (b == 3) drawSeq(true);
    }
}

static void xyTouch(int x, int y, bool down, bool up) {
    const int X0 = 2, Y0 = 34, W = 222, H = 178;
    if (down && x >= 228) {
        if (y >= 36 && y < 66)  { pickFor = 10; buildPickList(); listCur = 0; listTop = 0; gotoSpecial(SP_PICK); return; }
        if (y >= 72 && y < 102) { pickFor = 11; buildPickList(); listCur = 0; listTop = 0; gotoSpecial(SP_PICK); return; }
        if (y >= 112 && y < 140) { xySpring = !xySpring; drawXY(true); return; }
        return;
    }
    if (up) {
        if (xyActive && xySpring) {
            ww::setParam(SC_CUR, xyX, xyOrigX, SRC_UI);
            ww::setParam(SC_CUR, xyY, xyOrigY, SRC_UI);
        }
        xyActive = false; xyTrailN = 0;
        drawXY(false);
        return;
    }
    if (x < X0 || x >= X0 + W || y < Y0 || y >= Y0 + H) return;
    if (down) { xyActive = true; xyOrigX = ww::getParam(SC_CUR, xyX); xyOrigY = ww::getParam(SC_CUR, xyY); xyTrailN = 0; }
    if (!xyActive) return;
    const ParamDef& dx = PART_DEFS[xyX];
    const ParamDef& dy = PART_DEFS[xyY];
    ww::setParam(SC_CUR, xyX, (int16_t)(dx.minV + (int32_t)(x - X0) * (dx.maxV - dx.minV) / (W - 1)), SRC_UI);
    ww::setParam(SC_CUR, xyY, (int16_t)(dy.minV + (int32_t)(Y0 + H - 1 - y) * (dy.maxV - dy.minV) / (H - 1)), SRC_UI);
    if (xyTrailN < 12) xyTrailN++;
    for (int i = xyTrailN - 1; i > 0; i--) { xyTrail[i][0] = xyTrail[i - 1][0]; xyTrail[i][1] = xyTrail[i - 1][1]; }
    xyTrail[0][0] = (int16_t)x; xyTrail[0][1] = (int16_t)y;
    drawXY(false);
}

static void keysNoteOff(int i) { if (i >= 0) ww::postNote(PART_KB, (uint8_t)keyNote(i), 0, SRC_UI); }
static void keysTouch(int x, int y, bool down, bool up) {
    if (down && y < 33 && x >= 222) {
        int b = (x - 222) / 33;
        if (b == 0 && keysOct > -3) keysOct--;
        if (b == 1 && keysOct < 3) keysOct++;
        if (b == 2) { keysHold = !keysHold; if (!keysHold) { for (int i = 0; i < 16; i++) if (keysLatched & (1u << i)) keysNoteOff(i); keysLatched = 0; } }
        drawKeys(true);
        return;
    }
    int idx = -1;
    if (y >= 34 && y < 214 && x >= 2 && x < 318) { int col = (x - 2) / 79, row = 3 - (y - 34) / 45; if (col < 4 && row >= 0) idx = row * 4 + col; }
    if (keysHold) {
        if (down && idx >= 0) {
            bool on = keysLatched & (1u << idx);
            if (on) { keysNoteOff(idx); keysLatched &= ~(1u << idx); }
            else { ww::postNote(PART_KB, (uint8_t)keyNote(idx), 100, SRC_UI); keysLatched |= 1u << idx; }
            drawKey(idx);
        }
        return;
    }
    if (up) { int o = keyDown; keyDown = -1; keysNoteOff(o); if (o >= 0) drawKey(o); return; }
    if (idx != keyDown) {
        int o = keyDown;
        keysNoteOff(o);
        keyDown = (int8_t)idx;
        if (idx >= 0) ww::postNote(PART_KB, (uint8_t)keyNote(idx), 100, SRC_UI);
        if (o >= 0) drawKey(o);
        if (idx >= 0) drawKey(idx);
    }
}

static void patchTouch(int x, int y) {
    if (y < 33 && x >= 262) { patchTarget = (uint8_t)((x - 262) / 28 ? 1 : 0); drawPatch(true); return; }
    if (x < 224 && y >= 34 && y < 210) {
        int slot = listTop + (y - 34) / 22;
        if (slot >= WW_PATCH_SLOTS) return;
        listCur = (int16_t)slot;
        if (store::slotUsed(slot)) loadSlot(patchTarget, slot);
        else { drawPatchList(); toast("EMPTY SLOT - SAVE AS TO USE"); }
        return;
    }
    if (x >= 234 && y >= 34 && y < 214) {
        int b = (y - 34) / 30;
        uint8_t p = patchTarget;
        char t[32];
        switch (b) {
            case 0:
                if (ww::part[p].slot >= 0) { store::savePatch(ww::part[p].slot, p, ww::part[p].name); snprintf(t, sizeof(t), "SAVED %02d", ww::part[p].slot + 1); toast(t); }
                else toast("NO SLOT - USE SAVE AS");
                break;
            case 1: store::savePatch(listCur, p, ww::part[p].name); snprintf(t, sizeof(t), "SAVED TO %02d", listCur + 1); toast(t); break;
            case 2: strncpy(nameBuf, ww::part[p].name, 12); nameBuf[12] = 0; nameLen = (uint8_t)strlen(nameBuf); gotoSpecial(SP_NAME); return;
            case 3: ww::initPart(p); toast("INIT PATCH"); break;
            case 4: ww::loadPart(1, ww::part[0].p, NUM_PART_PARAMS, ww::part[0].name, -1); toast("COPIED A > B"); break;
            case 5: { ui::Req r = {RQ_SAVE_SESSION, 0, 0, {0}}; request(r); } break;
        }
        drawPatch(false);
        hdrDirty = true;
    }
}

static void nameTouch(int x, int y) {
    if (y >= 36 && y < 64) {
        if (x >= 270) {                                     // OK -> rename + save to its slot
            uint8_t p = patchTarget;
            strncpy(ww::part[p].name, nameBuf[0] ? nameBuf : "NAMELESS", 12); ww::part[p].name[12] = 0;
            if (ww::part[p].slot >= 0) store::savePatch(ww::part[p].slot, p, ww::part[p].name);
            gotoSpecial(SP_PATCH); return;
        }
        if (x >= 220) { gotoSpecial(SP_PATCH); return; }
    }
    if (y >= 70 && y < 190) {
        int r = (y - 70) / 30, c = x / 32;
        if (r > 3 || c > 9) return;
        char k = KB_ROWS[r][c];
        if (k == '<') { if (nameLen) nameBuf[--nameLen] = 0; }
        else if (nameLen < 12) { nameBuf[nameLen++] = (k == '_') ? ' ' : k; nameBuf[nameLen] = 0; }
        drawName(false);
    }
}

static void pickTouch(int x, int y) {
    (void)x;
    if (y < 34 || y >= 210) return;
    int i = listTop + (y - 34) / 22;
    if (i >= pickN) return;
    uint8_t id = pickList[i];
    if (pickFor < 4) { store::macros[pickFor] = id; store::saveSettings(); gotoTab(T_HOME); }
    else { if (pickFor == 10) xyX = id; else xyY = id; curTab = T_PLAY; curSub[T_PLAY] = 0; special = SP_NONE; needFull = true; }
}

static void sysTouch(int x, int y) {
    if (y >= 174 && y < 212) {
        int b = x / 80;
        uint32_t now = millis();
        switch (b) {
            case 0: { ui::Req r = {RQ_SAVE_SESSION, 0, 0, {0}}; request(r); } break;
            case 1: calibrateTouch(true); needFull = true; break;
            case 2: if (now < confirmUntil) { toast("FACTORY RESET..."); store::factoryReset(); store::loadPatch(WW_BOOT_SLOT_A, 0); store::loadPatch(WW_BOOT_SLOT_B, 1); toast("FACTORY BANK RESTORED"); needFull = true; confirmUntil = 0; }
                    else { confirmUntil = now + 2500; toast("TAP AGAIN TO WIPE ALL PATCHES"); } break;
            case 3: post(EV_PANIC, 0, 0); toast("PANIC"); break;
        }
    }
}

static void handleTouch() {
    uint16_t x = 0, y = 0;
    bool t = lcd.getTouch(&x, &y) > 0;
    if (t) noTouchCount = 0;
    else if (tDown && ++noTouchCount < 3) t = true, x = (uint16_t)tx, y = (uint16_t)ty;    // ride out resistive dropouts
    uint32_t now = millis();
    if (t && !tDown) {
        tDown = true; tMoved = false; tLongDone = false;
        tx0 = tx = (int16_t)x; ty0 = ty = (int16_t)y; tDownMs = now;
        if (y >= 214) { gotoTab((uint8_t)(x / 40 < T_COUNT ? x / 40 : T_COUNT - 1)); return; }
        if (y < 18) { if (x < 20) selectPart(!ww::curPart); else { patchTarget = ww::curPart; listCur = ww::part[patchTarget].slot < 0 ? 0 : ww::part[patchTarget].slot; listTop = listCur > 3 ? listCur - 3 : 0; gotoSpecial(SP_PATCH); } return; }
        if (y < 33 && special == SP_NONE) {                 // strip: sub-page buttons
            const TabDef& tb = TABS[curTab];
            if (tb.n > 1 && x > 160) {
                int xx = 318;
                for (int i = tb.n - 1; i >= 0; i--) { int w = (int)strlen(tb.subs[i].name) * 6 + 8; xx -= w;
                    if (x >= xx && x < xx + w) { curSub[curTab] = (uint8_t)i; focusRow = 0; selCell = -1; resetQPickup(); needFull = true; return; } xx -= 2; }
            }
        }
        if (special == SP_PATCH) { patchTouch(x, y); return; }
        if (special == SP_NAME)  { nameTouch(x, y); return; }
        if (special == SP_PICK)  { pickTouch(x, y); return; }
        if (special == SP_SYS)   { if (y >= 174) { sysTouch(x, y); return; } touchDownCells(x, y); return; }
        switch (subDef().custom) {
            case CU_HOME: homeTouch(x, y, true, false); break;
            case CU_SEQ:  seqTouch(x, y); break;
            case CU_XY:   xyTouch(x, y, true, false); break;
            case CU_KEYS: keysTouch(x, y, true, false); break;
            default:      touchDownCells(x, y); break;
        }
        return;
    }
    if (t && tDown) {
        if (abs((int)x - tx) + abs((int)y - ty) < 2 && subDef().custom != CU_HOME) return;
        tx = (int16_t)x; ty = (int16_t)y;
        if (abs(tx - tx0) + abs(ty - ty0) > 6) tMoved = true;
        if (special == SP_NONE) {
            switch (subDef().custom) {
                case CU_HOME: homeTouch(x, y, false, false); break;
                case CU_XY:   xyTouch(x, y, false, false); break;
                case CU_KEYS: keysTouch(x, y, false, false); break;
                case CU_NONE: touchMoveCells(x, y); break;
                default: break;
            }
        } else if (special == SP_SYS) touchMoveCells(x, y);
        else if ((special == SP_PATCH || special == SP_PICK) && abs(ty - ty0) > 12) {     // drag scroll
            int n = special == SP_PICK ? pickN : WW_PATCH_SLOTS;
            int top = listTop - (ty - ty0) / 22;
            if (top < 0) top = 0;
            if (top > n - 8) top = n - 8 < 0 ? 0 : n - 8;
            if (top != listTop) { listTop = (int16_t)top; ty0 = ty; if (special == SP_PATCH) drawPatchList(); else drawPick(false); }
        }
        return;
    }
    if (!t && tDown) {
        tDown = false;
        if (special == SP_NONE) {
            switch (subDef().custom) {
                case CU_XY:   xyTouch(tx, ty, false, true); break;
                case CU_KEYS: keysTouch(tx, ty, false, true); break;
                case CU_NONE: touchUpCells(tx, ty); break;
                default: break;
            }
        } else if (special == SP_SYS) touchUpCells(tx, ty);
    }
}

// ------------------------------------------------------------------ dirty params -> redraw marks
static void onDirty(uint8_t scope, uint8_t id, void*) {
    if (scope == SC_GLOBAL && id == G_BRIGHT) { uint8_t b = (uint8_t)(ww::gp[G_BRIGHT] * 255 / 100); if (b != lastBright) { lastBright = b; lcd.setBrightness(b); } }
    if (scope != SC_GLOBAL && scope != ww::curPart) { if (special == SP_NONE && subDef().custom == CU_HOME) hdrDirty = true; return; }
    hdrDirty = true;
    if (special == SP_PATCH || special == SP_NAME || special == SP_PICK) return;
    if (special == SP_NONE && subDef().custom == CU_HOME) {
        for (int i = 0; i < 4; i++) if (scope != SC_GLOBAL && store::macros[i] == id) cellDirty |= 1u << i;
        return;
    }
    if (special == SP_NONE && subDef().custom == CU_XY) { if (scope != SC_GLOBAL && (id == xyX || id == xyY) && !xyActive) graphDirty = true; return; }
    if (special == SP_NONE && subDef().custom == CU_KEYS) { if (scope == SC_GLOBAL && (id == G_SCALE || id == G_ROOT)) needFull = true; return; }
    if (!cellsPage()) return;
    const Sub& s = subDef();
    for (int r = 0; r < s.rows; r++)
        for (int c = 0; c < 4; c++) {
            CRef ref = s.c[r][c];
            bool g = ref.sc == SC_GLOBAL;
            if (ref.sc == 0xFF) continue;
            if ((g && scope == SC_GLOBAL && ref.id == id) || (!g && scope != SC_GLOBAL && ref.id == id)) cellDirty |= 1u << (r * 4 + c);
        }
    if (scope != SC_GLOBAL) graphDirty = true;
}

// ------------------------------------------------------------------ requests from other tasks
void request(const Req& r) { if (reqQ) xQueueSend(reqQ, &r, 0); }
static void handleRequests() {
    Req r;
    while (reqQ && xQueueReceive(reqQ, &r, 0) == pdTRUE) {
        switch (r.type) {
            case RQ_LOAD: if (r.slot >= 0 && r.slot < WW_PATCH_SLOTS) loadSlot(r.part & 1, r.slot); break;
            case RQ_SAVE: if (r.slot >= 0 && r.slot < WW_PATCH_SLOTS) {
                store::savePatch(r.slot, r.part & 1, r.name[0] ? r.name : ww::part[r.part & 1].name);
                char t[32]; snprintf(t, sizeof(t), "SAVED %02d (APP)", r.slot + 1); toast(t); needFull = true; } break;
            case RQ_SELECT_PART: selectPart(r.part); break;
            case RQ_LOAD_PATTERN: store::loadPattern(r.slot, r.part & 1); break;
            case RQ_SAVE_PATTERN: store::savePattern(r.slot, r.part & 1); break;
            case RQ_SAVE_SESSION: toast(store::saveSession() ? "SESSION SAVED" : "SESSION SAVE FAILED"); sessionDirty = false; break;
        }
    }
}

// =====================================================================================
//  BOOT: display, skull splash, 84 boot card, touch calibration
// =====================================================================================
static uint32_t splashPal[16];
static void splashRow(int y, int xoff, int palShift) {
    const uint8_t* src = WW_SPLASH + y * 160;
    rowS.fillSprite(0x000000u);
    for (int x = 0; x < 320; x++) {
        uint8_t b = src[x >> 1];
        uint8_t idx = (x & 1) ? (b & 15) : (b >> 4);
        if (palShift && idx > 1) idx = (uint8_t)(((idx + palShift) & 15) | 1);
        int dx = x + xoff;
        if (dx >= 0 && dx < 320) rowS.drawPixel(dx, 0, splashPal[idx]);
    }
    rowS.pushSprite(0, y);
}

bool beginDisplay() {
    if (!lcd.init()) return false;
    lcd.setRotation(1);
    lcd.setBrightness(0);
    lcd.fillScreen(C_BG);
    bool ps = psramFound();
    hdr.setColorDepth(16); hdr.createSprite(320, 18);
    cel.setColorDepth(16); cel.createSprite(78, 44);
    gfx.setColorDepth(ps ? 16 : 8); gfx.setPsram(ps); gfx.createSprite(318, 88);
    rowS.setColorDepth(16); rowS.createSprite(320, 1);
    box.setColorDepth(16);  box.createSprite(156, 42);
    stp.setColorDepth(16);  stp.createSprite(39, 30);
    if (ps) { xyS.setColorDepth(16); xyS.setPsram(true); xySpr = xyS.createSprite(222, 178) != nullptr; }
    reqQ = xQueueCreate(8, sizeof(Req));
    for (int i = 0; i < 16; i++) {
        uint16_t c = WW_SPLASH_PAL[i];
        uint32_t r = ((c >> 11) & 31) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
        splashPal[i] = (r << 16) | (g << 8) | b;
    }
    return true;
}

void splashSkull() {
    uint8_t bright = (uint8_t)(GLOBAL_DEFS[G_BRIGHT].defV * 255 / 100);
    lcd.fillScreen(0x000000u);
    for (int y = 0; y < 240; y++) {                     // CRT scan reveal + backlight fade-in
        splashRow(y, 0, 0);
        if (y < 239) lcd.drawFastHLine(0, y + 1, 320, 0xFFFFFFu);
        lcd.setBrightness((uint8_t)(bright * y / 239));
        if ((y & 7) == 0) delay(1);
    }
    lcd.setBrightness(bright);
    delay(500);
    uint32_t seed = (uint32_t)esp_random();
    for (int f = 0; f < 10; f++) {                      // VHS / glitch bursts
        int bands[3][2];
        for (int b = 0; b < 3; b++) {
            seed = seed * 1664525u + 1013904223u;
            bands[b][0] = (int)(seed >> 24) * 240 / 256;
            bands[b][1] = 3 + (int)((seed >> 8) & 15);
            int off = (int)((seed >> 16) & 31) - 16;
            int ps = (f & 1) ? 5 : 0;
            for (int y = bands[b][0]; y < bands[b][0] + bands[b][1] && y < 240; y++) splashRow(y, off, ps);
        }
        delay(45 + (f & 3) * 20);
        for (int b = 0; b < 3; b++)
            for (int y = bands[b][0]; y < bands[b][0] + bands[b][1] && y < 240; y++) splashRow(y, 0, 0);
        delay(30);
    }
    // ZOMBI SS badge + katakana over the black sky
    lcd.drawBitmap(6, 6, WW_KANA_WEREWOLF, WW_KANA_WEREWOLF_W, WW_KANA_WEREWOLF_H, C_PINK);
    lcd.fillRect(250, 220, 66, 16, C_BG);
    lcd.drawRect(250, 220, 66, 16, C_CYAN);
    txt(lcd, "ZOMBI SS", 283, 228, C_CYAN, F0, D_MC);
    delay(1100);
}

static int bootLine = 0;
void bootCardBegin() {
    lcd.fillScreen(C_BG);
    for (int y = 0; y < 240; y += 2) lcd.drawFastHLine(0, y, 320, 0x0A0612u);     // CRT scanlines
    neonRect(lcd, 6, 6, 308, 228, C_PINK, true);
    txt(lcd, "> ZOMBI SS // WEREWOLF OS v1.0", 14, 13, C_PINK, F0, D_TL);
    lcd.drawBitmap(306 - WW_KANA_ZOMBISS_W, 11, WW_KANA_ZOMBISS, WW_KANA_ZOMBISS_W, WW_KANA_ZOMBISS_H, C_DIM);
    txt(lcd, "THE", 20, 30, C_CYAN, F2, D_TL);
    txt(lcd, "YOU HUNT THE NIGHT. IT HUNTS YOU.", 306, 34, C_RED, F0, D_TR);
    // wordmark (4-bit indexed, 0 = transparent)
    int wx = (320 - WW_WORD_W) / 2, wy = 48;
    uint32_t wpal[16];
    for (int i = 0; i < 16; i++) { uint16_t c = WW_WORD_PAL[i]; wpal[i] = (((c >> 11) & 31) * 255 / 31) << 16 | (((c >> 5) & 63) * 255 / 63) << 8 | ((c & 31) * 255 / 31); }
    for (int y = 0; y < WW_WORD_H; y++) {
        rowS.fillSprite(C_BG);
        for (int x = 0; x < WW_WORD_W; x++) {
            uint8_t b = WW_WORD[y * (WW_WORD_W / 2) + (x >> 1)];
            uint8_t idx = (x & 1) ? (b & 15) : (b >> 4);
            if (idx) rowS.drawPixel(wx + x, 0, wpal[idx]);
        }
        rowS.pushSprite(0, wy + y);
    }
    lcd.drawBitmap(wx + 2, wy + WW_WORD_H + 6, WW_KANA_WEREWOLF, WW_KANA_WEREWOLF_W, WW_KANA_WEREWOLF_H, C_CYAN);
    txt(lcd, "POLYPHONIC PERFORMANCE SYNTH", 302, wy + WW_WORD_H + 10, C_DIM, F0, D_TR);
    bootLine = 0;
    lcd.drawRect(14, 214, 230, 12, C_CYAN);
    txt(lcd, "SUMMONING...", 250, 216, C_CYAN, F0, D_TL);
}

void bootStep(const char* label, const char* result, bool ok, int pct) {
    int y = 122 + bootLine * 8;
    if (bootLine < 9) {
        char b[48];
        snprintf(b, sizeof(b), "> %-18s", label);
        int len = (int)strlen(b);
        for (int i = len; i < 30; i++) b[i] = '.';
        b[30] = 0;
        txt(lcd, b, 14, y, C_DIM, F0, D_TL);
        txt(lcd, result, 200, y, ok ? C_GREEN : C_RED, F0, D_TL);
        bootLine++;
    }
    if (pct > 100) pct = 100;
    lcd.fillRect(16, 216, 226 * pct / 100, 8, C_CYAN);
    for (int x = 16; x < 16 + 226 * pct / 100; x += 6) lcd.drawFastVLine(x, 216, 8, C_BG);
}

void bootCardEnd() {
    bootStep("MOON PHASE", "FULL", true, 100);
    for (int i = 0; i < 3; i++) { txt(lcd, "> WELCOME TO THE PACK_", 14, 199, i & 1 ? C_BG : C_PINK, F0, D_TL); delay(180); }
    txt(lcd, "> WELCOME TO THE PACK_", 14, 199, C_PINK, F0, D_TL);
    delay(350);
}

void calibrateTouch(bool force) {
    if (store::touchCalValid && !force) return;
    lcd.fillScreen(C_BG);
    txt(lcd, "> TOUCH CALIBRATION", 160, 100, C_PINK, F2, D_MC);
    txt(lcd, "TAP EACH ARROW TIP (A STYLUS HELPS)", 160, 124, C_DIM, F0, D_MC);
    lcd.calibrateTouch(store::touchCal, C_PINK, C_BG, 15);
    store::touchCalValid = true;
    store::saveSettings();
    lcd.setTouchCalibrate(store::touchCal);
    lcd.fillScreen(C_BG);
}

// =====================================================================================
//  UI TASK
// =====================================================================================
void begin() {
    if (store::touchCalValid) lcd.setTouchCalibrate(store::touchCal);
    for (int i = 0; i < T_COUNT; i++) curSub[i] = 0;
    for (int i = 0; i < io::POT_COUNT; i++) { picked[i] = false; potPrev[i] = io::potPos((uint8_t)i); potWrote[i] = -32768; }
    lastBright = (uint8_t)(ww::gp[G_BRIGHT] * 255 / 100);
    lcd.setBrightness(lastBright);
    needFull = true;
}

static uint32_t lastHdr = 0, lastAnim = 0, lastFx = 0, lastStep = 0;
static void step() {
    {
        uint32_t now = millis();
        handleRequests();
        io::InEv e;
        int guard = 0;
        while (guard++ < 24 && io::poll(e)) {
            if (e.kind == io::IN_POT) onPot(e.idx, e.val);
            else onButton(e.idx, e.kind);
        }
        handleTouch();
        ww::forEachDirty(ww::DIRTY_UI, onDirty, nullptr);
        if (now - lastFx >= 25) { lastFx = now; ww::fxService(false); }

        if (needFull) drawPage();
        else {
            if (cellsPage()) {
                if (graphDirty && (now - lastAnim) >= 30) { drawGraph(); lastAnim = now; }
                if (cellDirty) {
                    const Sub& s = subDef();
                    for (int r = 0; r < s.rows; r++) for (int c = 0; c < 4; c++) if (cellDirty & (1u << (r * 4 + c))) drawParamCell(r, c);
                    cellDirty = 0;
                }
                if (subDef().graph == GR_VOICES || subDef().graph == GR_ARP) { if (now - lastAnim >= 60) { graphDirty = true; } }
            } else if (special == SP_NONE) {
                const Sub& s = subDef();
                if (s.custom == CU_HOME) {
                    if (now - lastAnim >= 40) { lastAnim = now; homeScope(); homePartBox(0); homePartBox(1); }
                    if (cellDirty) { homeMacros(); cellDirty = 0; }
                    if (hdrDirty && (now - lastStep) > 200) { lastStep = now; homeName(); }
                } else if (s.custom == CU_SEQ) {
                    const ww::Telemetry& t = ww::telem();
                    uint8_t p = ww::curPart;
                    uint8_t st = (t.playing && t.seqOn[p]) ? t.seqStep[p] : 255;
                    if (st != seqDrawnStep[p]) {
                        uint8_t old = seqDrawnStep[p];
                        seqDrawnStep[p] = st;
                        if (old < WW_SEQ_STEPS) drawSeqStep(old);
                        if (st < WW_SEQ_STEPS) drawSeqStep(st);
                    }
                    if (t.recording && now - lastAnim > 150) { lastAnim = now; drawSeqStep(t.recStep % WW_SEQ_STEPS); }
                } else if (s.custom == CU_XY) {
                    if (graphDirty) { drawXY(false); graphDirty = false; }
                }
            }
        }
        if (hdrDirty || now - lastHdr >= 150 || (toastUntil && now > toastUntil && now - toastUntil < 200)) {
            drawHeader(); hdrDirty = false; lastHdr = now;
        }
        // keys page: scale/root changed elsewhere
        if (special == SP_NONE && subDef().custom == CU_KEYS && (lastScale != ww::gp[G_SCALE] || lastRoot != ww::gp[G_ROOT])) {
            lastScale = (uint8_t)ww::gp[G_SCALE]; lastRoot = (uint8_t)ww::gp[G_ROOT]; drawKeys(true);
        }
        // session autosave: only when nothing is sounding (the flash write then can't be heard)
        if (sessionDirty && now - lastEditMs > 10000) {
            const ww::Telemetry& t = ww::telem();
            bool silent = !t.playing && t.peakL < 0.0005f && t.peakR < 0.0005f;
            for (int v = 0; v < WW_VOICES; v++) if (t.voiceLvl[v] > 0.0f) silent = false;
            if (silent) { store::saveSession(); sessionDirty = false; }
        }
    }
}

void task(void*) {
    for (;;) {
        step();
        vTaskDelay(pdMS_TO_TICKS(8));
    }
}

#ifdef WW_UI_PREVIEW
// host-side screenshot hooks (extras/werewolf_hosttest/preview)
void previewSet(uint8_t tab, uint8_t sub, uint8_t sp, int8_t row, int8_t sel) {
    curTab = tab; curSub[tab] = sub; special = sp; focusRow = row; selCell = sel; needFull = true;
    if (sp == SP_PICK) { pickFor = 0; buildPickList(); }
}
void previewStep() { step(); }
void previewGhost(int q, int16_t pos) { ghost[q] = pos; cellDirty = 0xFFFF; }
void previewToast(const char* t) { toast(t); }
#endif

} // namespace ui
