// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_params.h : the parameter table
//  ONE table drives everything: engine, UI cells, pots, MIDI CC, BLE app, patch files.
//  Add a parameter here and it shows up everywhere (UI page lists are in ww_ui.cpp).
// =====================================================================================
#pragma once
#include <stdint.h>

enum ParamFmt : uint8_t {
    PF_NUM = 0,   // plain integer
    PF_PCT,       // 0..1000 -> 0..100 %
    PF_BIP,       // -1000..1000 -> -100..+100
    PF_CUT,       // 0..1000 -> 20 Hz..20 kHz
    PF_TIME,      // 0..1000 -> 1 ms..10 s
    PF_GLIDE,     // 0..1000 -> 0..2 s
    PF_SEMI,      // semitones, signed
    PF_CENT,      // cents, signed
    PF_ENUM,      // index into names[]
    PF_LFOHZ,     // 0..1000 -> 0.05..40 Hz
    PF_MODHZ,     // 0..1000 -> 0.05..10 Hz (chorus/flanger/phaser)
    PF_DLYMS,     // 0..1000 -> 20..1500 ms
    PF_DB,        // integer dB
    PF_BPM,       // integer BPM
    PF_NOTE,      // MIDI note name
    PF_DECAY,     // 0..1000 -> 0.3..20 s
    PF_PREMS,     // 0..1000 -> 0..120 ms
    PF_BEND,      // +-semis
    PF_CH,        // MIDI channel
};

struct ParamDef {
    const char*        name;      // long name, shown in popups / app
    const char*        label;     // <= 7 chars, shown in cells
    int16_t            minV, maxV, defV;
    uint8_t            fmt;
    uint8_t            cc;        // MIDI CC number (0 = none)
    const char* const* names;     // PF_ENUM labels
};

// ---------------------------------------------------------------- enum label lists
extern const char* const EN_MODE[];     // POLY MONO LEGATO
extern const char* const EN_WAVE[];     // SAW SQR TRI SINE
extern const char* const EN_FILT[];     // LADDER MS-20 LP12 BP12 HP12
extern const char* const EN_DEST[];     // PITCH CUTOFF PW AMP PAN OSC2 RESO
extern const char* const EN_LWAVE[];    // SINE TRI SAW SQR S&H RAND
extern const char* const EN_SYNC[];     // FREE + divisions
extern const char* const EN_DIV[];      // divisions
extern const char* const EN_ONOFF[];
extern const char* const EN_KEYSYNC[];
extern const char* const EN_PMSRC[];
extern const char* const EN_PMDST[];
extern const char* const EN_CTRLDST[];  // L1 AMT, L2 AMT, CUTOFF, RESO, DRIVE
extern const char* const EN_CHORD[];
extern const char* const EN_COLOR[];    // OFF DRIVE FUZZ CRUSH
extern const char* const EN_MODFX[];    // OFF CHORUS FLANGE PHASER
extern const char* const EN_ARPMODE[];
extern const char* const EN_KBMODE[];
extern const char* const EN_CLOCK[];
extern const char* const EN_SAT[];
extern const char* const EN_TAKEOVER[];
extern const char* const EN_VELCRV[];
extern const char* const EN_SCALE[];
extern const char* const EN_ROOT[];

#define WW_NUM_DIVS 12
extern const uint16_t DIV_TICKS[WW_NUM_DIVS];   // at 96 PPQN

enum CtrlDest : uint8_t { CD_L1AMT = 0, CD_L2AMT, CD_CUTOFF, CD_RESO, CD_DRIVE, CD_COUNT };
enum ArpMode  : uint8_t { AM_UP = 0, AM_DOWN, AM_UPDN, AM_RAND, AM_ORDER, AM_CHORD, AM_COUNT };
enum KbMode   : uint8_t { KB_FOLLOW = 0, KB_LAYER, KB_SPLIT };
enum VoiceMode: uint8_t { VM_POLY = 0, VM_MONO, VM_LEGATO };
enum ColorFx  : uint8_t { CF_OFF = 0, CF_DRIVE, CF_FUZZ, CF_CRUSH };
enum ModFx    : uint8_t { MF_OFF = 0, MF_CHORUS, MF_FLANGER, MF_PHASER };

