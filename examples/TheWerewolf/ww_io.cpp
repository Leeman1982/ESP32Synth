// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_io.cpp
//  One scan = 16 mux addresses; each address reads one button (mux #2) and one pot (mux #1).
//  ESP32 ADC is noisy: double-read after switching (S/H settle), EMA, then a dead-band.
// =====================================================================================
#include "ww_io.h"
#include "ww_config.h"
#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace io {

// physical mux channel for each logical pot / button (identity by default)
static const uint8_t POT_CH[POT_COUNT] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const uint8_t BTN_CH[BTN_COUNT] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const bool    POT_INVERT = false;     // set true if your pots read backwards (swap 3V3/GND instead if you can)
static const int     ADC_LO = 60, ADC_HI = 4030;   // usable ADC span (S3 ADC is non-linear at the rails)
static const int     DEADBAND = 5;            // 0.5 % before a move is reported
static const uint32_t LONG_MS = 600;

static QueueHandle_t q = nullptr;
static float    ema[POT_COUNT];
static int16_t  pos[POT_COUNT], reported[POT_COUNT];
static uint8_t  raw[BTN_COUNT], stable[BTN_COUNT], cnt[BTN_COUNT];
static uint32_t downAt[BTN_COUNT];
static bool     longSent[BTN_COUNT];

static inline void setAddr(uint8_t ch) {
    digitalWrite(PIN_MUX_S0, ch & 1);
    digitalWrite(PIN_MUX_S1, (ch >> 1) & 1);
    digitalWrite(PIN_MUX_S2, (ch >> 2) & 1);
    digitalWrite(PIN_MUX_S3, (ch >> 3) & 1);
}

static void push(uint8_t kind, uint8_t idx, int16_t val) {
    InEv e = {kind, idx, val};
    if (q) xQueueSend(q, &e, 0);
}

static void scan(bool emit) {
    int adc[16];
    uint8_t btn[16];
    for (uint8_t ch = 0; ch < 16; ch++) {
        setAddr(ch);
        delayMicroseconds(6);
        btn[ch] = (uint8_t)(digitalRead(PIN_MUX_BTNS) == LOW);
        analogRead(PIN_MUX_POTS);                  // throw-away read: lets the ADC sample cap settle
        adc[ch] = analogRead(PIN_MUX_POTS);
    }
    uint32_t now = millis();
    for (uint8_t p = 0; p < POT_COUNT; p++) {
        int r = adc[POT_CH[p]];
        ema[p] += ((float)r - ema[p]) * 0.3f;
        int v = (int)(((ema[p] - ADC_LO) * 1000.0f) / (float)(ADC_HI - ADC_LO) + 0.5f);
        if (v < 0) v = 0;
        if (v > 1000) v = 1000;
        if (POT_INVERT) v = 1000 - v;
        pos[p] = (int16_t)v;
        int d = v - reported[p];
        if (d < 0) d = -d;
        bool edge = (v == 0 || v == 1000) && v != reported[p];
        if (d >= DEADBAND || edge) {
            reported[p] = (int16_t)v;
            if (emit) push(IN_POT, p, (int16_t)v);
        }
    }
    for (uint8_t b = 0; b < BTN_COUNT; b++) {
        uint8_t s = btn[BTN_CH[b]];
        if (s == raw[b]) { if (cnt[b] < 3) cnt[b]++; }
        else { raw[b] = s; cnt[b] = 0; }
        if (cnt[b] >= 2 && stable[b] != raw[b]) {             // debounced (2 scans = ~16 ms)
            stable[b] = raw[b];
            if (stable[b]) { downAt[b] = now; longSent[b] = false; if (emit) push(IN_PRESS, b, 0); }
            else if (emit) push(IN_RELEASE, b, (int16_t)((now - downAt[b]) > 0xFFFF ? 0xFFFF : (now - downAt[b])));
        }
        if (stable[b] && !longSent[b] && now - downAt[b] >= LONG_MS) {
            longSent[b] = true;
            if (emit) push(IN_LONG, b, 0);
        }
    }
}

void begin() {
    pinMode(PIN_MUX_S0, OUTPUT); pinMode(PIN_MUX_S1, OUTPUT);
    pinMode(PIN_MUX_S2, OUTPUT); pinMode(PIN_MUX_S3, OUTPUT);
    pinMode(PIN_MUX_BTNS, INPUT_PULLUP);
    analogReadResolution(12);
    q = xQueueCreate(64, sizeof(InEv));
    for (int i = 0; i < POT_COUNT; i++) { ema[i] = 2048.0f; reported[i] = -100; }
    for (int i = 0; i < 12; i++) scan(false);     // settle filters, learn initial positions silently
    for (int i = 0; i < POT_COUNT; i++) reported[i] = pos[i];
}

void task(void*) {
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        scan(true);
        vTaskDelayUntil(&last, pdMS_TO_TICKS(8));
    }
}

bool    poll(InEv& e)       { return q && xQueueReceive(q, &e, 0) == pdTRUE; }
int16_t potPos(uint8_t p)   { return p < POT_COUNT ? pos[p] : 0; }
bool    held(uint8_t b)     { return b < BTN_COUNT && stable[b]; }

} // namespace io
