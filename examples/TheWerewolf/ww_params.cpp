// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_params.cpp
// =====================================================================================
#include "ww_params.h"
#include <stdio.h>
#include <math.h>
#include <string.h>

const char* const EN_MODE[]     = {"POLY", "MONO", "LEGATO"};
const char* const EN_WAVE[]     = {"SAW", "SQUARE", "TRI", "SINE"};
const char* const EN_FILT[]     = {"LADDER", "MS-20", "LP12", "BP12", "HP12"};
const char* const EN_DEST[]     = {"PITCH", "CUTOFF", "PW", "AMP", "PAN", "OSC2", "RESO"};
const char* const EN_LWAVE[]    = {"SINE", "TRI", "SAW", "SQUARE", "S&H", "RANDOM"};
const char* const EN_DIV[]      = {"4/1", "2/1", "1/1", "1/2", "1/4", "1/4T", "1/8", "1/8.", "1/8T", "1/16", "1/16T", "1/32"};
const char* const EN_SYNC[]     = {"FREE", "4/1", "2/1", "1/1", "1/2", "1/4", "1/4T", "1/8", "1/8.", "1/8T", "1/16", "1/16T", "1/32"};
const char* const EN_ONOFF[]    = {"OFF", "ON"};
const char* const EN_KEYSYNC[]  = {"FREE", "RETRIG"};
const char* const EN_PMSRC[]    = {"OSC2", "F.ENV"};
const char* const EN_PMDST[]    = {"PITCH1", "PW1", "CUTOFF"};
const char* const EN_CTRLDST[]  = {"L1 AMT", "L2 AMT", "CUTOFF", "RESO", "DRIVE"};
const char* const EN_CHORD[]    = {"OFF", "OCT", "5TH", "MAJ", "MIN", "MAJ7", "MIN7", "DOM7", "SUS2", "SUS4", "MAJ9", "MIN9", "STACK"};
const char* const EN_COLOR[]    = {"OFF", "DRIVE", "FUZZ", "CRUSH"};
const char* const EN_MODFX[]    = {"OFF", "CHORUS", "FLANGE", "PHASER"};
const char* const EN_ARPMODE[]  = {"UP", "DOWN", "UP-DN", "RANDOM", "ORDER", "CHORD"};
const char* const EN_KBMODE[]   = {"FOLLOW", "LAYER", "SPLIT"};
const char* const EN_CLOCK[]    = {"INT", "MIDI"};
const char* const EN_SAT[]      = {"OFF", "TAPE", "TUBE"};
const char* const EN_TAKEOVER[] = {"JUMP", "PICKUP"};
const char* const EN_VELCRV[]   = {"SOFT", "LINEAR", "HARD", "FIXED"};
const char* const EN_SCALE[]    = {"CHROM", "MAJOR", "MINOR", "DORIAN", "PHRYG", "LYDIAN", "MIXO", "HARM", "PENT+", "PENT-", "BLUES"};
const char* const EN_ROOT[]     = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

const uint16_t DIV_TICKS[WW_NUM_DIVS] = {1536, 768, 384, 192, 96, 64, 48, 72, 32, 24, 16, 12};

#define WW_DEF(id, nm, lb, mn, mx, df, fm, cc, en) {nm, lb, (int16_t)(mn), (int16_t)(mx), (int16_t)(df), (uint8_t)(fm), (uint8_t)(cc), en},
const ParamDef PART_DEFS[NUM_PART_PARAMS]     = { WW_PART_PARAMS(WW_DEF) };
const ParamDef GLOBAL_DEFS[NUM_GLOBAL_PARAMS] = { WW_GLOBAL_PARAMS(WW_DEF) };
#undef WW_DEF

const ParamDef& paramDef(uint8_t scope, uint8_t id) {
    if (scope == SC_GLOBAL) return GLOBAL_DEFS[id < NUM_GLOBAL_PARAMS ? id : 0];
    return PART_DEFS[id < NUM_PART_PARAMS ? id : 0];
}