// ---------------------------------------------------------------- PART parameters
//    id            long name          label     min   max   def   fmt       cc  names
#define WW_PART_PARAMS(X) \
    X(P_MODE,     "VOICE MODE",      "MODE",      0,    2,    0, PF_ENUM,    0, EN_MODE)    \
    X(P_UNISON,   "UNISON",          "UNISON",    1,    4,    1, PF_NUM,     0, nullptr)    \
    X(P_UDETUNE,  "UNISON DETUNE",   "U.DETUN",   0, 1000,  250, PF_PCT,    94, nullptr)    \
    X(P_USPREAD,  "UNISON SPREAD",   "U.SPRD",    0, 1000,  700, PF_PCT,     0, nullptr)    \
    X(P_GLIDE,    "GLIDE",           "GLIDE",     0, 1000,    0, PF_GLIDE,   5, nullptr)    \
    X(P_BEND,     "BEND RANGE",      "BEND",      0,   24,    2, PF_BEND,    0, nullptr)    \
    X(P_DRIFT,    "ANALOG DRIFT",    "DRIFT",     0, 1000,  300, PF_PCT,     0, nullptr)    \
    X(P_OCTAVE,   "OCTAVE",          "OCTAVE",   -3,    3,    0, PF_NUM,     0, nullptr)    \
    X(P_VELAMP,   "VELO > AMP",      "VEL>AMP",   0, 1000,  500, PF_PCT,     0, nullptr)    \
    X(P_LEVEL,    "PART LEVEL",      "LEVEL",     0, 1000,  800, PF_PCT,     7, nullptr)    \
    X(P_PAN,      "PART PAN",        "PAN",   -1000, 1000,    0, PF_BIP,    10, nullptr)    \
    X(P_CHORD,    "CHORD MEMORY",    "CHORD",     0,   12,    0, PF_ENUM,    0, EN_CHORD)   \
    X(P_O1WAVE,   "OSC1 WAVE",       "O1 WAVE",   0,    3,    0, PF_ENUM,    0, EN_WAVE)    \
    X(P_O1PW,     "OSC1 PULSE WIDTH","O1 PW",    50,  950,  500, PF_PCT,    14, nullptr)    \
    X(P_O1LVL,    "OSC1 LEVEL",      "O1 LVL",    0, 1000,  800, PF_PCT,    15, nullptr)    \
    X(P_O2WAVE,   "OSC2 WAVE",       "O2 WAVE",   0,    3,    0, PF_ENUM,    0, EN_WAVE)    \
    X(P_O2SEMI,   "OSC2 COARSE",     "O2 SEMI", -24,   24,    0, PF_SEMI,    0, nullptr)    \
    X(P_O2FINE,   "OSC2 FINE",       "O2 FINE",-100,  100,    7, PF_CENT,   16, nullptr)    \
    X(P_O2LVL,    "OSC2 LEVEL",      "O2 LVL",    0, 1000,  600, PF_PCT,    17, nullptr)    \
    X(P_SUBLVL,   "SUB OSC LEVEL",   "SUB",       0, 1000,    0, PF_PCT,    18, nullptr)    \
    X(P_NOISE,    "NOISE LEVEL",     "NOISE",     0, 1000,    0, PF_PCT,    19, nullptr)    \
    X(P_PMSRC,    "POLY MOD SOURCE", "PM SRC",    0,    1,    0, PF_ENUM,    0, EN_PMSRC)   \
    X(P_PMDST,    "POLY MOD DEST",   "PM DST",    0,    2,    2, PF_ENUM,    0, EN_PMDST)   \
    X(P_PMAMT,    "POLY MOD AMOUNT", "PM AMT", -1000, 1000,   0, PF_BIP,    20, nullptr)    \
    X(P_FTYPE,    "FILTER TYPE",     "FILTER",    0,    4,    0, PF_ENUM,    0, EN_FILT)    \
    X(P_CUTOFF,   "CUTOFF",          "CUTOFF",    0, 1000,  620, PF_CUT,    74, nullptr)    \
    X(P_RESO,     "RESONANCE",       "RESO",      0, 1000,  220, PF_PCT,    71, nullptr)    \
    X(P_FDRIVE,   "FILTER DRIVE",    "DRIVE",     0, 1000,  150, PF_PCT,    21, nullptr)    \
    X(P_FENV,     "FILTER ENV AMT",  "F.ENV",  -1000, 1000, 350, PF_BIP,    22, nullptr)    \
    X(P_FKEY,     "KEY TRACK",       "KEYTRK",    0, 1000,  500, PF_PCT,    23, nullptr)    \
    X(P_FVEL,     "VELO > FILTER",   "VEL>FLT",   0, 1000,  300, PF_PCT,    24, nullptr)    \
    X(P_FA,       "FILTER ATTACK",   "F.ATK",     0, 1000,   10, PF_TIME,   25, nullptr)    \
    X(P_FD,       "FILTER DECAY",    "F.DEC",     0, 1000,  380, PF_TIME,   26, nullptr)    \
    X(P_FS,       "FILTER SUSTAIN",  "F.SUS",     0, 1000,  250, PF_PCT,    27, nullptr)    \
    X(P_FR,       "FILTER RELEASE",  "F.REL",     0, 1000,  400, PF_TIME,   28, nullptr)    \
    X(P_AA,       "AMP ATTACK",      "ATTACK",    0, 1000,    5, PF_TIME,   73, nullptr)    \
    X(P_AD,       "AMP DECAY",       "DECAY",     0, 1000,  350, PF_TIME,   75, nullptr)    \
    X(P_AS,       "AMP SUSTAIN",     "SUSTAIN",   0, 1000,  800, PF_PCT,    79, nullptr)    \
    X(P_AR,       "AMP RELEASE",     "RELEASE",   0, 1000,  380, PF_TIME,   72, nullptr)    \
    X(P_L1WAVE,   "LFO1 WAVE",       "L1 WAVE",   0,    5,    0, PF_ENUM,    0, EN_LWAVE)   \
    X(P_L1RATE,   "LFO1 RATE",       "L1 RATE",   0, 1000,  700, PF_LFOHZ,  76, nullptr)    \
    X(P_L1SYNC,   "LFO1 SYNC",       "L1 SYNC",   0,   12,    0, PF_ENUM,    0, EN_SYNC)    \
    X(P_L1DEPTH,  "LFO1 DEPTH",      "L1 AMT",    0, 1000,    0, PF_PCT,    77, nullptr)    \
    X(P_L1DEST,   "LFO1 DEST",       "L1 DEST",   0,    6,    0, PF_ENUM,    0, EN_DEST)    \
    X(P_L1KEY,    "LFO1 KEY SYNC",   "L1 KEY",    0,    1,    0, PF_ENUM,    0, EN_KEYSYNC) \
    X(P_L1DELAY,  "LFO1 FADE IN",    "L1 FADE",   0, 1000,    0, PF_TIME,   78, nullptr)    \
    X(P_L2WAVE,   "LFO2 WAVE",       "L2 WAVE",   0,    5,    1, PF_ENUM,    0, EN_LWAVE)   \
    X(P_L2RATE,   "LFO2 RATE",       "L2 RATE",   0, 1000,  300, PF_LFOHZ,  29, nullptr)    \
    X(P_L2SYNC,   "LFO2 SYNC",       "L2 SYNC",   0,   12,    0, PF_ENUM,    0, EN_SYNC)    \
    X(P_L2DEPTH,  "LFO2 DEPTH",      "L2 AMT",    0, 1000,    0, PF_PCT,    30, nullptr)    \
    X(P_L2DEST,   "LFO2 DEST",       "L2 DEST",   0,    6,    1, PF_ENUM,    0, EN_DEST)    \
    X(P_MWDEST,   "MOD WHEEL DEST",  "MW DEST",   0,    4,    0, PF_ENUM,    0, EN_CTRLDST) \
    X(P_MWAMT,    "MOD WHEEL AMT",   "MW AMT", -1000, 1000, 250, PF_BIP,     0, nullptr)    \
    X(P_ATDEST,   "AFTERTOUCH DEST", "AT DEST",   0,    4,    2, PF_ENUM,    0, EN_CTRLDST) \
    X(P_ATAMT,    "AFTERTOUCH AMT",  "AT AMT", -1000, 1000, 300, PF_BIP,     0, nullptr)    \
    X(P_COLOR,    "COLOR FX",        "COLOR",     0,    3,    0, PF_ENUM,    0, EN_COLOR)   \
    X(P_COLAMT,   "COLOR AMOUNT",    "COL AMT",   0, 1000,  400, PF_PCT,    85, nullptr)    \
    X(P_COLTONE,  "COLOR TONE",      "COL TON",   0, 1000,  600, PF_PCT,    86, nullptr)    \
    X(P_MODFX,    "MOD FX",          "MOD FX",    0,    3,    1, PF_ENUM,    0, EN_MODFX)   \
    X(P_MODRATE,  "MOD FX RATE",     "M.RATE",    0, 1000,  300, PF_MODHZ,  87, nullptr)    \
    X(P_MODDEPTH, "MOD FX DEPTH",    "M.DEPTH",   0, 1000,  500, PF_PCT,    88, nullptr)    \
    X(P_MODMIX,   "MOD FX MIX",      "M.MIX",     0, 1000,  450, PF_PCT,    93, nullptr)    \
    X(P_DLYTIME,  "DELAY TIME",      "D.TIME",    0, 1000,  450, PF_DLYMS,  89, nullptr)    \
    X(P_DLYSYNC,  "DELAY SYNC",      "D.SYNC",    0,   12,    8, PF_ENUM,    0, EN_SYNC)    \
    X(P_DLYFBK,   "DELAY FEEDBACK",  "D.FDBK",    0, 1000,  400, PF_PCT,    90, nullptr)    \
    X(P_DLYMIX,   "DELAY MIX",       "D.MIX",     0, 1000,  250, PF_PCT,    92, nullptr)    \
    X(P_DLYPP,    "DELAY PING-PONG", "D.PINGP",   0,    1,    1, PF_ENUM,    0, EN_ONOFF)   \
    X(P_DLYDAMP,  "DELAY DAMP",      "D.DAMP",    0, 1000,  400, PF_PCT,     0, nullptr)    \
    X(P_REVSEND,  "REVERB SEND",     "REVERB",    0, 1000,  300, PF_PCT,    91, nullptr)    \
    X(P_SPACE,    "SPACE (FX MACRO)","SPACE",     0, 1000,  500, PF_PCT,    95, nullptr)    \
    X(P_EQLOW,    "EQ LOW",          "EQ LOW",  -12,   12,    0, PF_DB,      0, nullptr)    \
    X(P_EQHIGH,   "EQ HIGH",         "EQ HIGH", -12,   12,    0, PF_DB,      0, nullptr)    \
    X(P_WIDTH,    "STEREO WIDTH",    "WIDTH",     0, 1000,  500, PF_PCT,     0, nullptr)    \
    X(P_ARPON,    "ARPEGGIATOR",     "ARP",       0,    1,    0, PF_ENUM,    0, EN_ONOFF)   \
    X(P_ARPMODE,  "ARP MODE",        "A.MODE",    0,    5,    0, PF_ENUM,    0, EN_ARPMODE) \
    X(P_ARPDIV,   "ARP RATE",        "A.RATE",    0,   11,    9, PF_ENUM,    0, EN_DIV)     \
    X(P_ARPOCT,   "ARP OCTAVES",     "A.OCT",     1,    4,    1, PF_NUM,     0, nullptr)    \
    X(P_ARPGATE,  "ARP GATE",        "A.GATE",   50, 1000,  550, PF_PCT,     0, nullptr)

