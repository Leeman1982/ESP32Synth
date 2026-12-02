// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_engine.cpp
//  Glue between ESP32Synth (I2S, voices, buses, built-in FX) and the Werewolf DSP.
//
//  Signal path per part (A -> bus 1, B -> bus 2):
//     voices (custom stereo wave)  ->  slot0 COLOR (drive/fuzz/crush)
//                                  ->  slot1 MOD   (chorus/flanger/phaser)
//                                  ->  slot2 DELAY (ping-pong, tempo sync)
//                                  ->  slot3 TAIL  (EQ + reverb send tap)   -> bus 0
//  bus 0: slot0 glue compressor -> master DSP: FDN reverb return, stutter,
//         saturator, DC block, limiter, volume  -> PCM5100A (32-bit I2S)
// =====================================================================================
#include "ww_engine.h"
#include "ww_dsp.h"
#include <string.h>
#include <math.h>

#ifdef WW_HOST_TEST
  #include "host_platform.h"
#else
  #include <Arduino.h>
  #include <ESP32Synth.h>
  #include "freertos/FreeRTOS.h"
  #include "freertos/queue.h"
  #include "esp_heap_caps.h"
#endif

ESP32Synth synth;   // THE engine instance (UI reads CPU load from it)

namespace ww {

#define WW_MAX_BLOCK 512
static const float SR = (float)WW_SAMPLE_RATE;

PartState        part[WW_PARTS];
int16_t          gp[NUM_GLOBAL_PARAMS];
Pattern          pattern[WW_PARTS];
volatile uint8_t curPart = 0;
volatile bool    perf[PERF_COUNT];
volatile int8_t  octShift[WW_PARTS];

static wdsp::VoiceDSP    V[WW_VOICES];
static wdsp::PartDSP     PD[WW_PARTS];
static wdsp::PartTail    TL[WW_PARTS];
static wdsp::Reverb      reverb;
static wdsp::Stutter     stutter;
static wdsp::MasterState master;
// big buffers live in .bss, NOT on the audio task's 4 KB stack
static float sendL[WW_MAX_BLOCK], sendR[WW_MAX_BLOCK];
static float mixL[WW_MAX_BLOCK],  mixR[WW_MAX_BLOCK];

static QueueHandle_t evq = nullptr;
static Telemetry     TM;

// ---------------------------------------------------------------- per-voice bookkeeping
enum : uint8_t { VF_SUSTAINED = 1, VF_SEQ = 2, VF_ARP = 4 };
struct VMeta { uint8_t part, key, flags; float offset; uint32_t age; };
static VMeta    VM[WW_VOICES];
static uint32_t ageCounter = 1;

// ---------------------------------------------------------------- per-part runtime
struct PartRT {
    float   mw, at, bend;
    bool    sustain;
    // mono note stack (keyboard)
    uint8_t stack[16], stackVel[16], stackN;
    int16_t monoKey;
    // arpeggiator
    uint8_t held[32], heldVel[32], heldN, phys;
    bool    latch;
    int16_t arpPos;
    int8_t  arpDir;
    int32_t arpWait, arpGate;
    uint8_t arpOn[8], arpOnN, arpStepCount;
    // sequencer
    bool    seqOn;
    uint8_t step, seqStepCount;
    int32_t seqWait, seqGate;
    int16_t seqKey;
    bool    seqHold, seqSlide;
    // LFO2
    float    l2Phase, l2R0, l2R1;
    uint32_t rng;
    // perf
    float   howl;
    int16_t eqLo, eqHi;
};
static PartRT  RT[WW_PARTS];
static uint8_t kbRoute[128];          // which parts a keyboard note went to (note-off follows note-on)

// chord memory (semitone intervals)
static const int8_t  CHORDS[13][5] = {
    {0}, {0, 12}, {0, 7}, {0, 4, 7}, {0, 3, 7}, {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 4, 7, 10},
    {0, 2, 7}, {0, 5, 7}, {0, 4, 7, 11, 14}, {0, 3, 7, 10, 14}, {0, 7, 12, 19}};
static const uint8_t CHORD_N[13] = {1, 2, 2, 3, 3, 4, 4, 4, 3, 3, 5, 5, 4};

// ---------------------------------------------------------------- clock
static double   tickAcc = 0.0;
static uint32_t samplesSinceClock = 0;
static float    midiClkSamples = 0.0f;  // smoothed samples per MIDI clock
static bool     lastStutter = false;

// ---------------------------------------------------------------- MIDI out ring (audio thread -> MIDI task)
static uint8_t           moBuf[512];
static volatile uint16_t moW = 0, moR = 0;
static inline void midiOut(uint8_t b) {
    uint16_t w = moW, nw = (uint16_t)((w + 1) & 511);
    if (nw == moR) return;                     // full: drop
    moBuf[w] = b;
    __sync_synchronize();
    moW = nw;
}
int midiOutPop(uint8_t* buf, int max) {
    int n = 0;
    while (n < max && moR != moW) { buf[n++] = moBuf[moR]; __sync_synchronize(); moR = (uint16_t)((moR + 1) & 511); }
    return n;
}
static void midiOutNote(uint8_t pi, uint8_t key, uint8_t vel) {
    if (!gp[G_NOTEOUT]) return;
    uint8_t ch = (uint8_t)((pi == 0 ? gp[G_CHA] : gp[G_CHB]) - 1) & 15;
    midiOut((uint8_t)((vel ? 0x90 : 0x80) | ch)); midiOut(key & 127); midiOut(vel & 127);
}

// ---------------------------------------------------------------- dirty tracking
#define DW_PART ((NUM_PART_PARAMS + 31) / 32)
#define DW_GLOB ((NUM_GLOBAL_PARAMS + 31) / 32)
static uint32_t dirtyP[2][WW_PARTS][DW_PART];
static uint32_t dirtyG[2][DW_GLOB];

void markDirty(uint8_t scope, uint8_t id, uint8_t src) {
    for (int c = 0; c < 2; c++) {
        if (c == DIRTY_BLE && src == SRC_BLE) continue;
        uint32_t* w = (scope == SC_GLOBAL) ? &dirtyG[c][id >> 5] : &dirtyP[c][scope & 1][id >> 5];
        __atomic_fetch_or(w, 1u << (id & 31), __ATOMIC_RELAXED);
    }
}
void markAllDirty(uint8_t c) {
    for (int pi = 0; pi < WW_PARTS; pi++)
        for (int i = 0; i < NUM_PART_PARAMS; i++) __atomic_fetch_or(&dirtyP[c][pi][i >> 5], 1u << (i & 31), __ATOMIC_RELAXED);
    for (int i = 0; i < NUM_GLOBAL_PARAMS; i++) __atomic_fetch_or(&dirtyG[c][i >> 5], 1u << (i & 31), __ATOMIC_RELAXED);
}
void forEachDirty(uint8_t c, void (*cb)(uint8_t, uint8_t, void*), void* ctx) {
    for (int pi = 0; pi < WW_PARTS; pi++)
        for (int w = 0; w < DW_PART; w++) {
            uint32_t bits = __atomic_exchange_n(&dirtyP[c][pi][w], 0u, __ATOMIC_ACQ_REL);
            while (bits) { int b = __builtin_ctz(bits); bits &= bits - 1; cb((uint8_t)pi, (uint8_t)(w * 32 + b), ctx); }
        }
    for (int w = 0; w < DW_GLOB; w++) {
        uint32_t bits = __atomic_exchange_n(&dirtyG[c][w], 0u, __ATOMIC_ACQ_REL);
        while (bits) { int b = __builtin_ctz(bits); bits &= bits - 1; cb(SC_GLOBAL, (uint8_t)(w * 32 + b), ctx); }
    }
}

// ---------------------------------------------------------------- params
void setParam(uint8_t scope, uint8_t id, int16_t v, uint8_t src) {
    if (scope == SC_CUR) scope = curPart;
    const ParamDef& d = paramDef(scope, id);
    v = clampParam(d, v);
    if (scope == SC_GLOBAL) {
        if (id >= NUM_GLOBAL_PARAMS || gp[id] == v) return;
        gp[id] = v;
    } else {
        if (id >= NUM_PART_PARAMS) return;
        PartState& ps = part[scope & 1];
        if (ps.p[id] == v) return;
        ps.p[id] = v;
        if (src != SRC_LOAD) ps.edited = true;
    }
    markDirty(scope, id, src);
}
int16_t getParam(uint8_t scope, uint8_t id) {
    if (scope == SC_CUR) scope = curPart;
    if (scope == SC_GLOBAL) return id < NUM_GLOBAL_PARAMS ? gp[id] : 0;
    return id < NUM_PART_PARAMS ? part[scope & 1].p[id] : 0;
}
void initPart(uint8_t pi) {
    for (int i = 0; i < NUM_PART_PARAMS; i++) part[pi].p[i] = PART_DEFS[i].defV;
    strcpy(part[pi].name, "INIT");
    part[pi].slot = -1;
    part[pi].edited = false;
    for (int i = 0; i < NUM_PART_PARAMS; i++) markDirty(pi, (uint8_t)i, SRC_LOAD);
}
void loadPart(uint8_t pi, const int16_t* vals, int count, const char* name, int16_t slot) {
    pi &= 1;
    for (int i = 0; i < NUM_PART_PARAMS; i++)
        part[pi].p[i] = (i < count) ? clampParam(PART_DEFS[i], vals[i]) : PART_DEFS[i].defV;
    strncpy(part[pi].name, name ? name : "?", 12);
    part[pi].name[12] = 0;
    part[pi].slot = slot;
    part[pi].edited = false;
    for (int i = 0; i < NUM_PART_PARAMS; i++) markDirty(pi, (uint8_t)i, SRC_LOAD);
}
void initPattern(uint8_t pi) {
    Pattern& p = pattern[pi & 1];
    p.len = 16; p.div = 9; p.swing = 0; p.transpose = 0;
    for (int i = 0; i < WW_SEQ_STEPS; i++) p.st[i] = {STEP_REST, 100, 60, 100, 0};
}

void duck(bool on) { master.duckTarget = on ? 0.0f : 1.0f; }
const Telemetry& telem() { return TM; }
float cpuLoad() { return synth.getCPULoad(); }
const int16_t* scopeBuf() { return master.scope; }
uint16_t scopePos() { return master.scopeW; }

void post(const Event& e) { if (evq) xQueueSend(evq, &e, 0); }
void postNote(uint8_t p, uint8_t note, uint8_t vel, uint8_t src) {
    Event e = {(uint8_t)(vel ? EV_NOTE_ON : EV_NOTE_OFF), p, note, vel, src};
    post(e);
}

// =====================================================================================
//  VOICE LAYER (audio thread only)
// =====================================================================================
static int allocVoice(uint8_t pi) {
    int best = -1; uint32_t bestAge = 0xFFFFFFFFu;
    for (int v = 0; v < WW_VOICES; v++)                                     // 1. idle
        if (!V[v].active && VM[v].age < bestAge) { best = v; bestAge = VM[v].age; }
    if (best >= 0) return best;
    for (int v = 0; v < WW_VOICES; v++)                                     // 2. releasing
        if (!V[v].gate && VM[v].age < bestAge) { best = v; bestAge = VM[v].age; }
    if (best >= 0) return best;
    for (int v = 0; v < WW_VOICES; v++)                                     // 3. oldest of this part
        if (VM[v].part == pi && VM[v].age < bestAge) { best = v; bestAge = VM[v].age; }
    if (best >= 0) return best;
    for (int v = 0; v < WW_VOICES; v++)                                     // 4. oldest
        if (VM[v].age < bestAge) { best = v; bestAge = VM[v].age; }
    return best < 0 ? 0 : best;
}

static inline float noteFor(uint8_t pi, uint8_t key, float offset) {
    return (float)key + offset + 12.0f * (float)(part[pi].p[P_OCTAVE] + octShift[pi]);
}

static void startVoice(int vi, uint8_t pi, uint8_t key, float offset, float pan, float vel, bool retrig, bool glide, uint8_t flags) {
    wdsp::VoiceDSP& v = V[vi];
    bool libActive = synth.isVoiceActive((uint16_t)vi);
    if (v.part != pi) { v.part = pi; synth.setVoiceBus((uint16_t)vi, (uint8_t)(pi + 1)); }
    VM[vi].part = pi; VM[vi].key = key; VM[vi].flags = flags; VM[vi].offset = offset; VM[vi].age = ++ageCounter;
    v.uniPan = pan;
    v.slideCoef = -1.0f;
    wdsp::voiceNoteOn(v, PD[pi], noteFor(pi, key, offset), vel, retrig, glide);
    if (!libActive) synth.noteOn((uint16_t)vi, 26163, 255);   // wakes the library voice; our DSP owns the sound
}

// play one key on a part: chord memory x unison voices; mono/legato reuse gated voices
static void groupOn(uint8_t pi, uint8_t key, float vel, uint8_t flags, bool useChord, bool allowRetrig) {
    const int16_t* p = part[pi].p;
    PartRT& rt = RT[pi];
    int mode = p[P_MODE];
    if (mode != VM_POLY) {
        bool any = false;
        for (int v = 0; v < WW_VOICES; v++) {
            if (VM[v].part == pi && V[v].active && V[v].gate) {
                any = true;
                VM[v].key = key; VM[v].flags = flags; VM[v].age = ++ageCounter;
                V[v].slideCoef = -1.0f;
                wdsp::voiceNoteOn(V[v], PD[pi], noteFor(pi, key, VM[v].offset), vel, allowRetrig && mode == VM_MONO, true);
            }
        }
        rt.monoKey = key;
        if (any) return;
    }
    int cn  = useChord ? CHORD_N[p[P_CHORD] < 13 ? p[P_CHORD] : 0] : 1;
    int uni = p[P_UNISON];
    if (uni < 1) uni = 1;
    if (cn * uni > WW_VOICES) uni = WW_VOICES / cn;
    if (uni < 1) { uni = 1; cn = WW_VOICES; }
    float x   = p[P_UDETUNE] * 0.001f;
    float det = 0.7f * x * sqrtf(x);
    float spr = p[P_USPREAD] * 0.001f;
    bool  glide = p[P_GLIDE] > 0;
    for (int c = 0; c < cn; c++) {
        float ci = useChord ? (float)CHORDS[p[P_CHORD]][c] : 0.0f;
        for (int u = 0; u < uni; u++) {
            float t = (uni > 1) ? ((float)u / (float)(uni - 1)) * 2.0f - 1.0f : 0.0f;
            int vi = allocVoice(pi);
            startVoice(vi, pi, key, ci + t * det, t * spr, vel, true, glide, flags);
        }
    }
}

static void groupOff(uint8_t pi, uint8_t key, uint8_t typeFlags) {
    for (int v = 0; v < WW_VOICES; v++) {
        if (VM[v].part != pi || VM[v].key != key || !V[v].gate) continue;
        if ((VM[v].flags & (VF_SEQ | VF_ARP)) != typeFlags) continue;
        if (typeFlags == 0 && RT[pi].sustain) VM[v].flags |= VF_SUSTAINED;
        else wdsp::voiceNoteOff(V[v]);
    }
}

static void retune(uint8_t pi, uint8_t oldKey, uint8_t newKey, float vel, bool slide) {
    float sc = slide ? (1.0f - expf(-(float)wdsp::SUB_BLOCK / (0.012f * SR))) : 1.0f;   // ~55 ms slide
    for (int v = 0; v < WW_VOICES; v++) {
        if (VM[v].part != pi || VM[v].key != oldKey || !V[v].gate || !(VM[v].flags & VF_SEQ)) continue;
        VM[v].key = newKey;
        V[v].slideCoef = sc;
        float keep = V[v].slideCoef;
        wdsp::voiceNoteOn(V[v], PD[pi], noteFor(pi, newKey, VM[v].offset), vel, false, true);
        V[v].slideCoef = keep;
    }
}

static void releaseSustained(uint8_t pi) {
    for (int v = 0; v < WW_VOICES; v++)
        if (VM[v].part == pi && (VM[v].flags & VF_SUSTAINED)) { VM[v].flags &= (uint8_t)~VF_SUSTAINED; wdsp::voiceNoteOff(V[v]); }
}

static void allOff(int pi, bool hard) {
    for (int v = 0; v < WW_VOICES; v++) {
        if (pi >= 0 && VM[v].part != pi) continue;
        wdsp::voiceNoteOff(V[v]);
        VM[v].flags &= (uint8_t)~VF_SUSTAINED;
        if (hard) { V[v].aEnv = 0.0f; V[v].aStage = wdsp::ES_REL; }
    }
    for (int p = 0; p < WW_PARTS; p++) {
        if (pi >= 0 && p != pi) continue;
        RT[p].stackN = 0; RT[p].monoKey = -1; RT[p].sustain = false;
        RT[p].arpOnN = 0; RT[p].seqKey = -1; RT[p].seqHold = false;
        if (hard) { RT[p].heldN = 0; RT[p].phys = 0; RT[p].latch = false; }
    }
    if (pi < 0) memset(kbRoute, 0, sizeof(kbRoute));
}

static inline float velCurve(uint8_t v) {
    float x = (float)v * (1.0f / 127.0f);
    switch (gp[G_VELCRV]) {
        case 0:  return sqrtf(x);
        case 2:  return x * x;
        case 3:  return 0.8f;
        default: return x;
    }
}

// =====================================================================================
//  ARPEGGIATOR
// =====================================================================================
static void arpNotesOff(uint8_t pi) {
    PartRT& rt = RT[pi];
    for (int i = 0; i < rt.arpOnN; i++) { groupOff(pi, rt.arpOn[i], VF_ARP); midiOutNote(pi, rt.arpOn[i], 0); }
    rt.arpOnN = 0;
}
static void heldAdd(PartRT& rt, int n, uint8_t vel) {
    if (n < 0 || n > 127 || rt.heldN >= 32) return;
    for (int i = 0; i < rt.heldN; i++) if (rt.held[i] == n) return;
    rt.held[rt.heldN] = (uint8_t)n; rt.heldVel[rt.heldN] = vel; rt.heldN++;
}
static void heldRemove(PartRT& rt, int n) {
    for (int i = 0; i < rt.heldN; i++)
        if (rt.held[i] == n) {
            for (int j = i; j < rt.heldN - 1; j++) { rt.held[j] = rt.held[j + 1]; rt.heldVel[j] = rt.heldVel[j + 1]; }
            rt.heldN--; return;
        }
}
static void arpKeyDown(uint8_t pi, uint8_t key, uint8_t vel) {
    PartRT& rt = RT[pi];
    const int16_t* p = part[pi].p;
    if (rt.latch && rt.phys == 0) rt.heldN = 0;          // fresh chord replaces the latched one
    rt.phys++;
    bool wasEmpty = (rt.heldN == 0);
    int ch = p[P_CHORD] < 13 ? p[P_CHORD] : 0;
    for (int c = 0; c < CHORD_N[ch]; c++) heldAdd(rt, key + CHORDS[ch][c], vel);
    if (wasEmpty) {
        rt.arpPos = -1; rt.arpDir = 1; rt.arpStepCount = 0;
        int len = DIV_TICKS[p[P_ARPDIV] < WW_NUM_DIVS ? p[P_ARPDIV] : 9];
        rt.arpWait = TM.playing ? (int32_t)(len - (TM.ticks % len)) : 1;   // grid-locked while the transport runs
    }
}
static void arpKeyUp(uint8_t pi, uint8_t key) {
    PartRT& rt = RT[pi];
    const int16_t* p = part[pi].p;
    if (rt.phys) rt.phys--;
    if (rt.latch) return;
    int ch = p[P_CHORD] < 13 ? p[P_CHORD] : 0;
    for (int c = 0; c < CHORD_N[ch]; c++) heldRemove(rt, key + CHORDS[ch][c]);
}
static void arpFire(uint8_t pi) {
    PartRT& rt = RT[pi];
    const int16_t* p = part[pi].p;
    arpNotesOff(pi);
    int div = p[P_ARPDIV] < WW_NUM_DIVS ? p[P_ARPDIV] : 9;
    int len = DIV_TICKS[div];
    if (div == 9 || div == 6) {
        int sw = len * (gp[G_SWING] - 50) / 50;
        len = (rt.arpStepCount & 1) ? len - sw : len + sw;
    }
    rt.arpStepCount++;
    rt.arpWait = len;
    int g = len * p[P_ARPGATE] / 1000;
    rt.arpGate = g < 1 ? 1 : g;

    uint8_t sorted[32];
    int N = rt.heldN;
    for (int i = 0; i < N; i++) sorted[i] = rt.held[i];
    for (int i = 1; i < N; i++) { uint8_t t = sorted[i]; int j = i - 1; while (j >= 0 && sorted[j] > t) { sorted[j + 1] = sorted[j]; j--; } sorted[j + 1] = t; }
    int O = p[P_ARPOCT] < 1 ? 1 : p[P_ARPOCT];
    int total = N * O;
    int mode = p[P_ARPMODE];
    float vel = velCurve(rt.heldVel[0]);
    auto play = [&](int n) {
        if (n > 127 || rt.arpOnN >= 8) return;
        groupOn(pi, (uint8_t)n, vel, VF_ARP, false, true);
        midiOutNote(pi, (uint8_t)n, (uint8_t)(vel * 127.0f));
        rt.arpOn[rt.arpOnN++] = (uint8_t)n;
    };
    if (mode == AM_CHORD) {
        rt.arpPos = (int16_t)((rt.arpPos + 1) % O);
        for (int i = 0; i < N && i < 8; i++) play(sorted[i] + 12 * rt.arpPos);
        return;
    }
    int idx;
    switch (mode) {
        case AM_DOWN: rt.arpPos = (int16_t)((rt.arpPos + 1) % total); idx = total - 1 - rt.arpPos; break;
        case AM_UPDN:
            if (total == 1) { rt.arpPos = 0; }
            else {
                rt.arpPos += rt.arpDir;
                if (rt.arpPos >= total) { rt.arpPos = (int16_t)(total - 2); rt.arpDir = -1; }
                if (rt.arpPos < 0)      { rt.arpPos = (total > 1) ? 1 : 0; rt.arpDir = 1; }
            }
            idx = rt.arpPos; break;
        case AM_RAND: { uint32_t r = rt.rng; r ^= r << 13; r ^= r >> 17; r ^= r << 5; rt.rng = r; idx = (int)(r % (uint32_t)total); } break;
        case AM_ORDER: rt.arpPos = (int16_t)((rt.arpPos + 1) % total); idx = rt.arpPos;
                       play(rt.held[idx % N] + 12 * (idx / N)); return;
        default: rt.arpPos = (int16_t)((rt.arpPos + 1) % total); idx = rt.arpPos; break;
    }
    if (idx < 0) idx = 0;
    play(sorted[idx % N] + 12 * (idx / N));
}
static void arpTick(uint8_t pi) {
    PartRT& rt = RT[pi];
    if (!part[pi].p[P_ARPON]) { if (rt.arpOnN) arpNotesOff(pi); if (!rt.latch) rt.heldN = 0; return; }
    if (rt.arpGate > 0 && --rt.arpGate == 0) arpNotesOff(pi);
    if (rt.heldN == 0) { if (rt.arpOnN) arpNotesOff(pi); return; }
    if (--rt.arpWait <= 0) arpFire(pi);
}

// =====================================================================================
//  STEP SEQUENCER
// =====================================================================================
static void seqNoteOff(uint8_t pi) {
    PartRT& rt = RT[pi];
    if (rt.seqKey >= 0) { groupOff(pi, (uint8_t)rt.seqKey, VF_SEQ); midiOutNote(pi, (uint8_t)rt.seqKey, 0); }
    rt.seqKey = -1; rt.seqHold = false;
}
static void seqFire(uint8_t pi) {
    PartRT& rt = RT[pi];
    Pattern& pt = pattern[pi];
    if (pt.len < 1 || pt.len > WW_SEQ_STEPS) pt.len = WW_SEQ_STEPS;
    rt.step = (rt.step >= pt.len - 1 || rt.step == 0xFF) ? 0 : (uint8_t)(rt.step + 1);
    int div = pt.div < WW_NUM_DIVS ? pt.div : 9;
    int len = DIV_TICKS[div];
    if (div == 9 || div == 6) {
        int sw = len * (gp[G_SWING] - 50) / 50;
        len = (rt.seqStepCount & 1) ? len - sw : len + sw;
    }
    rt.seqStepCount++;
    rt.seqWait = len;
    TM.seqStep[pi] = rt.step;

    const SeqStep& s = pt.st[rt.step];
    bool play = (s.note != STEP_REST);
    if (play && s.prob < 100) {
        uint32_t r = rt.rng; r ^= r << 13; r ^= r >> 17; r ^= r << 5; rt.rng = r;
        play = (int)(r % 100u) < s.prob;
    }
    if (!play) { seqNoteOff(pi); return; }
    int key = s.note + (int8_t)pt.transpose;
    if (key < 0) key = 0;
    if (key > 127) key = 127;
    float vel = (s.flags & SF_ACCENT) ? 1.0f : velCurve(s.vel) * 0.85f;
    if (rt.seqKey >= 0 && rt.seqHold) {
        if (key != rt.seqKey) {
            retune(pi, (uint8_t)rt.seqKey, (uint8_t)key, vel, rt.seqSlide);
            midiOutNote(pi, (uint8_t)key, (uint8_t)(vel * 127.0f));
            midiOutNote(pi, (uint8_t)rt.seqKey, 0);
        }
    } else {
        seqNoteOff(pi);
        groupOn(pi, (uint8_t)key, vel, VF_SEQ, true, true);
        midiOutNote(pi, (uint8_t)key, (uint8_t)(vel * 127.0f));
    }
    rt.seqKey   = (int16_t)key;
    rt.seqSlide = (s.flags & SF_SLIDE) != 0;
    rt.seqHold  = rt.seqSlide || s.gate >= STEP_TIE;
    if (rt.seqHold) rt.seqGate = 0;
    else { int g = len * s.gate / 100; rt.seqGate = g < 1 ? 1 : g; }
}
static void seqTick(uint8_t pi) {
    PartRT& rt = RT[pi];
    if (!rt.seqOn) return;
    if (rt.seqGate > 0 && --rt.seqGate == 0) seqNoteOff(pi);
    if (--rt.seqWait <= 0) seqFire(pi);
}
static void seqRecord(uint8_t pi, uint8_t key, uint8_t vel) {
    Pattern& pt = pattern[pi];
    int target;
    if (!TM.playing) { target = TM.recStep % pt.len; TM.recStep = (uint8_t)((target + 1) % pt.len); }
    else {
        target = RT[pi].step == 0xFF ? 0 : RT[pi].step;
        if (RT[pi].seqWait < (int32_t)DIV_TICKS[pt.div < WW_NUM_DIVS ? pt.div : 9] / 2) target = (target + 1) % pt.len;
    }
    pt.st[target].note = key; pt.st[target].vel = vel;
    if (pt.st[target].gate < 5) pt.st[target].gate = 60;
    pt.st[target].prob = 100;
}

// =====================================================================================
//  TRANSPORT + CLOCK
// =====================================================================================
static void transportStart() {
    TM.playing = true;
    TM.ticks = 0; TM.beats = 0;
    for (int pi = 0; pi < WW_PARTS; pi++) {
        RT[pi].step = 0xFF; RT[pi].seqWait = 1; RT[pi].seqStepCount = 0; RT[pi].seqGate = 0;
        RT[pi].l2Phase = 0.0f;
    }
    if (gp[G_CLOCK] == 0 && gp[G_CLKOUT]) midiOut(0xFA);
}
static void transportStop() {
    TM.playing = false;
    for (int pi = 0; pi < WW_PARTS; pi++) seqNoteOff((uint8_t)pi);
    if (gp[G_CLOCK] == 0 && gp[G_CLKOUT]) midiOut(0xFC);
}
static void doTick() {
    TM.ticks++;
    if (TM.ticks % 96 == 0) TM.beats++;
    for (int pi = 0; pi < WW_PARTS; pi++) {
        arpTick((uint8_t)pi);
        if (TM.playing) seqTick((uint8_t)pi);
    }
    if (gp[G_CLOCK] == 0 && gp[G_CLKOUT] && (TM.ticks & 3) == 0) midiOut(0xF8);
}

// =====================================================================================
//  EVENTS
// =====================================================================================
static uint8_t routeMask(uint8_t p, uint8_t note) {
    if (p != PART_KB) return (uint8_t)(1u << (p & 1));
    switch (gp[G_KBMODE]) {
        case KB_LAYER: return 3;
        case KB_SPLIT: return (note < gp[G_SPLIT]) ? 2 : 1;   // B plays below the split
        default:       return (uint8_t)(1u << (curPart & 1));
    }
}
static void kbNoteOn(uint8_t pi, uint8_t key, uint8_t vel, uint8_t src) {
    PartRT& rt = RT[pi];
    const int16_t* p = part[pi].p;
    if (TM.recording && TM.recPart == pi) seqRecord(pi, key, vel);
    if (p[P_ARPON]) { arpKeyDown(pi, key, vel); return; }
    float v = velCurve(vel);
    if (p[P_MODE] != VM_POLY) {
        for (int i = 0; i < rt.stackN; i++)
            if (rt.stack[i] == key) { for (int j = i; j < rt.stackN - 1; j++) { rt.stack[j] = rt.stack[j + 1]; rt.stackVel[j] = rt.stackVel[j + 1]; } rt.stackN--; break; }
        if (rt.stackN >= 16) { for (int j = 0; j < 15; j++) { rt.stack[j] = rt.stack[j + 1]; rt.stackVel[j] = rt.stackVel[j + 1]; } rt.stackN = 15; }
        rt.stack[rt.stackN] = key; rt.stackVel[rt.stackN] = vel; rt.stackN++;
    }
    groupOn(pi, key, v, 0, true, true);
    if (src != SRC_MIDI) midiOutNote(pi, key, vel);
}
static void kbNoteOff(uint8_t pi, uint8_t key, uint8_t src) {
    PartRT& rt = RT[pi];
    const int16_t* p = part[pi].p;
    if (p[P_ARPON] || rt.heldN) { arpKeyUp(pi, key); if (p[P_ARPON]) return; }
    if (src != SRC_MIDI) midiOutNote(pi, key, 0);
    if (p[P_MODE] != VM_POLY) {
        for (int i = 0; i < rt.stackN; i++)
            if (rt.stack[i] == key) { for (int j = i; j < rt.stackN - 1; j++) { rt.stack[j] = rt.stack[j + 1]; rt.stackVel[j] = rt.stackVel[j + 1]; } rt.stackN--; break; }
        if (rt.monoKey == key) {
            if (rt.stackN > 0) groupOn(pi, rt.stack[rt.stackN - 1], velCurve(rt.stackVel[rt.stackN - 1]), 0, true, false);
            else { groupOff(pi, key, 0); rt.monoKey = -1; }
        }
        return;
    }
    groupOff(pi, key, 0);
}

static void handle(const Event& e) {
    switch (e.type) {
        case EV_NOTE_ON:
            if (e.b == 0) { Event o = e; o.type = EV_NOTE_OFF; handle(o); return; }
            {
                uint8_t m = routeMask(e.part, e.a);
                if (e.part == PART_KB) kbRoute[e.a & 127] |= m;
                for (uint8_t pi = 0; pi < WW_PARTS; pi++) if (m & (1 << pi)) kbNoteOn(pi, e.a & 127, e.b, e.src);
            }
            break;
        case EV_NOTE_OFF: {
            uint8_t m;
            if (e.part == PART_KB) { m = kbRoute[e.a & 127]; kbRoute[e.a & 127] = 0; if (!m) m = routeMask(e.part, e.a); }
            else m = (uint8_t)(1u << (e.part & 1));
            for (uint8_t pi = 0; pi < WW_PARTS; pi++) if (m & (1 << pi)) kbNoteOff(pi, e.a & 127, e.src);
        } break;
        case EV_BEND: case EV_MW: case EV_AT: case EV_SUSTAIN: {
            uint8_t m = (e.part == PART_KB) ? ((gp[G_KBMODE] == KB_FOLLOW) ? (uint8_t)(1u << (curPart & 1)) : 3) : (uint8_t)(1u << (e.part & 1));
            for (uint8_t pi = 0; pi < WW_PARTS; pi++) {
                if (!(m & (1 << pi))) continue;
                PartRT& rt = RT[pi];
                if (e.type == EV_BEND)      rt.bend = ((float)(((int)e.b << 7) | e.a) - 8192.0f) / 8192.0f;
                else if (e.type == EV_MW)   rt.mw = e.a / 127.0f;
                else if (e.type == EV_AT)   rt.at = e.a / 127.0f;
                else { bool on = e.a >= 64; if (rt.sustain && !on) releaseSustained(pi); rt.sustain = on; }
            }
        } break;
        case EV_ALL_OFF: allOff(e.part == PART_KB ? -1 : (e.part & 1), false); break;
        case EV_PANIC:   allOff(-1, true); stutter.release(); if (TM.playing) transportStop(); break;
        case EV_CLOCK:
            if (gp[G_CLOCK] == 1) {
                float s = (float)samplesSinceClock;
                samplesSinceClock = 0;
                if (s > 100.0f && s < SR) midiClkSamples = (midiClkSamples <= 0.0f) ? s : midiClkSamples + (s - midiClkSamples) * 0.08f;
                for (int i = 0; i < 4; i++) doTick();
            }
            break;
        case EV_START:    if (gp[G_CLOCK] == 1) transportStart(); break;
        case EV_CONTINUE: if (gp[G_CLOCK] == 1) TM.playing = true; break;
        case EV_STOP:     if (gp[G_CLOCK] == 1) transportStop(); break;
        case EV_TRANSPORT: {
            bool want = (e.a == 2) ? !TM.playing : (e.a == 1);
            if (want && !TM.playing) transportStart();
            else if (!want && TM.playing) transportStop();
        } break;
        case EV_LATCH: {
            PartRT& rt = RT[e.part & 1];
            rt.latch = (e.a == 2) ? !rt.latch : (e.a == 1);
            if (!rt.latch && rt.phys == 0) rt.heldN = 0;
        } break;
        case EV_SEQ_ON: {
            PartRT& rt = RT[e.part & 1];
            bool on = (e.a == 2) ? !rt.seqOn : (e.a == 1);
            if (!on) seqNoteOff(e.part & 1);
            if (on && !rt.seqOn) { rt.step = 0xFF; rt.seqWait = 1; }
            rt.seqOn = on;
        } break;
        case EV_SEQ_REC:
            TM.recording = (e.a == 2) ? !TM.recording : (e.a == 1);
            TM.recPart = e.part & 1;
            if (TM.recording && !TM.playing) TM.recStep = 0;
            break;
        default: break;
    }
}

// =====================================================================================
//  COOKING: raw params + live controllers -> PartDSP (once per audio block)
// =====================================================================================
static float lfoWave(uint8_t w, float ph, float r0, float r1) {
    switch (w) {
        case wdsp::L_SIN: return wdsp::sineTab(ph);
        case wdsp::L_TRI: return 1.0f - 4.0f * fabsf(ph - 0.5f);
        case wdsp::L_SAW: return 2.0f * ph - 1.0f;
        case wdsp::L_SQR: return ph < 0.5f ? 1.0f : -1.0f;
        case wdsp::L_SH:  return r1;
        default: { float t = ph * ph * (3.0f - 2.0f * ph); return r0 + (r1 - r0) * t; }
    }
}

static void applyCtrl(int dest, float amt, float& l1d, float& l2d, float& cut, float& res, float& drv) {
    switch (dest) {
        case CD_L1AMT:  l1d += amt; break;
        case CD_L2AMT:  l2d += amt; break;
        case CD_CUTOFF: cut += amt * 48.0f; break;
        case CD_RESO:   res += amt * 0.5f; break;
        case CD_DRIVE:  drv += amt; break;
    }
}

static void cookPart(int pi, int n) {
    const int16_t* p = part[pi].p;
    PartRT& rt = RT[pi];
    wdsp::PartDSP& d = PD[pi];
    float bpm = TM.bpm > 1.0f ? TM.bpm : (float)gp[G_BPM];

    d.o1Wave   = (uint8_t)p[P_O1WAVE];
    d.o2Wave   = (uint8_t)p[P_O2WAVE];
    d.o1Pw     = p[P_O1PW] * 0.001f;
    d.o1Lvl    = p[P_O1LVL] * 0.001f;
    d.o2Lvl    = p[P_O2LVL] * 0.001f;
    d.subLvl   = p[P_SUBLVL] * 0.001f;
    d.noiseLvl = p[P_NOISE] * 0.001f;
    d.o2Semi   = (float)p[P_O2SEMI] + p[P_O2FINE] * 0.01f;
    d.pmSrc    = (uint8_t)p[P_PMSRC];
    d.pmDst    = (uint8_t)p[P_PMDST];
    { float a = p[P_PMAMT] * 0.001f; d.pmAmt = a * fabsf(a); }
    d.fType    = (uint8_t)p[P_FTYPE];
    { float a = p[P_FENV] * 0.001f; d.fEnvAmt = a * fabsf(a) * 84.0f; }
    d.keyTrk   = p[P_FKEY] * 0.001f;
    d.velToF   = p[P_FVEL] * 0.036f;
    d.aA = wdsp::attCoef(mapTime(p[P_AA]));
    d.aD = wdsp::envCoef(mapTime(p[P_AD]));
    d.aS = p[P_AS] * 0.001f;
    d.aR = wdsp::envCoef(mapTime(p[P_AR]));
    d.fA = wdsp::attCoef(mapTime(p[P_FA]));
    d.fD = wdsp::envCoef(mapTime(p[P_FD]));
    d.fS = p[P_FS] * 0.001f;
    d.fR = wdsp::envCoef(mapTime(p[P_FR]));
    d.velAmp = p[P_VELAMP] * 0.001f;
    { float l = p[P_LEVEL] * 0.001f; d.level = l * l * 1.5f; }
    d.pan   = p[P_PAN] * 0.001f;
    d.drift = p[P_DRIFT] * 0.001f;
    { float g = mapGlide(p[P_GLIDE]);
      d.glideCoef = (p[P_GLIDE] == 0) ? 1.0f : 1.0f - expf(-(float)wdsp::SUB_BLOCK * 4.6f / (g * SR)); }

    // LFO1 (per voice)
    d.l1Wave = (uint8_t)p[P_L1WAVE];
    d.l1Dest = (uint8_t)p[P_L1DEST];
    d.l1KeySync = (uint8_t)p[P_L1KEY];
    float hz1 = p[P_L1SYNC] ? (bpm / 60.0f) / divBeats((uint8_t)(p[P_L1SYNC] - 1)) : mapLfoHz(p[P_L1RATE]);
    d.l1Inc = hz1 / SR;
    d.l1FadeInc = (p[P_L1DELAY] == 0) ? 1.0f : (float)wdsp::SUB_BLOCK / (mapTime(p[P_L1DELAY]) * SR);

    // controllers
    float l1d = p[P_L1DEPTH] * 0.001f, l2d = p[P_L2DEPTH] * 0.001f;
    float cutAdd = 0.0f, resAdd = 0.0f, drvAdd = 0.0f;
    applyCtrl(p[P_MWDEST], p[P_MWAMT] * 0.001f * rt.mw, l1d, l2d, cutAdd, resAdd, drvAdd);
    applyCtrl(p[P_ATDEST], p[P_ATAMT] * 0.001f * rt.at, l1d, l2d, cutAdd, resAdd, drvAdd);
    l1d = wdsp::clampf(l1d, 0.0f, 1.0f);
    l2d = wdsp::clampf(l2d, 0.0f, 1.0f);
    d.l1Depth = l1d * l1d;

    // LFO2 (one per part)
    float hz2 = p[P_L2SYNC] ? (bpm / 60.0f) / divBeats((uint8_t)(p[P_L2SYNC] - 1)) : mapLfoHz(p[P_L2RATE]);
    rt.l2Phase += hz2 * (float)n / SR;
    if (rt.l2Phase >= 1.0f) {
        rt.l2Phase -= floorf(rt.l2Phase);
        rt.l2R0 = rt.l2R1;
        uint32_t r = rt.rng; r ^= r << 13; r ^= r >> 17; r ^= r << 5; rt.rng = r;
        rt.l2R1 = (float)(int32_t)r * 4.656613e-10f;
    }
    float lv2 = lfoWave((uint8_t)p[P_L2WAVE], rt.l2Phase, rt.l2R0, rt.l2R1);
    float l2sq = l2d * l2d;
    float l2 = lv2 * l2sq;

    d.modPitch = rt.bend * (float)p[P_BEND];
    d.modCut = cutAdd; d.modRes = resAdd; d.modPw = 0.0f; d.modAmp = 1.0f; d.modPan = 0.0f; d.modO2 = 0.0f;
    switch (p[P_L2DEST]) {
        case wdsp::MD_PITCH:  d.modPitch += l2 * 12.0f; break;
        case wdsp::MD_CUTOFF: d.modCut   += l2 * 48.0f; break;
        case wdsp::MD_PW:     d.modPw    += l2 * 0.45f; break;
        case wdsp::MD_AMP:    d.modAmp   *= 1.0f - l2sq * 0.5f * (1.0f - lv2); break;
        case wdsp::MD_PAN:    d.modPan   += l2; break;
        case wdsp::MD_OSC2:   d.modO2    += l2 * 12.0f; break;
        case wdsp::MD_RES:    d.modRes   += l2 * 0.5f; break;
    }

    // HOWL performance button: rising resonant sweep while held, snaps back on release
    float target = perf[PERF_HOWL] ? 1.0f : 0.0f;
    float rate = (target > rt.howl) ? (float)n / (1.8f * SR) : (float)n / (0.12f * SR);
    if (rt.howl < target) { rt.howl += rate; if (rt.howl > target) rt.howl = target; }
    else if (rt.howl > target) { rt.howl -= rate; if (rt.howl < target) rt.howl = target; }
    d.modCut += rt.howl * rt.howl * 54.0f;
    d.modRes += rt.howl * 0.42f;

    d.cutM  = mapCutM(p[P_CUTOFF]);
    d.res   = p[P_RESO] * 0.001f;
    d.drive = wdsp::clampf(p[P_FDRIVE] * 0.001f + drvAdd, 0.0f, 1.0f);

    // part tail: EQ + reverb send (SPACE macro scales the sends: 50 % = as programmed)
    if (rt.eqLo != p[P_EQLOW] || rt.eqHi != p[P_EQHIGH]) {
        rt.eqLo = p[P_EQLOW]; rt.eqHi = p[P_EQHIGH];
        TL[pi].setEq((float)rt.eqLo, (float)rt.eqHi);
    }
    float space = p[P_SPACE] / 500.0f;
    TL[pi].send = wdsp::clampf(p[P_REVSEND] * 0.001f * space, 0.0f, 1.5f);
}

static int16_t lastRev[6] = {-1, -1, -1, -1, -1, -1};
static int16_t lastCeil = 99;
static void cookGlobal() {
    const int16_t rv[6] = {gp[G_REVDECAY], gp[G_REVDAMP], gp[G_REVSIZE], gp[G_REVPRE], gp[G_REVWIDTH], gp[G_REVMOD]};
    if (memcmp(rv, lastRev, sizeof(rv)) != 0) {
        memcpy(lastRev, rv, sizeof(rv));
        reverb.setParams(mapDecay(rv[0]), rv[1] * 0.001f, rv[2] * 0.001f, mapPreMs(rv[3]), rv[4] * 0.001f, rv[5] * 0.001f);
    }
    reverb.setFreeze(perf[PERF_FREEZE]);
    master.satMode  = (uint8_t)gp[G_SATMODE];
    master.satDrive = gp[G_SATDRIVE] * 0.001f;
    master.satMix   = gp[G_SATMIX] * 0.001f;
    if (lastCeil != gp[G_CEIL]) { lastCeil = gp[G_CEIL]; master.ceiling = powf(10.0f, (float)lastCeil / 20.0f); }
    float v = gp[G_VOLUME] * 0.001f;
    master.volume = v * sqrtf(v);
}

// =====================================================================================
//  AUDIO CALLBACKS (run in ESP32Synth's audio task, core 1)
// =====================================================================================
static void voiceCb(Voice* vo, int32_t* L, int32_t* R, int n, int32_t, int32_t) {
    int idx = vo->cp[7];
    if (idx < 0 || idx >= WW_VOICES) { vo->active = false; return; }
    wdsp::VoiceDSP& v = V[idx];
    if (!wdsp::voiceRender(v, PD[v.part & 1], L, R, n)) {
        vo->currEnvVal = 0;
        vo->envState   = ENV_IDLE;
        vo->active     = false;
    }
}

static void tailCb(int32_t* L, int32_t* R, int n, int16_t* ep, int32_t*) {
    int pi = ep[0] & 1;
    if (n > WW_MAX_BLOCK) n = WW_MAX_BLOCK;
    TL[pi].process(L, R, n, sendL, sendR);
}

static void engineBlock(int n) {
    // events (MIDI, UI, BLE) - bounded so a flood can't stall audio
    Event e;
    for (int guard = 0; guard < 48 && xQueueReceive(evq, &e, 0) == pdTRUE; guard++) handle(e);

    samplesSinceClock += (uint32_t)n;
    if (gp[G_CLOCK] == 1) {
        TM.bpm = (midiClkSamples > 0.0f) ? (60.0f * SR) / (midiClkSamples * 24.0f) : (float)gp[G_BPM];
    } else {
        TM.bpm = (float)gp[G_BPM];
        tickAcc += (double)n * (double)TM.bpm * 96.0 / (60.0 * SR);
        int guard = 0;
        while (tickAcc >= 1.0 && guard++ < 64) { tickAcc -= 1.0; doTick(); }
    }

    bool st = perf[PERF_STUTTER];
    if (st && !lastStutter) {
        uint8_t div = (uint8_t)gp[G_STUTDIV];
        int len = (int)(divBeats(div) * 60.0f / (TM.bpm > 1.0f ? TM.bpm : 120.0f) * SR);
        stutter.trigger(len);
    } else if (!st && lastStutter) stutter.release();
    lastStutter = st;

    for (int pi = 0; pi < WW_PARTS; pi++) cookPart(pi, n);
    cookGlobal();

    for (int v = 0; v < WW_VOICES; v++) {
        TM.voiceLvl[v]  = V[v].active ? V[v].aEnv : 0.0f;
        TM.voicePart[v] = V[v].part;
        TM.voiceNote[v] = VM[v].key;
    }
    for (int pi = 0; pi < WW_PARTS; pi++) {
        TM.seqOn[pi] = RT[pi].seqOn; TM.latch[pi] = RT[pi].latch;
        TM.arpActive[pi] = RT[pi].arpOnN > 0; TM.heldCount[pi] = RT[pi].heldN;
    }
    TM.peakL = master.peakL; TM.peakR = master.peakR; TM.gr = master.gr;
}

static void masterCb(int32_t* L, int32_t* R, int n, int16_t*) {
    TM.blockSize = (uint16_t)n;
    if (n > WW_MAX_BLOCK) n = WW_MAX_BLOCK;
    const float k = 1.0f / 32768.0f;
    for (int i = 0; i < n; i++) { mixL[i] = (float)L[i] * k; mixR[i] = (float)R[i] * k; }
    reverb.process(sendL, sendR, mixL, mixR, n);
    memset(sendL, 0, (size_t)n * sizeof(float));
    memset(sendR, 0, (size_t)n * sizeof(float));
    stutter.process(mixL, mixR, n);
    master.process(mixL, mixR, n);
    for (int i = 0; i < n; i++) { L[i] = (int32_t)(mixL[i] * 32767.0f); R[i] = (int32_t)(mixR[i] * 32767.0f); }
    engineBlock(n);
}

// =====================================================================================
//  LIBRARY FX (core 0) - type changes re-allocate, so they must never run on core 1
// =====================================================================================
static int8_t   shColor[WW_PARTS] = {-1, -1}, shMod[WW_PARTS] = {-1, -1}, shComp = -1;
static bool     dlyInit[WW_PARTS] = {false, false};
static uint16_t dlyAllocMs = 340;

void fxService(bool force) {
    if (force) { shColor[0] = shColor[1] = shMod[0] = shMod[1] = shComp = -1; }
    float bpm = TM.bpm > 1.0f ? TM.bpm : (float)gp[G_BPM];
    for (int pi = 0; pi < WW_PARTS; pi++) {
        uint8_t bus = (uint8_t)(pi + 1);
        const int16_t* p = part[pi].p;
        float space = p[P_SPACE] / 500.0f;

        int c = p[P_COLOR];
        if (c != shColor[pi]) {
            if (c == CF_OFF)        synth.removeBusFX(bus, 0);
            else if (c == CF_CRUSH) synth.setBusBitcrush(bus, 0, 10, 2, 255);
            else                    synth.setBusOverdrive(bus, 0, 120, 160, 190, c == CF_FUZZ ? FX_OD_FUZZ : FX_OD_TUBE, 255);
            shColor[pi] = (int8_t)c;
        }
        int amt = p[P_COLAMT], tone = p[P_COLTONE];
        if (c == CF_DRIVE || c == CF_FUZZ) {
            synth.setBusFXParam(bus, 0, FX_OD_DRIVE, (int16_t)(20 + amt * 235 / 1000));
            synth.setBusFXParam(bus, 0, FX_OD_TONE,  (int16_t)(40 + tone * 215 / 1000));
            synth.setBusFXParam(bus, 0, FX_OD_LEVEL, (int16_t)((c == CF_FUZZ ? 150 : 220) - amt * 70 / 1000));
        } else if (c == CF_CRUSH) {
            synth.setBusFXParam(bus, 0, FX_CRUSH_BITS, (int16_t)(16 - amt * 13 / 1000));
            synth.setBusFXParam(bus, 0, FX_CRUSH_DOWNSAMPLE, (int16_t)(1 + (1000 - tone) * 23 / 1000));
        }

        int m = p[P_MODFX];
        if (m != shMod[pi]) {
            switch (m) {
                case MF_CHORUS:  synth.setBusChorus(bus, 1);  break;
                case MF_FLANGER: synth.setBusFlanger(bus, 1); break;
                case MF_PHASER:  synth.setBusPhaser(bus, 1);  break;
                default:         synth.removeBusFX(bus, 1);   break;
            }
            shMod[pi] = (int8_t)m;
        }
        int16_t rateC = (int16_t)(mapModHz(p[P_MODRATE]) * 100.0f);
        int16_t dep   = (int16_t)(p[P_MODDEPTH] * 255 / 1000);
        int16_t mix   = (int16_t)(p[P_MODMIX] * 230 / 1000);
        if (m == MF_CHORUS) {
            synth.setBusFXParam(bus, 1, FX_CHORUS_RATE, rateC);
            synth.setBusFXParam(bus, 1, FX_CHORUS_DEPTH, dep);
            synth.setBusFXParam(bus, 1, FX_CHORUS_DELAY_MS, 9);
            synth.setBusFXParam(bus, 1, FX_CHORUS_FEEDBACK, 25);
            synth.setBusFXParam(bus, 1, FX_CHORUS_MIX, mix);
            synth.setBusFXParam(bus, 1, FX_CHORUS_STEREO_PHASE, 150);
        } else if (m == MF_FLANGER) {
            synth.setBusFXParam(bus, 1, FX_FLANGER_RATE, rateC);
            synth.setBusFXParam(bus, 1, FX_FLANGER_DEPTH, dep);
            synth.setBusFXParam(bus, 1, FX_FLANGER_DELAY_MS10, 18);
            synth.setBusFXParam(bus, 1, FX_FLANGER_FEEDBACK, (int16_t)(60 + dep * 150 / 255));
            synth.setBusFXParam(bus, 1, FX_FLANGER_MIX, mix);
            synth.setBusFXParam(bus, 1, FX_FLANGER_STEREO_PHASE, 90);
        } else if (m == MF_PHASER) {
            synth.setBusFXParam(bus, 1, FX_PHASER_RATE, rateC);
            synth.setBusFXParam(bus, 1, FX_PHASER_DEPTH, dep);
            synth.setBusFXParam(bus, 1, FX_PHASER_FEEDBACK, (int16_t)(60 + dep / 2));
            synth.setBusFXParam(bus, 1, FX_PHASER_STAGES, 6);
            synth.setBusFXParam(bus, 1, FX_PHASER_MIX, mix);
            synth.setBusFXParam(bus, 1, FX_PHASER_STEREO_PHASE, 90);
        }

        if (!dlyInit[pi]) {
#ifdef WW_HOST_TEST
            dlyAllocMs = 1500;
#else
            dlyAllocMs = psramFound() ? 1500 : 250;     // no PSRAM: keep internal RAM for Bluetooth
#endif
            synth.setBusDelay(bus, 2, dlyAllocMs, 100, 100, true, 0);
            dlyInit[pi] = true;
            TM.delayCapMs = dlyAllocMs;
        }
        float ms = p[P_DLYSYNC] ? divBeats((uint8_t)(p[P_DLYSYNC] - 1)) * 60000.0f / bpm : mapDlyMs(p[P_DLYTIME]);
        while (ms > dlyAllocMs - 5 && ms > 40.0f) ms *= 0.5f;              // too long for the buffer: halve (stays in time)
        int fb = p[P_DLYFBK] * 235 / 1000;
        int dm = (int)(p[P_DLYMIX] * space * 0.15f);
        if (perf[PERF_THROW]) { if (dm < 170) dm = 170; fb = 228; }        // dub "throw"
        if (dm > 255) dm = 255;
        synth.setBusFXParam(bus, 2, FX_DELAY_TIME_MS, (int16_t)ms);
        synth.setBusFXParam(bus, 2, FX_DELAY_FEEDBACK, (int16_t)fb);
        synth.setBusFXParam(bus, 2, FX_DELAY_DAMP, (int16_t)(p[P_DLYDAMP] * 255 / 1000));
        synth.setBusFXParam(bus, 2, FX_DELAY_PINGPONG, p[P_DLYPP]);
        synth.setBusFXParam(bus, 2, FX_DELAY_MIX, (int16_t)dm);

        synth.setBusWidth(bus, (uint16_t)(p[P_WIDTH] * 512 / 1000));
    }

    int comp = gp[G_COMP];
    if ((comp > 0) != (shComp == 1)) {
        if (comp > 0) synth.setBusCompressor(0, 0, 200, 3, 8, 150, 0, 255);
        else          synth.removeBusFX(0, 0);
        shComp = comp > 0 ? 1 : 0;
    }
    if (comp > 0) {
        synth.setBusFXParam(0, 0, FX_COMP_THRESHOLD, (int16_t)(232 - comp * 112 / 1000));
        synth.setBusFXParam(0, 0, FX_COMP_RATIO, (int16_t)(2 + comp * 4 / 1000));
        synth.setBusFXParam(0, 0, FX_COMP_ATTACK_MS, 10);
        synth.setBusFXParam(0, 0, FX_COMP_RELEASE_MS, 160);
        synth.setBusFXParam(0, 0, FX_COMP_MAKEUP, (int16_t)(comp * 45 / 1000));
    }
}

// =====================================================================================
//  BEGIN
// =====================================================================================
static void* allocInternal(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
static void* allocPreferPsram(size_t n) {
    void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

bool begin() {
    wdsp::init(SR);
    for (int i = 0; i < NUM_GLOBAL_PARAMS; i++) gp[i] = GLOBAL_DEFS[i].defV;
    for (int pi = 0; pi < WW_PARTS; pi++) {
        initPart((uint8_t)pi); initPattern((uint8_t)pi);
        memset(&RT[pi], 0, sizeof(PartRT));
        RT[pi].monoKey = -1; RT[pi].seqKey = -1; RT[pi].step = 0xFF;
        RT[pi].rng = 0x9E3779B9u * (uint32_t)(pi + 3);
        RT[pi].eqLo = RT[pi].eqHi = 99;
        RT[pi].bend = 0.0f;
        octShift[pi] = 0;
    }
    for (int i = 0; i < PERF_COUNT; i++) perf[i] = false;
    memset(&TM, 0, sizeof(TM));
    TM.bpm = (float)gp[G_BPM];
    evq = xQueueCreate(192, sizeof(Event));

    for (int v = 0; v < WW_VOICES; v++) {
        wdsp::voiceInit(V[v], (uint32_t)(v * 7919 + 13));
        VM[v].part = 0; VM[v].key = 0; VM[v].flags = 0; VM[v].offset = 0.0f; VM[v].age = 0;
        synth.setCustomStereoWave((uint16_t)v, voiceCb);
        synth.setCustomParam((uint16_t)v, 7, (int16_t)v);
        synth.setEnv((uint16_t)v, 0, 0, 255, 0);       // library envelope = gate only; ours shapes the sound
        synth.setVoiceBus((uint16_t)v, 1);
    }
    TM.reverbOk  = reverb.begin(allocInternal);
#ifdef WW_HOST_TEST
    bool ps = true;
#else
    bool ps = psramFound();
#endif
    TM.stutterOk = stutter.begin(ps ? allocPreferPsram : allocInternal, ps ? (int)SR : (int)(SR / 5));
    for (int pi = 0; pi < WW_PARTS; pi++) cookPart(pi, 128);
    cookGlobal();

    synth.setBusFX(1, 3, FX_CUSTOM, tailCb); synth.setBusFXParam(1, 3, 0, 0);
    synth.setBusFX(2, 3, FX_CUSTOM, tailCb); synth.setBusFXParam(2, 3, 0, 1);
    synth.setBusMix(1, 255);
    synth.setBusMix(2, 255);
    synth.setCustomStereoDSP(masterCb);
    synth.setMasterVolume(255);

    bool ok;
    if (PIN_I2S_MCLK >= 0) ok = synth.begin(PIN_I2S_BCK, PIN_I2S_WS, PIN_I2S_DOUT, PIN_I2S_MCLK, I2S_32BIT);
    else                   ok = synth.begin(PIN_I2S_BCK, PIN_I2S_WS, PIN_I2S_DOUT, I2S_32BIT);
    fxService(true);
    return ok;
}

} // namespace ww