int16_t clampParam(const ParamDef& d, int32_t v) {
    if (v < d.minV) v = d.minV;
    if (v > d.maxV) v = d.maxV;
    return (int16_t)v;
}

static inline float x01(int16_t v) { return (float)v * 0.001f; }

float mapCutM(int16_t v)  { return 15.5f + (float)v * 0.1196f; }
float mapTime(int16_t v)  { float x = x01(v); return 0.001f + 10.0f * x * x * x; }
float mapGlide(int16_t v) { float x = x01(v); return 2.0f * x * x * x; }
float mapLfoHz(int16_t v) { return 0.05f * powf(800.0f, x01(v)); }
float mapModHz(int16_t v) { float x = x01(v); return 0.05f + 9.95f * x * x; }
float mapDlyMs(int16_t v) { float x = x01(v); return 20.0f + 1480.0f * x * x; }
float mapDecay(int16_t v) { float x = x01(v); return 0.3f + 19.7f * x * x; }
float mapPreMs(int16_t v) { return 120.0f * x01(v); }
float divBeats(uint8_t div) { return (div < WW_NUM_DIVS) ? (float)DIV_TICKS[div] / 96.0f : 1.0f; }

void noteName(int note, char* out) {
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    sprintf(out, "%s%d", EN_ROOT[note % 12], note / 12 - 1);
}

static void fmtTime(float s, char* out) {
    if (s < 0.0095f)    sprintf(out, "%.1fms", s * 1000.0f);
    else if (s < 1.0f)  sprintf(out, "%dms", (int)(s * 1000.0f + 0.5f));
    else                sprintf(out, "%.2fs", s);
}

void formatValue(const ParamDef& d, int16_t v, char* out) {
    switch (d.fmt) {
        case PF_PCT:   sprintf(out, "%d%%", (v + 5) / 10); break;
        case PF_BIP:   if (v == 0) strcpy(out, "0"); else sprintf(out, "%+d", v / 10); break;
        case PF_CUT: {
            float hz = 440.0f * powf(2.0f, (mapCutM(v) - 69.0f) / 12.0f);
            if (hz < 1000.0f) sprintf(out, "%dHz", (int)(hz + 0.5f));
            else              sprintf(out, "%.2fk", hz / 1000.0f);
        } break;
        case PF_TIME:  fmtTime(mapTime(v), out); break;
        case PF_GLIDE: if (v == 0) strcpy(out, "OFF"); else fmtTime(mapGlide(v), out); break;
        case PF_SEMI:  sprintf(out, "%+dst", v); break;
        case PF_CENT:  sprintf(out, "%+dc", v); break;
        case PF_ENUM:  strncpy(out, d.names ? d.names[v - d.minV] : "?", 11); out[11] = 0; break;
        case PF_LFOHZ: { float hz = mapLfoHz(v);
                         if (hz < 10.0f) sprintf(out, "%.2fHz", hz); else sprintf(out, "%.1fHz", hz); } break;
        case PF_MODHZ: sprintf(out, "%.2fHz", mapModHz(v)); break;
        case PF_DLYMS: sprintf(out, "%dms", (int)(mapDlyMs(v) + 0.5f)); break;
        case PF_DB:    sprintf(out, "%+ddB", v); break;
        case PF_BPM:   sprintf(out, "%d", v); break;
        case PF_NOTE:  noteName(v, out); break;
        case PF_DECAY: sprintf(out, "%.1fs", mapDecay(v)); break;
        case PF_PREMS: sprintf(out, "%dms", (int)(mapPreMs(v) + 0.5f)); break;
        case PF_BEND:  sprintf(out, "+-%d", v); break;
        case PF_CH:    sprintf(out, "CH%d", v); break;
        default:       sprintf(out, "%d", v); break;
    }
}
