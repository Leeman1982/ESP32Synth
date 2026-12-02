// Host-side mock of the bits of Arduino / FreeRTOS / ESP32Synth that ww_engine.cpp uses.
// Mirrors ESP32Synth's render order: voices -> bus FX chain (custom tail only) -> bus mix -> master DSP.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <deque>
#include <vector>

#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT     2
#define MALLOC_CAP_SPIRAM   4
inline void* heap_caps_malloc(size_t n, int) { return calloc(1, n); }
inline bool psramFound() { return true; }

typedef void* QueueHandle_t;
#define pdTRUE 1
struct HostQ { std::deque<std::vector<uint8_t>> q; size_t item; size_t cap; };
inline QueueHandle_t xQueueCreate(int len, size_t item) { auto* h = new HostQ(); h->item = item; h->cap = len; return h; }
inline int xQueueSend(QueueHandle_t q, const void* d, int) { auto* h = (HostQ*)q; if (h->q.size() >= h->cap) return 0;
    std::vector<uint8_t> v((const uint8_t*)d, (const uint8_t*)d + h->item); h->q.push_back(v); return 1; }
inline int xQueueReceive(QueueHandle_t q, void* d, int) { auto* h = (HostQ*)q; if (h->q.empty()) return 0;
    memcpy(d, h->q.front().data(), h->item); h->q.pop_front(); return 1; }

enum EnvState : uint8_t { ENV_IDLE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE };
enum I2S_Depth : uint8_t { I2S_16BIT, I2S_32BIT };
enum FXType : uint8_t { FX_NONE = 0, FX_CUSTOM = 1, FX_OVERDRIVE, FX_CHORUS, FX_FLANGER, FX_PHASER, FX_DELAY, FX_REVERB, FX_FILTER, FX_COMPRESSOR, FX_BITCRUSHER };
enum { FX_OD_SOFT = 0, FX_OD_TUBE = 1, FX_OD_FUZZ = 2 };
enum { FX_OD_DRIVE = 0, FX_OD_TONE, FX_OD_LEVEL, FX_OD_MODE, FX_OD_MIX };
enum { FX_CHORUS_RATE = 0, FX_CHORUS_DEPTH, FX_CHORUS_DELAY_MS, FX_CHORUS_FEEDBACK, FX_CHORUS_MIX, FX_CHORUS_STEREO_PHASE };
enum { FX_FLANGER_RATE = 0, FX_FLANGER_DEPTH, FX_FLANGER_DELAY_MS10, FX_FLANGER_FEEDBACK, FX_FLANGER_MIX, FX_FLANGER_STEREO_PHASE };
enum { FX_PHASER_RATE = 0, FX_PHASER_DEPTH, FX_PHASER_FEEDBACK, FX_PHASER_STAGES, FX_PHASER_MIX, FX_PHASER_STEREO_PHASE };
enum { FX_DELAY_TIME_MS = 0, FX_DELAY_FEEDBACK, FX_DELAY_DAMP, FX_DELAY_PINGPONG, FX_DELAY_MIX };
enum { FX_COMP_THRESHOLD = 0, FX_COMP_RATIO, FX_COMP_ATTACK_MS, FX_COMP_RELEASE_MS, FX_COMP_MAKEUP, FX_COMP_MIX };
enum { FX_CRUSH_BITS = 0, FX_CRUSH_DOWNSAMPLE, FX_CRUSH_MIX };

struct Voice { bool active; EnvState envState; uint32_t currEnvVal; int16_t cp[8]; uint8_t targetBus; };
typedef void (*SynthCustomStereoWaveCallback)(Voice*, int32_t*, int32_t*, int, int32_t, int32_t);
typedef void (*SynthCustomStereoFXCallback)(int32_t*, int32_t*, int, int16_t*, int32_t*);
typedef void (*SynthStereoDSPCallback)(int32_t*, int32_t*, int, int16_t*);

