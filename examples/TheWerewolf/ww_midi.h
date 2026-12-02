// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_midi.h : DIN MIDI (+ BLE-MIDI / USB-MIDI parsing)
// =====================================================================================
#pragma once
#include <stdint.h>

namespace midi {

void begin();
void task(void*);                                            // core 0: parse IN, flush engine OUT
void handleMessage(uint8_t st, uint8_t v1, uint8_t v2, uint8_t src);
void feedBleMidi(const uint8_t* data, int len);              // one BLE-MIDI characteristic write

} // namespace midi
