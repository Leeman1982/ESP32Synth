// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_storage.h : patches, patterns, session (LittleFS)
//  The partition scheme must contain a SPIFFS-type partition (LittleFS uses it):
//  Tools > Partition Scheme > "Huge APP (3MB No OTA/1MB SPIFFS)"  (works on 4/8/16 MB boards)
//  FATFS-only schemes will NOT work.
// =====================================================================================
#pragma once
#include <stdint.h>
#include "ww_engine.h"

#define WW_PATCH_SLOTS   64
#define WW_PATTERN_SLOTS 16
#define WW_BOOT_SLOT_A    0      // MIDNIGHT   (factory bank)
#define WW_BOOT_SLOT_B   18      // LYCAN BASS (factory bank)

namespace store {

extern char     names[WW_PATCH_SLOTS][13];   // cached patch names ("" = empty slot)
extern uint16_t touchCal[8];
extern bool     touchCalValid;
extern uint8_t  macros[4];                   // part-param ids on HOME Q1..Q4
extern bool     mounted;

bool begin(void (*log)(const char*) = nullptr);   // mount, create factory bank on first boot
bool loadPatch(int slot, uint8_t part);            // slot -> engine part
bool savePatch(int slot, uint8_t part, const char* name);
bool slotUsed(int slot);
bool loadPattern(int slot, uint8_t part);
bool savePattern(int slot, uint8_t part);
bool saveSession();                                // everything playing right now
bool loadSession();
bool saveSettings();                               // touch calibration + macros
bool factoryReset();

} // namespace store