// ---------------------------------------------------------------- GLOBAL parameters
#define WW_GLOBAL_PARAMS(X) \
    X(G_BPM,      "TEMPO",           "BPM",      40,  240,  120, PF_BPM,     0, nullptr)    \
    X(G_SWING,    "SWING",           "SWING",    50,   75,   50, PF_NUM,     0, nullptr)    \
    X(G_VOLUME,   "MASTER VOLUME",   "VOLUME",    0, 1000,  750, PF_PCT,     0, nullptr)    \
    X(G_KBMODE,   "KEYBOARD MODE",   "KB MODE",   0,    2,    0, PF_ENUM,    0, EN_KBMODE)  \
    X(G_SPLIT,    "SPLIT POINT",     "SPLIT",    24,   96,   60, PF_NOTE,    0, nullptr)    \
    X(G_CHA,      "MIDI CHANNEL A",  "CH A",      1,   16,    1, PF_CH,      0, nullptr)    \
    X(G_CHB,      "MIDI CHANNEL B",  "CH B",      1,   16,    2, PF_CH,      0, nullptr)    \
    X(G_CLOCK,    "CLOCK SOURCE",    "CLOCK",     0,    1,    0, PF_ENUM,    0, EN_CLOCK)   \
    X(G_CLKOUT,   "MIDI CLOCK OUT",  "CLK OUT",   0,    1,    1, PF_ENUM,    0, EN_ONOFF)   \
    X(G_NOTEOUT,  "MIDI NOTE OUT",   "NOTEOUT",   0,    1,    1, PF_ENUM,    0, EN_ONOFF)   \
    X(G_REVDECAY, "REVERB DECAY",    "R.DECAY",   0, 1000,  450, PF_DECAY,   0, nullptr)    \
    X(G_REVDAMP,  "REVERB DAMP",     "R.DAMP",    0, 1000,  400, PF_PCT,     0, nullptr)    \
    X(G_REVSIZE,  "REVERB SIZE",     "R.SIZE",    0, 1000,  650, PF_PCT,     0, nullptr)    \
    X(G_REVPRE,   "REVERB PREDELAY", "R.PRE",     0, 1000,  200, PF_PREMS,   0, nullptr)    \
    X(G_REVWIDTH, "REVERB WIDTH",    "R.WIDTH",   0, 1000, 1000, PF_PCT,     0, nullptr)    \
    X(G_REVMOD,   "REVERB MOD",      "R.MOD",     0, 1000,  350, PF_PCT,     0, nullptr)    \
    X(G_SATMODE,  "MASTER SATURATOR","SAT",       0,    2,    1, PF_ENUM,    0, EN_SAT)     \
    X(G_SATDRIVE, "SATURATOR DRIVE", "S.DRIVE",   0, 1000,  200, PF_PCT,     0, nullptr)    \
    X(G_SATMIX,   "SATURATOR MIX",   "S.MIX",     0, 1000, 1000, PF_PCT,     0, nullptr)    \
    X(G_COMP,     "MASTER GLUE COMP","COMP",      0, 1000,  300, PF_PCT,     0, nullptr)    \
    X(G_CEIL,     "LIMITER CEILING", "CEILING", -12,    0,   -1, PF_DB,      0, nullptr)    \
    X(G_STUTDIV,  "STUTTER LENGTH",  "STUTTER",   0,   11,    9, PF_ENUM,    0, EN_DIV)     \
    X(G_TAKEOVER, "POT TAKEOVER",    "TAKEOVR",   0,    1,    1, PF_ENUM,    0, EN_TAKEOVER)\
    X(G_VELCRV,   "VELOCITY CURVE",  "VEL CRV",   0,    3,    1, PF_ENUM,    0, EN_VELCRV)  \
    X(G_BRIGHT,   "SCREEN BRIGHT",   "BRIGHT",   10,  100,   85, PF_NUM,     0, nullptr)    \
    X(G_SCALE,    "KEYS SCALE",      "SCALE",     0,   10,    1, PF_ENUM,    0, EN_SCALE)   \
    X(G_ROOT,     "KEYS ROOT",       "ROOT",      0,   11,    0, PF_ENUM,    0, EN_ROOT)

