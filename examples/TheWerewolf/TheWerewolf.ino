/* =====================================================================================
      ████  THE WEREWOLF  ████        a ZOMBI SS performance synthesizer
      ESP32-S3 + ESP32Synth  ·  2 parts x 8 voices  ·  32-bit PCM5100A  ·  3.2" touch
   =====================================================================================

   ARDUINO IDE SETUP  (Tools menu)
     Board ............ "ESP32S3 Dev Module"   (arduino-esp32 core 3.3.x)
     CPU Frequency .... 240 MHz
     Flash Size ....... match your board (8MB / 16MB)
     PSRAM ............ "OPI PSRAM" for N8R8/N16R8 boards, "QSPI PSRAM" for N8R2
     Partition Scheme . "Huge APP (3MB No OTA/1MB SPIFFS)"
     USB CDC On Boot .. Enabled (Serial monitor over the "USB" port) - optional
   LIBRARIES
     ESP32Synth (this repo) · LovyanGFX (Library Manager, >= 1.1.12)
     BLE / LittleFS / USB come with the ESP32 core.
   LATENCY
     build_opt.h (next to this file) compiles ESP32Synth with 128-sample audio blocks
     (128 x 3 DMA buffers = 8 ms). The boot screen warns if that did not take effect.

   CORES
     core 1 : ESP32Synth audio task -> voices, FX, arp, sequencer, clock (ww_engine.cpp)
     core 0 : UI (display/touch), pots+buttons scan, MIDI, Bluetooth

   FILES
     ww_config.h   pins + feature switches       ww_dsp.*      oscillators/filters/reverb
     ww_params.*   the parameter table           ww_engine.*   parts, voices, arp, seq
     ww_presets.h  factory sounds                ww_storage.*  patches (LittleFS)
     ww_io.*       pots/buttons (2x 4067 mux)    ww_midi.*     DIN / BLE / USB MIDI
     ww_ble.*      Bluetooth app + BLE-MIDI      ww_ui.*       84-style touch UI
     ww_gfx.h      display driver config         ww_assets.h   splash / wordmark bitmaps
   ===================================================================================== */
#include "ww_config.h"
#include "ww_engine.h"
#include "ww_storage.h"
#include "ww_io.h"
#include "ww_midi.h"
#include "ww_ble.h"
#include "ww_ui.h"

static void bootLog(const char* msg) { Serial.println(msg); }

#if WW_RGB_LED_PIN >= 0
static void ledTask(void*) {
    uint32_t lastBeat = 0;
    for (;;) {
        const ww::Telemetry& t = ww::telem();
        if (t.playing && t.beats != lastBeat) {
            lastBeat = t.beats;
            bool one = (t.beats & 3) == 0;
            rgbLedWrite(WW_RGB_LED_PIN, one ? 60 : 0, one ? 0 : 30, one ? 25 : 30);
            vTaskDelay(pdMS_TO_TICKS(60));
            rgbLedWrite(WW_RGB_LED_PIN, 0, 0, 0);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
#endif

void setup() {
    Serial.begin(115200);
    if (PIN_DAC_MUTE >= 0) { pinMode(PIN_DAC_MUTE, OUTPUT); digitalWrite(PIN_DAC_MUTE, LOW); }   // no power-on pop

    bool disp = ui::beginDisplay();
    if (disp) { ui::splashSkull(); ui::bootCardBegin(); }
    else Serial.println("WEREWOLF: display init failed - check TFT wiring");
    ui::bootStep("DISPLAY", "ILI9341 320x240", disp, 8);

    bool fs = store::begin(bootLog);
    ui::bootStep("STORAGE", fs ? "64 PATCH SLOTS" : "LITTLEFS FAIL", fs, 22);

    bool audio = ww::begin();
    char b[32];
    snprintf(b, sizeof(b), "%d VOICES 2 PARTS", WW_VOICES);
    ui::bootStep("DSP ENGINE", audio ? b : "I2S FAILED", audio, 40);

    bool ses = store::loadSession();
    if (!ses) {
        store::loadPatch(WW_BOOT_SLOT_A, 0);
        store::loadPatch(WW_BOOT_SLOT_B, 1);
        store::loadPattern(0, 1);                                // demo bass line on part B
        Event e = {EV_SEQ_ON, 1, 1, 0, SRC_UI};
        ww::post(e);
    }
    ww::fxService(true);
    ui::bootStep("SESSION", ses ? "RESTORED" : "FACTORY", true, 52);

    io::begin();
    ui::bootStep("PANEL", "16 POTS 16 KEYS", true, 62);

    midi::begin();
    ui::bootStep("MIDI DIN", "IN/OUT 31250", true, 72);

#if WW_BLE
    bleif::begin();
    ui::bootStep("BLUETOOTH", WW_DEVICE_NAME, true, 84);
#endif

    delay(80);                                                   // audio running + faded in -> unmute
    if (PIN_DAC_MUTE >= 0) digitalWrite(PIN_DAC_MUTE, HIGH);
    ui::bootStep("PCM5100A", audio ? "32BIT 48K LIVE" : "NO AUDIO", audio, 92);
    if (audio && ww::telem().blockSize > 128) {
        snprintf(b, sizeof(b), "BLOCK %d: LAGGY", ww::telem().blockSize);
        ui::bootStep("LATENCY", b, false, 95);                   // build_opt.h was not applied
        Serial.println("WEREWOLF: build_opt.h not applied - audio latency will be ~64 ms");
    }
    ui::bootCardEnd();
    ui::calibrateTouch(false);                                   // first boot only
    ui::begin();

    xTaskCreatePinnedToCore(midi::task, "ww_midi", 4096, nullptr, 4, nullptr, 0);
    xTaskCreatePinnedToCore(io::task,   "ww_io",   4096, nullptr, 3, nullptr, 0);
    xTaskCreatePinnedToCore(ui::task,   "ww_ui",  12288, nullptr, 2, nullptr, 0);
#if WW_BLE
    xTaskCreatePinnedToCore(bleif::task, "ww_ble", 4096, nullptr, 1, nullptr, 0);
#endif
#if WW_RGB_LED_PIN >= 0
    xTaskCreatePinnedToCore(ledTask, "ww_led", 2048, nullptr, 1, nullptr, 0);
#endif
    Serial.println("THE WEREWOLF is awake.");
}

void loop() {
    vTaskDelay(pdMS_TO_TICKS(1000));      // everything runs in tasks
}
