// =====================================================================================
//  THE WEREWOLF  -  Zombi SS
//  ww_dsp.h : the sound. Pure C++ float DSP (ESP32-S3 has a single-precision FPU).
//  No Arduino / ESP32Synth dependencies here, so it can be unit-tested on a PC.
//
//  Per voice:  OSC1 + OSC2 (PolyBLEP saw / pulse / tri / sine) + SUB + NOISE
//              -> drive -> filter (Moog ladder 24 / MS-20 / SVF LP12 / BP / HP)
//              -> analog-style exponential envelopes (amp + filter)
//              -> equal-power pan (unison spread)
//  Master:     FDN reverb, beat-repeat stutter, tape/tube saturator, limiter.
//
//  IMPORTANT: everything here runs inside ESP32Synth's audio task, which has a
//  4 KB stack. Never put big arrays on the stack in this file.
// =====================================================================================
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

namespace wdsp {

// ---------------------------------------------------------------- constants & enums
static const int   SUB_BLOCK = 16;          // modulation update period (samples)
static const float OUT_K     = 16000.0f;    // voice float 1.0 -> int32 bus units (bus full scale = 32768)

enum OscWave  : uint8_t { W_SAW = 0, W_SQR, W_TRI, W_SIN, W_COUNT };
enum FiltType : uint8_t { F_LADDER = 0, F_MS20, F_LP12, F_BP12, F_HP12, F_COUNT };
enum ModDest  : uint8_t { MD_PITCH = 0, MD_CUTOFF, MD_PW, MD_AMP, MD_PAN, MD_OSC2, MD_RES, MD_COUNT };
enum LfoWave  : uint8_t { L_SIN = 0, L_TRI, L_SAW, L_SQR, L_SH, L_RND, L_COUNT };
enum PmSrc    : uint8_t { PMS_OSC2 = 0, PMS_FENV, PMS_COUNT };
enum PmDst    : uint8_t { PMD_PITCH1 = 0, PMD_PW1, PMD_CUTOFF, PMD_COUNT };
enum EnvStage : uint8_t { ES_IDLE = 0, ES_ATT, ES_DEC, ES_REL };

// ---------------------------------------------------------------- tables / helpers
void  init(float sampleRate);               // build tables (call once before audio starts)
float sampleRate();

extern float SINE_T[1025];                   // one cycle, +1 guard
static const int   CUT_LUT_N   = 1121;       // 0..140 semis in 1/8 semi steps
static const float CUT_LUT_RES = 8.0f;
extern float CUT_G[CUT_LUT_N];               // g  = tan(pi f / fs)
extern float CUT_GL[CUT_LUT_N];              // G  = g / (1 + g)  (ladder one-pole gain)

static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// Fast 2^x (x roughly -60..60), ~1e-5 relative error.
static inline float fexp2(float x) {
    float fi = floorf(x);
    float f  = x - fi;
    float p  = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    union { float f; int32_t i; } u;
    u.f = p;
    u.i += ((int32_t)fi) << 23;
    return u.f;
}

// Pade tanh, exact enough for saturation, smooth and bounded.
static inline float ftanh(float x) {
    if (x > 3.0f)  return 1.0f;
    if (x < -3.0f) return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Division-free cubic soft clipper ~tanh (unity slope at 0, smooth knee, saturates at +-1 for |x|>=1.5)
static inline float fsat(float x) {
    float y = x * 0.6666667f;
    if (y > 1.0f) y = 1.0f; else if (y < -1.0f) y = -1.0f;
    return 1.5f * y - 0.5f * y * y * y;
}

static inline float sineTab(float phase01) {          // phase in [0,1)
    float idx = phase01 * 1024.0f;
    int   i   = (int)idx;
    float fr  = idx - (float)i;
    i &= 1023;
    return SINE_T[i] + fr * (SINE_T[i + 1] - SINE_T[i]);
}

static inline float polyblep(float t, float dt) {
    if (t < dt)            { float x = t / dt;          return x + x - x * x - 1.0f; }
    if (t > 1.0f - dt)     { float x = (t - 1.0f) / dt; return x * x + x + x + 1.0f; }
    return 0.0f;
}

static inline uint32_t xorshift(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static inline float    frand(uint32_t& s)    { return (float)(int32_t)xorshift(s) * 4.656613e-10f; } // -1..1

// pitch (MIDI semis) -> Hz
static inline float noteHz(float m) { return 440.0f * fexp2((m - 69.0f) * (1.0f / 12.0f)); }

// envelope time (seconds) -> per-sample coefficient (reaches ~1% of target in t)
float envCoef(float seconds);
// attack coefficient (overshoot target 1.25 -> reaches 1.0 in t)
float attCoef(float seconds);

// ---------------------------------------------------------------- per-part "cooked" values
// Written by the engine (audio thread) once per block, read by every voice of the part.
struct PartDSP {
    // oscillators
    uint8_t o1Wave = W_SAW, o2Wave = W_SAW;
    float   o1Pw = 0.5f;
    float   o1Lvl = 0.8f, o2Lvl = 0.0f, subLvl = 0.0f, noiseLvl = 0.0f;
    float   o2Semi = 0.0f;
    uint8_t pmSrc = PMS_OSC2, pmDst = PMD_CUTOFF;
    float   pmAmt = 0.0f;                   // -1..1
    // filter
    uint8_t fType = F_LADDER;
    float   cutM = 100.0f;                  // cutoff in semis (MIDI note domain), base + global mods
    float   res = 0.0f;                     // 0..1
    float   drive = 0.0f;                   // 0..1
    float   fEnvAmt = 0.0f;                 // semis
    float   keyTrk = 0.5f;                  // 0..1
    float   velToF = 0.0f;                  // semis at full velocity swing
    // envelopes (per-sample coefficients)
    float   aA = 0.5f, aD = 0.001f, aS = 1.0f, aR = 0.001f;
    float   fA = 0.5f, fD = 0.001f, fS = 0.0f, fR = 0.001f;
    float   velAmp = 0.5f;                  // 0..1 sensitivity
    float   level = 1.0f;                   // linear
    float   pan = 0.0f;                     // -1..1
    // LFO1 (per voice)
    uint8_t l1Wave = L_SIN, l1Dest = MD_PITCH, l1KeySync = 0;
    float   l1Inc = 0.0001f;                // cycles per sample
    float   l1Depth = 0.0f;                 // 0..1 (after curve, incl. wheel/aftertouch)
    float   l1FadeInc = 1.0f;               // fade-in increment per sub-block
    // global (per part) modulation, computed once per block
    float   modPitch = 0.0f;                // semis (bend + LFO2 pitch)
    float   modCut = 0.0f;                  // semis
    float   modRes = 0.0f;                  // add 0..1
    float   modPw = 0.0f;
    float   modAmp = 1.0f;                  // gain
    float   modPan = 0.0f;
    float   modO2 = 0.0f;                   // semis
    // voice behaviour
    float   glideCoef = 1.0f;               // per sub-block (1 = instant)
    float   drift = 0.0f;                   // 0..1
};

// ---------------------------------------------------------------- voice
struct VoiceDSP {
    uint8_t  part = 0;
    bool     gate = false;
    bool     active = false;
    float    note = 60.0f;      // target pitch (semis) incl. octave / chord / unison detune
    float    pitch = 60.0f;     // current pitch (glides toward note)
    float    vel = 0.8f;        // 0..1
    float    uniPan = 0.0f;     // -1..1 (unison spread position)
    float    slideCoef = -1.0f; // >=0 overrides the part glide (sequencer slide); <0 = use part glide
    // oscillators
    uint32_t ph1 = 0, ph2 = 0;
    uint8_t  subFlip = 0;
    uint32_t rng = 1;
    // envelopes
    float    aEnv = 0.0f, fEnv = 0.0f;
    uint8_t  aStage = ES_IDLE, fStage = ES_IDLE;
    // filter state
    float    s1 = 0, s2 = 0, s3 = 0, s4 = 0;
    // lfo
    float    l1Phase = 0.0f, l1Val = 0.0f, l1Fade = 1.0f, l1R0 = 0.0f, l1R1 = 0.0f;
    // analog drift
    float    driftV = 0.0f, driftStatic = 0.0f, cutStatic = 0.0f;
    // pan smoothing
    float    gL = 0.7071f, gR = 0.7071f;
    // telemetry for UI (written here, read by UI core)
    volatile float meter = 0.0f;
};

void voiceInit(VoiceDSP& v, uint32_t seed);
// Start/retrigger. Envelopes restart from their current level (click-free steals / legato).
void voiceNoteOn(VoiceDSP& v, const PartDSP& p, float note, float vel, bool retrigger, bool glide);
void voiceNoteOff(VoiceDSP& v);
// Render and ADD into L/R int32 buses. Returns false when the voice has fully finished.
bool voiceRender(VoiceDSP& v, const PartDSP& p, int32_t* L, int32_t* R, int n);

// ---------------------------------------------------------------- part bus tail (EQ + reverb send)
struct PartTail {
    float lowGain = 0.0f, highGain = 0.0f;  // linear extra gain (shelf = x + g*band)
    float send = 0.0f;                      // reverb send 0..1
    float lpL = 0, lpR = 0, hpLpL = 0, hpLpR = 0;
    float lpC = 0.026f, hpC = 0.33f;        // ~200 Hz / ~3 kHz one-pole coefficients
    void  setEq(float lowDb, float highDb);
    // in-place EQ; ADDs post-EQ * send into sendL/sendR (float, 1.0 = 32768 bus units)
    void  process(int32_t* L, int32_t* R, int n, float* sendL, float* sendR);
};

// ---------------------------------------------------------------- FDN reverb (8 lines)
class Reverb {
public:
    bool  begin(void* (*allocFn)(size_t));  // allocFn: internal-RAM allocator
    void  setParams(float decaySec, float damp01, float size01, float preMs, float width01, float mod01);
    void  setFreeze(bool f) { _freeze = f; }
    // in: send buffers (float, bus units / 32768). out: ADDED into outL/outR (float)
    void  process(const float* inL, const float* inR, float* outL, float* outR, int n);
    bool  ok() const { return _buf != nullptr; }
private:
    static const int NL = 8;
    int16_t* _buf = nullptr;
    int      _cap[NL] = {0}, _off[NL] = {0}, _w[NL] = {0};
    float    _len[NL] = {0}, _lenT[NL] = {0}, _g[NL] = {0}, _lp[NL] = {0};
    float*   _ap = nullptr;  int _apLen[4] = {0}, _apW[4] = {0}; int _apOff[4] = {0};
    int16_t* _pre = nullptr; int _preCap = 0, _preW = 0, _preLen = 1;
    float    _damp = 0.3f, _decay = 2.0f, _size = 0.6f, _width = 1.0f, _mod = 0.3f;
    float    _modPh = 0.0f;
    bool     _freeze = false;
    void     recomputeGains();
};

// ---------------------------------------------------------------- beat-repeat stutter
class Stutter {
public:
    bool begin(void* (*allocFn)(size_t), int maxSamples);
    void trigger(int loopSamples);          // start repeating the last loopSamples
    void release();
    bool active() const { return _active; }
    void process(float* L, float* R, int n);
private:
    int16_t* _buf = nullptr;                // interleaved L/R
    int      _cap = 0, _w = 0, _start = 0, _len = 0, _pos = 0;
    bool     _active = false, _releasing = false;
    float    _mix = 0.0f;                   // 0 = live, 1 = loop (crossfaded)
};

// ---------------------------------------------------------------- master chain
struct MasterState {
    // settings (written by engine)
    uint8_t satMode = 1;        // 0 off, 1 tape, 2 tube
    float   satDrive = 0.2f;    // 0..1
    float   satMix = 1.0f;
    float   ceiling = 0.95f;    // linear
    float   volume = 0.8f;      // linear target
    float   duckTarget = 1.0f;  // 0 = fade to silence (used around flash writes)
    // state
    float   vol = 0.0f;         // smoothed (starts at 0 -> fade-in at boot)
    float   duck = 1.0f;
    float   limGain = 1.0f;
    float   dcxL = 0, dcyL = 0, dcxR = 0, dcyR = 0;
    float   peakL = 0, peakR = 0;           // meters (decaying), read by UI
    float   gr = 0.0f;                      // limiter gain reduction 0..1, read by UI
    // scope ring (mono, decimated x4)
    int16_t scope[256];
    volatile uint16_t scopeW = 0;
    uint8_t scopeDec = 0;
    void process(float* L, float* R, int n);   // saturator -> DC block -> limiter -> volume -> meters
};

} // namespace wdsp
