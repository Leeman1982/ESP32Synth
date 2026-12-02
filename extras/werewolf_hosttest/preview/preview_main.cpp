// Renders THE WEREWOLF UI pages to PPM screenshots (host). See build_preview.sh.
#include <Arduino.h>
#include "LovyanGFX.hpp"
#include "LittleFS.h"
#include "ESP32Synth.h"
#include "ww_engine.h"
#include "ww_ui.h"
#include "ww_storage.h"
#include "ww_io.h"
#include <stdio.h>
#include <deque>
#include <vector>
#include <string>

uint32_t* g_previewFB = nullptr;
uint32_t  g_millis = 1000;
fs::LittleFSFS LittleFS;
struct Q { std::deque<std::vector<uint8_t>> q; size_t item; };
QueueHandle_t xQueueCreate(int, size_t item) { Q* q = new Q(); q->item = item; return q; }
BaseType_t xQueueSend(QueueHandle_t h, const void* d, TickType_t) { Q* q = (Q*)h; q->q.emplace_back((const uint8_t*)d, (const uint8_t*)d + q->item); return 1; }
BaseType_t xQueueReceive(QueueHandle_t h, void* d, TickType_t) { Q* q = (Q*)h; if (q->q.empty()) return 0; memcpy(d, q->q.front().data(), q->item); q->q.pop_front(); return 1; }
void vTaskDelay(TickType_t t) { g_millis += t; }
void vTaskDelayUntil(TickType_t*, TickType_t t) { g_millis += t; }
TickType_t xTaskGetTickCount() { return g_millis; }
void* heap_caps_malloc(size_t n, unsigned) { return calloc(1, n); }

namespace ui { void previewSet(uint8_t, uint8_t, uint8_t, int8_t, int8_t); void previewStep(); void previewGhost(int, int16_t); void previewToast(const char*); }
extern ESP32Synth synth;

static std::string OUT = ".";
static void shot(const char* name) {
    std::string p = OUT + "/" + name + ".ppm";
    FILE* f = fopen(p.c_str(), "wb");
    fprintf(f, "P6 320 240 255\n");
    for (int i = 0; i < 320 * 240; i++) { uint32_t c = g_previewFB[i]; uint8_t rgb[3] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c}; fwrite(rgb, 1, 3, f); }
    fclose(f);
    printf("shot %s\n", name);
}
static void audio(int blocks) { int32_t L[128], R[128]; for (int i = 0; i < blocks; i++) { synth.render(L, R, 128); g_millis += 3; } }
static void steps(int n) { for (int i = 0; i < n; i++) { ui::previewStep(); g_millis += 10; } }

int main(int argc, char** argv) {
    if (argc > 1) OUT = argv[1];
    ui::beginDisplay();
    ui::splashSkull();                       shot("00_splash");
    ui::bootCardBegin();
    ui::bootStep("DISPLAY", "ILI9341 320x240", true, 8);
    store::begin(nullptr);
    ui::bootStep("STORAGE", "64 PATCH SLOTS", true, 22);
    ww::begin();
    ui::bootStep("DSP ENGINE", "8 VOICES 2 PARTS", true, 40);
    store::loadPatch(WW_BOOT_SLOT_A, 0); store::loadPatch(WW_BOOT_SLOT_B, 1); store::loadPattern(0, 1);
    { Event e = {EV_SEQ_ON, 1, 1, 0, SRC_UI}; ww::post(e); }
    ui::bootStep("SESSION", "FACTORY", true, 52);
    io::begin();
    ui::bootStep("PANEL", "16 POTS 16 KEYS", true, 62);
    ui::bootStep("MIDI DIN", "IN/OUT 31250", true, 72);
    ui::bootStep("BLUETOOTH", "WEREWOLF", true, 84);
    ui::bootStep("PCM5100A", "32BIT 48K LIVE", true, 92);
    ui::bootCardEnd();                       shot("01_bootcard");
    ui::begin();
    // play something so the scope, meters and voice "fangs" have data
    { Event e = {EV_TRANSPORT, 0, 1, 0, SRC_UI}; ww::post(e); }
    for (int n : {57, 60, 64}) ww::postNote(0, (uint8_t)n, 100, SRC_UI);
    audio(300);
    ui::previewSet(0, 0, 0, 0, -1); steps(6); audio(4); steps(3);          shot("02_home");
    ui::previewSet(1, 0, 0, 1, 5);  steps(4);                              shot("03_osc");
    ui::previewSet(1, 1, 0, 0, -1); steps(4);                              shot("04_voice");
    ui::previewSet(2, 0, 0, 0, 1);  ui::previewGhost(1, 300); steps(4); ui::previewToast("CUTOFF >> 1.44k"); steps(1); shot("05_filter");
    ui::previewSet(3, 0, 0, 0, -1); steps(4);                              shot("06_env");
    ui::previewSet(4, 0, 0, 0, -1); steps(4);                              shot("07_lfo1");
    ui::previewSet(5, 0, 0, 1, -1); steps(4);                              shot("08_fx");
    ui::previewSet(5, 2, 0, 0, -1); steps(4);                              shot("09_master");
    ui::previewSet(6, 0, 0, 0, -1); steps(4);                              shot("10_arp");
    ww::curPart = 1;
    ui::previewSet(6, 1, 0, 0, -1); audio(40); steps(6);                   shot("11_seq");
    ww::curPart = 0;
    ui::previewSet(7, 0, 0, 0, -1); steps(4);                              shot("12_xy");
    ui::previewSet(7, 1, 0, 0, -1); steps(4);                              shot("13_keys");
    ui::previewSet(0, 0, 1, 0, -1); steps(4);                              shot("14_patches");
    ui::previewSet(0, 0, 2, 0, -1); steps(4);                              shot("15_system");
    ui::previewSet(0, 0, 3, 0, -1); steps(4);                              shot("16_name");
    return 0;
}