#define WW_ENUM_ID(id, ...) id,
enum PartParamId   : uint8_t { WW_PART_PARAMS(WW_ENUM_ID)   NUM_PART_PARAMS };
enum GlobalParamId : uint8_t { WW_GLOBAL_PARAMS(WW_ENUM_ID) NUM_GLOBAL_PARAMS };
#undef WW_ENUM_ID

extern const ParamDef PART_DEFS[NUM_PART_PARAMS];
extern const ParamDef GLOBAL_DEFS[NUM_GLOBAL_PARAMS];

// A parameter reference: scope 0..1 = part A/B, 2 = global, 3 = "current part" (UI)
enum : uint8_t { SC_A = 0, SC_B = 1, SC_GLOBAL = 2, SC_CUR = 3 };
struct PRef { uint8_t scope; uint8_t id; };

const ParamDef& paramDef(uint8_t scope, uint8_t id);
int16_t clampParam(const ParamDef& d, int32_t v);

// ---------------------------------------------------------------- value mappings (shared)
float mapCutM(int16_t v);          // -> semis (MIDI note domain)
float mapTime(int16_t v);          // -> seconds 0.001..10
float mapGlide(int16_t v);         // -> seconds 0..2
float mapLfoHz(int16_t v);         // -> Hz 0.05..40
float mapModHz(int16_t v);         // -> Hz 0.05..10
float mapDlyMs(int16_t v);         // -> ms 20..1500
float mapDecay(int16_t v);         // -> s 0.3..20
float mapPreMs(int16_t v);         // -> ms 0..120
float divBeats(uint8_t div);       // quarter-note beats per division

// Human-readable value, e.g. "1.20k", "340ms", "SAW". out must hold >= 12 chars.
void formatValue(const ParamDef& d, int16_t v, char* out);
void noteName(int note, char* out); // "C#4"
