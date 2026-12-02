// Host test for THE WEREWOLF engine: renders presets + feature scenarios to WAV and checks sanity.
// Build:  g++ -O2 -std=gnu++17 -DWW_HOST_TEST -I. -I../../examples/TheWerewolf test_main.cpp
//         ../../examples/TheWerewolf/ww_engine.cpp ../../examples/TheWerewolf/ww_dsp.cpp ../../examples/TheWerewolf/ww_params.cpp -o wwtest
#include "host_platform.h"
#include "ww_engine.h"
#include "ww_dsp.h"
#include "ww_presets.h"
#include <stdio.h>
#include <math.h>
#include <chrono>
#include <string>
#include <functional>

extern ESP32Synth synth;
static const int BLK = 128;
static std::string OUTDIR = ".";

struct Stats { double peak = 0, sumsq = 0, dc = 0; long n = 0, nan = 0, clip = 0; double usPerBlock = 0; int maxVoices = 0; };

static void writeWav(const std::string& path, const std::vector<int16_t>& lr) {
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return;
    uint32_t dataBytes = lr.size() * 2, sr = 48000, br = sr * 4;
    fwrite("RIFF", 1, 4, f); uint32_t c = 36 + dataBytes; fwrite(&c, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    uint32_t s16 = 16; uint16_t fmt = 1, ch = 2, ba = 4, bits = 16;
    fwrite(&s16, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&dataBytes, 4, 1, f);
    fwrite(lr.data(), 2, lr.size(), f); fclose(f);
}

// Render `seconds`, calling script(blockIndex) before every block.
static Stats render(const std::string& name, float seconds, std::function<void(int)> script, bool wav = true) {
    Stats st; std::vector<int16_t> out; int32_t L[BLK], R[BLK];
    int blocks = (int)(seconds * 48000 / BLK);
    double us = 0;
    for (int b = 0; b < blocks; b++) {
        script(b);
        auto t0 = std::chrono::high_resolution_clock::now();
        synth.render(L, R, BLK);
        auto t1 = std::chrono::high_resolution_clock::now();
        us += std::chrono::duration<double, std::micro>(t1 - t0).count();
        int act = 0; for (int v = 0; v < WW_VOICES; v++) if (synth.vo[v].active) act++;
        if (act > st.maxVoices) st.maxVoices = act;
        ww::fxService(false);
        for (int i = 0; i < BLK; i++) {
            for (int c = 0; c < 2; c++) {
                int32_t s = c ? R[i] : L[i];
                double x = s / 32768.0;
                if (std::isnan(x)) st.nan++;
                if (fabs(x) > st.peak) st.peak = fabs(x);
                if (abs(s) >= 32700) st.clip++;
                st.sumsq += x * x; st.dc += x; st.n++;
                out.push_back((int16_t)std::max(-32767, std::min(32767, s)));
            }
        }
    }
    st.usPerBlock = us / blocks;
    if (wav) writeWav(OUTDIR + "/" + name + ".wav", out);
    double rms = sqrt(st.sumsq / st.n);
    printf("%-16s peak %6.3f  rms %6.3f (%5.1f dBFS)  dc %+7.4f  clip %5ld  nan %ld  voices %d  %.1f us/blk (%.1f%% of 2.67ms)\n",
           name.c_str(), st.peak, rms, 20 * log10(rms + 1e-9), st.dc / st.n, st.clip, st.nan, st.maxVoices,
           st.usPerBlock, st.usPerBlock / 2666.7 * 100);
    return st;
}

static void loadPreset(int pi, int idx) {
    int16_t v[NUM_PART_PARAMS]; presetToValues(FACTORY[idx], v);
    ww::loadPart(pi, v, NUM_PART_PARAMS, FACTORY[idx].name, idx);
}
static void silence(float s) { render("_silence", s, [](int) {}, false); }

int main(int argc, char** argv) {
    if (argc > 1) OUTDIR = argv[1];
    if (!ww::begin()) { printf("begin failed\n"); return 1; }
    printf("voices %d, part params %d, global params %d, preset count %d\n", WW_VOICES, NUM_PART_PARAMS, NUM_GLOBAL_PARAMS, FACTORY_COUNT);
    int fails = 0;
    auto check = [&](const Stats& s, const char* what, double minRms = 0.005) {
        double rms = sqrt(s.sumsq / s.n);
        if (s.nan || rms < minRms || s.clip > 50 || fabs(s.dc / s.n) > 0.02) { printf("   ^^^ FAIL (%s)\n", what); fails++; }
    };

    // ---- every preset: a 3-note chord held 1.6 s, released, 1.4 s tail
    for (int i = 0; i < FACTORY_COUNT; i++) {
        ww::curPart = 0;
        loadPreset(0, i);
        ww::part[0].p[P_ARPON] = 0;                    // arp presets tested separately
        std::string nm = FACTORY[i].name; for (auto& ch : nm) if (ch == ' ') ch = '_';
        bool mono = ww::part[0].p[P_MODE] != VM_POLY;
        Stats s = render("preset_" + nm, 3.0f, [&](int b) {
            if (b == 2)  { ww::postNote(PART_KB, mono ? 45 : 57, 100, SRC_UI); if (!mono) { ww::postNote(PART_KB, 60, 90, SRC_UI); ww::postNote(PART_KB, 64, 90, SRC_UI); } }
            if (b == 200 && mono) { ww::postNote(PART_KB, 52, 110, SRC_UI); }
            if (b == 600) { for (int n : {45, 52, 57, 60, 64}) ww::postNote(PART_KB, n, 0, SRC_UI); }
        });
        check(s, FACTORY[i].name);
        silence(3.0f);
        int act = 0; for (int v = 0; v < WW_VOICES; v++) if (synth.vo[v].active) act++;
        if (act) { printf("   ^^^ FAIL: %d voices still active after release\n", act); fails++; }
    }

    // ---- filter types sweep at max resonance (stability)
    for (int ft = 0; ft < 5; ft++) {
        ww::initPart(0); ww::part[0].p[P_FTYPE] = ft; ww::part[0].p[P_RESO] = 1000; ww::part[0].p[P_FDRIVE] = 800;
        Stats s = render(std::string("filter_") + EN_FILT[ft], 2.0f, [&](int b) {
            ww::part[0].p[P_CUTOFF] = (int16_t)(b * 1000 / 750);
            if (b == 1) ww::postNote(PART_KB, 48, 127, SRC_UI);
            if (b == 700) ww::postNote(PART_KB, 48, 0, SRC_UI);
        });
        check(s, "filter sweep");
        silence(2.5f);
    }

    // ---- arp (OUTRUN BASS) on part A, 4 s
    loadPreset(0, 21);
    { Stats s = render("arp_outrun", 4.0f, [&](int b) {
        if (b == 2)   { ww::postNote(PART_KB, 45, 100, SRC_UI); ww::postNote(PART_KB, 48, 100, SRC_UI); ww::postNote(PART_KB, 52, 100, SRC_UI); }
        if (b == 1300){ for (int n : {45, 48, 52}) ww::postNote(PART_KB, n, 0, SRC_UI); }
      }); check(s, "arp"); }
    silence(2.0f);

    // ---- sequencer on part B (demo pattern) + part A pad, with stutter, howl, freeze
    loadPreset(0, 1); loadPreset(1, 20);
    demoPattern(ww::pattern[1]);
    { Event e = {EV_SEQ_ON, 1, 1, 0, SRC_UI}; ww::post(e); }
    { Stats s = render("seq_perf", 12.0f, [&](int b) {
        if (b == 2)    { Event e = {EV_TRANSPORT, 0, 1, 0, SRC_UI}; ww::post(e); ww::postNote(0, 57, 80, SRC_UI); ww::postNote(0, 60, 80, SRC_UI); ww::postNote(0, 64, 80, SRC_UI); }
        if (b == 1100) ww::perf[PERF_STUTTER] = true;
        if (b == 1500) ww::perf[PERF_STUTTER] = false;
        if (b == 1900) ww::perf[PERF_HOWL] = true;
        if (b == 2700) ww::perf[PERF_HOWL] = false;
        if (b == 3000) { ww::perf[PERF_FREEZE] = true; for (int n : {57, 60, 64}) ww::postNote(0, n, 0, SRC_UI); }
        if (b == 3700) { Event e = {EV_TRANSPORT, 0, 0, 0, SRC_UI}; ww::post(e); }
        if (b == 4200) ww::perf[PERF_FREEZE] = false;
      }); check(s, "seq+perf"); }
    silence(3.0f);
    int act = 0; for (int v = 0; v < WW_VOICES; v++) if (synth.vo[v].active) act++;
    if (act) { printf("FAIL: %d voices stuck after seq test\n", act); fails++; }

    // ---- voice stealing: 12 rapid notes on 8 voices, sustain pedal, panic
    loadPreset(0, 0);
    { Stats s = render("steal_sustain", 4.0f, [&](int b) {
        if (b < 240 && b % 20 == 2) ww::postNote(PART_KB, 48 + (b / 20) * 3, 100, SRC_UI);
        if (b == 1) { Event e = {EV_SUSTAIN, PART_KB, 127, 0, SRC_MIDI}; ww::post(e); }
        if (b == 260) { for (int k = 0; k < 12; k++) ww::postNote(PART_KB, 48 + k * 3, 0, SRC_UI); }
        if (b == 700) { Event e = {EV_SUSTAIN, PART_KB, 0, 0, SRC_MIDI}; ww::post(e); }
      }); check(s, "steal"); }
    silence(3.5f);
    act = 0; for (int v = 0; v < WW_VOICES; v++) if (synth.vo[v].active) act++;
    if (act) { printf("FAIL: %d voices stuck after sustain test\n", act); fails++; }

    // ---- worst-case CPU: 8 voices, unison, poly-mod to cutoff, MS-20, all FX
    ww::initPart(0); ww::part[0].p[P_FTYPE] = 1; ww::part[0].p[P_PMAMT] = 500; ww::part[0].p[P_NOISE] = 200; ww::part[0].p[P_SUBLVL] = 300;
    ww::part[0].p[P_UNISON] = 2;
    { Stats s = render("cpu_worst", 3.0f, [&](int b) { if (b == 1) for (int n : {48, 55, 60, 64}) ww::postNote(PART_KB, n, 100, SRC_UI);
                                                       if (b == 1000) for (int n : {48, 55, 60, 64}) ww::postNote(PART_KB, n, 0, SRC_UI); });
      check(s, "cpu"); }

    printf("\nblock size seen by engine: %d   midi bytes queued: ", ww::telem().blockSize);
    uint8_t mb[512]; int nmb = ww::midiOutPop(mb, 512); printf("%d\n", nmb);
    printf("%s (%d failures)\n", fails ? "FAILED" : "ALL OK", fails);
    return fails ? 1 : 0;
}
