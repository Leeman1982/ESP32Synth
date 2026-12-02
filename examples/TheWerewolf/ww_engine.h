// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_engine.h
//  Two-part (A/B) engine on top of ESP32Synth. Everything time-critical (voice
//  allocation, arpeggiator, step sequencer, clock) runs INSIDE the audio task
//  (core 1), once per audio block. Other tasks talk to it through:
//     - post(Event)        : notes, controllers, transport, clock   (lock-free queue)
//     - setParam(...)      : parameter writes (int16, atomic on Xtensa)
//     - perf[] flags       : held performance buttons
// =====================================================================================
#pragma once
#include <stdint.h>
#include "ww_config.h"
#include "ww_params.h"

#define WW_PARTS     2
#define WW_SEQ_STEPS 16
#define PART_KB      0xFF     // "keyboard" events: routed by KB MODE (follow / layer / split)

// ---------------------------------------------------------------- sequencer data
enum : uint8_t { STEP_REST = 0xFF, STEP_TIE = 101 };
enum : uint8_t { SF_ACCENT = 1, SF_SLIDE = 2 };
struct SeqStep { uint8_t note, vel, gate, prob, flags; };      // gate 5..100 %, 101 = tie
struct Pattern { uint8_t len, div, swing, transpose; SeqStep st[WW_SEQ_STEPS]; };

// ---------------------------------------------------------------- events
enum EvType : uint8_t {
    EV_NOTE_ON = 0, EV_NOTE_OFF, EV_BEND, EV_MW, EV_AT, EV_SUSTAIN, EV_ALL_OFF, EV_PANIC,
    EV_CLOCK, EV_START, EV_STOP, EV_CONTINUE, EV_TRANSPORT, EV_LATCH, EV_SEQ_ON, EV_SEQ_REC,
    EV_OCTAVE
};
enum EvSrc : uint8_t { SRC_UI = 0, SRC_POT, SRC_MIDI, SRC_BLE, SRC_LOAD, SRC_ENGINE };
struct Event { uint8_t type, part, a, b, src; };

enum PerfId : uint8_t { PERF_STUTTER = 0, PERF_THROW, PERF_HOWL, PERF_FREEZE, PERF_COUNT };

namespace ww {

struct PartState {
    int16_t p[NUM_PART_PARAMS];
    char    name[13];
    int16_t slot;          // patch slot it came from (-1 = none)
    bool    edited;        // changed since load
};

extern PartState      part[WW_PARTS];
extern int16_t        gp[NUM_GLOBAL_PARAMS];
extern Pattern        pattern[WW_PARTS];
extern volatile uint8_t curPart;            // part selected on the panel (KB FOLLOW routes here)
extern volatile bool    perf[PERF_COUNT];   // held performance buttons
extern volatile int8_t  octShift[WW_PARTS]; // OCT -/+ buttons (live, not saved)

// ---------------------------------------------------------------- lifecycle (core 0)
bool begin();                 // builds tables, configures ESP32Synth, starts I2S. Call once in setup().
void fxService(bool force = false);   // apply library bus-FX settings; call every ~25 ms from a core-0 task
// Fade the output to silence and back. Flash writes stall BOTH cores on ESP32; ducking first means the
// I2S DMA repeats silence instead of buzzing. Usage: duck(true); <wait 25 ms>; write; duck(false);
void duck(bool on);

// ---------------------------------------------------------------- control API (any core-0 task)
void    post(const Event& e);
void    postNote(uint8_t partOrKb, uint8_t note, uint8_t vel, uint8_t src);   // vel 0 = off
void    setParam(uint8_t scope, uint8_t id, int16_t v, uint8_t src);          // scope SC_A/SC_B/SC_GLOBAL
int16_t getParam(uint8_t scope, uint8_t id);
void    loadPart(uint8_t pi, const int16_t* vals, int count, const char* name, int16_t slot);
void    initPart(uint8_t pi);                                                 // INIT patch
void    initPattern(uint8_t pi);

// change tracking: consumer 0 = UI, 1 = BLE.  forEachDirty clears as it reports.
enum : uint8_t { DIRTY_UI = 0, DIRTY_BLE = 1 };
void markDirty(uint8_t scope, uint8_t id, uint8_t src);
void forEachDirty(uint8_t consumer, void (*cb)(uint8_t scope, uint8_t id, void* ctx), void* ctx);
void markAllDirty(uint8_t consumer);

// MIDI bytes produced by the engine (arp/seq notes, clock). Consumer: MIDI task.
int  midiOutPop(uint8_t* buf, int max);

// ---------------------------------------------------------------- telemetry (read-only for UI/BLE)
struct Telemetry {
    float    voiceLvl[WW_VOICES];
    uint8_t  voicePart[WW_VOICES];
    uint8_t  voiceNote[WW_VOICES];
    uint8_t  seqStep[WW_PARTS];
    bool     seqOn[WW_PARTS];
    bool     latch[WW_PARTS];
    bool     arpActive[WW_PARTS];
    uint8_t  heldCount[WW_PARTS];
    bool     playing;
    bool     recording;
    uint8_t  recPart;
    uint8_t  recStep;
    uint32_t beats;          // quarter notes since start (for UI blink)
    uint32_t ticks;          // 96 PPQN
    float    bpm;            // effective (internal or measured MIDI clock)
    float    peakL, peakR, gr;
    uint16_t blockSize;      // audio block the library is running (expect 128)
    bool     reverbOk, stutterOk;
    uint16_t delayCapMs;
};
const Telemetry& telem();
float          cpuLoad();          // audio core DSP load, 0..100 %
const int16_t* scopeBuf();          // 256 samples ring
uint16_t       scopePos();

} // namespace ww
