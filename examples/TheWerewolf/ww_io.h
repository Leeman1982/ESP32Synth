// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_io.h : 16 pots + 16 buttons through 2x CD74HC4067
// =====================================================================================
#pragma once
#include <stdint.h>

namespace io {

// ---- panel layout (mux channel = index, change POT_CH / BTN_CH in ww_io.cpp if you wire differently)
enum Pot : uint8_t {
    POT_CUTOFF = 0, POT_RESO, POT_FENV, POT_DRIVE,       // row 1: filter
    POT_A, POT_D, POT_S, POT_R,                          // row 2: envelope (AMP or FILTER, EG button)
    POT_LFORATE, POT_LFOAMT, POT_SPACE, POT_VOLUME,      // row 3: LFO1 rate/depth, FX macro, master
    POT_Q1, POT_Q2, POT_Q3, POT_Q4,                      // row 4: soft knobs under the screen
    POT_COUNT
};
enum Btn : uint8_t {
    BTN_SHIFT = 0, BTN_PART, BTN_PAGE, BTN_HOME,
    BTN_PREV, BTN_NEXT, BTN_OCTDN, BTN_OCTUP,
    BTN_PLAY, BTN_ARP, BTN_TAP, BTN_EG,
    BTN_STUTTER, BTN_THROW, BTN_HOWL, BTN_FREEZE,
    BTN_COUNT
};
enum EvKind : uint8_t { IN_POT = 0, IN_PRESS, IN_RELEASE, IN_LONG };
struct InEv { uint8_t kind, idx; int16_t val; };   // pot val 0..1000

void    begin();                 // pins + first scans (no events for initial pot positions)
void    task(void*);             // scanning loop (core 0)
bool    poll(InEv& e);           // UI task drains events
int16_t potPos(uint8_t pot);     // last smoothed position 0..1000
bool    held(uint8_t btn);

} // namespace io