class ESP32Synth {
public:
    static const int NV = 80, NB = 4;
    Voice vo[NV] = {};
    SynthCustomStereoWaveCallback wcb[NV] = {};
    SynthCustomStereoFXCallback fxcb[NB][4] = {};
    int16_t ep[NB][4][8] = {};
    SynthStereoDSPCallback dsp = nullptr;
    int fxType[NB][4] = {};
    int32_t busL[NB][512], busR[NB][512];
    int noteOns = 0;
    bool isVoiceActive(uint16_t v) { return vo[v].active; }
    void setVoiceBus(uint16_t v, uint8_t b) { vo[v].targetBus = b; }
    void noteOn(uint16_t v, uint32_t, uint16_t) { vo[v].active = true; vo[v].envState = ENV_DECAY; noteOns++; }
    void setCustomStereoWave(uint16_t v, SynthCustomStereoWaveCallback cb) { wcb[v] = cb; }
    void setCustomParam(uint16_t v, uint8_t i, int16_t val) { vo[v].cp[i] = val; }
    void setEnv(uint16_t, uint16_t, uint16_t, uint8_t, uint16_t) {}
    void setBusFX(uint8_t b, uint8_t s, FXType t, SynthCustomStereoFXCallback cb) { fxType[b][s] = t; fxcb[b][s] = cb; }
    void setBusFXParam(uint8_t b, uint8_t s, uint8_t p, int16_t v) { ep[b][s][p] = v; }
    void setBusMix(uint8_t, uint8_t) {}
    void setCustomStereoDSP(SynthStereoDSPCallback cb) { dsp = cb; }
    void setMasterVolume(uint16_t) {}
    bool begin(int, int, int, I2S_Depth) { return true; }
    bool begin(int, int, int, int, I2S_Depth) { return true; }
    void removeBusFX(uint8_t b, uint8_t s) { fxType[b][s] = 0; }
    void setBusBitcrush(uint8_t b, uint8_t s, uint8_t, uint8_t, uint8_t) { fxType[b][s] = FX_BITCRUSHER; }
    void setBusOverdrive(uint8_t b, uint8_t s, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t) { fxType[b][s] = FX_OVERDRIVE; }
    void setBusChorus(uint8_t b, uint8_t s) { fxType[b][s] = FX_CHORUS; }
    void setBusFlanger(uint8_t b, uint8_t s) { fxType[b][s] = FX_FLANGER; }
    void setBusPhaser(uint8_t b, uint8_t s) { fxType[b][s] = FX_PHASER; }
    void setBusDelay(uint8_t b, uint8_t s, uint16_t, uint8_t, uint8_t, bool, uint8_t) { fxType[b][s] = FX_DELAY; }
    void setBusWidth(uint8_t, uint16_t) {}
    void setBusCompressor(uint8_t b, uint8_t s, uint8_t, uint8_t, uint16_t, uint16_t, uint8_t, uint8_t) { fxType[b][s] = FX_COMPRESSOR; }
    float getCPULoad() { return 0; }
    // one audio block, same order as ESP32Synth::render (stereo build)
    void render(int32_t* outL, int32_t* outR, int n) {
        for (int b = 0; b < NB; b++) { memset(busL[b], 0, n * 4); memset(busR[b], 0, n * 4); }
        for (int v = 0; v < NV; v++) {
            if (!vo[v].active || !wcb[v]) continue;
            uint8_t b = vo[v].targetBus;
            wcb[v](&vo[v], busL[b], busR[b], n, 0, 0);
        }
        for (int b = 1; b < NB; b++) {
            for (int s = 0; s < 4; s++) if (fxType[b][s] == FX_CUSTOM && fxcb[b][s]) fxcb[b][s](busL[b], busR[b], n, ep[b][s], nullptr);
            for (int i = 0; i < n; i++) { busL[0][i] += busL[b][i]; busR[0][i] += busR[b][i]; }
        }
        if (dsp) dsp(busL[0], busR[0], n, nullptr);
        memcpy(outL, busL[0], n * 4); memcpy(outR, busR[0], n * 4);
    }
};
