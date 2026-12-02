#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "esp_heap_caps.h"
#define HIGH 1
#define LOW 0
#define OUTPUT 3
#define INPUT_PULLUP 5
#define SERIAL_8N1 0x800001c
#define PROGMEM
extern uint32_t g_millis;
inline unsigned long millis() { return g_millis; }
inline void delay(uint32_t ms) { g_millis += ms; }
inline void delayMicroseconds(uint32_t) {}
inline void pinMode(uint8_t, uint8_t) {}
inline void digitalWrite(uint8_t, uint8_t) {}
inline int digitalRead(uint8_t) { return 1; }
inline uint16_t analogRead(uint8_t) { return 2048; }
inline void analogReadResolution(uint8_t) {}
inline bool psramFound() { return true; }
inline uint32_t esp_random() { return 0x1234567u; }
