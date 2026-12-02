// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_ui.h : 84-style touch UI (LovyanGFX)
// =====================================================================================
#pragma once
#include <stdint.h>

namespace ui {

// Requests from other tasks (MIDI program change, BLE app) - executed by the UI task,
// because they touch flash / the display.
enum ReqType : uint8_t { RQ_LOAD = 1, RQ_SAVE, RQ_SELECT_PART, RQ_LOAD_PATTERN, RQ_SAVE_PATTERN, RQ_SAVE_SESSION };
struct Req { uint8_t type, part; int16_t slot; char name[13]; };
void request(const Req& r);

// boot sequence (called from setup(), before tasks start)
bool beginDisplay();
void splashSkull();                                       // skull image + glitch (~2.5 s)
void bootCardBegin();                                     // 84-style boot card with wordmark
void bootStep(const char* label, const char* result, bool ok, int pct);
void bootCardEnd();
void calibrateTouch(bool force);                          // runs if no calibration stored (or forced)

void begin();                                             // first page
void task(void*);                                         // UI loop (core 0)
void toast(const char* msg);                              // header message for ~1.5 s

extern volatile bool     bleConnected;
extern volatile uint32_t midiActivityMs;

} // namespace ui
