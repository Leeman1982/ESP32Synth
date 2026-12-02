// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_config.h : pins + feature switches
//  Target board: ESP32-S3-DevKitC-1 (N8R2 / N8R8 / N16R8). Change pins here only.
//  Pins avoided on purpose: 0,45,46 (strapping), 19/20 (USB), 26-37 (flash/PSRAM),
//  43/44 (USB-UART bridge = Serial monitor), 48 (RGB LED on DevKitC-1 v1.0).
// =====================================================================================
#pragma once

// ---------------------------------------------------------------- audio: WeAct PCM5100A I2S module
#define PIN_I2S_BCK      5     // module "BCK"
#define PIN_I2S_WS       6     // module "WS"  (LRCK)
#define PIN_I2S_DOUT     7     // module "DIN"
#define PIN_I2S_MCLK    -1     // module "MC": leave floating (PCM5100A derives its clocks from BCK).
                               // Only if your module needs MCLK: wire it and put a free GPIO here (e.g. 48)
#define PIN_DAC_MUTE    -1     // module "SD": leave floating (works on the WeAct board).
                               // Optional: wire SD to GPIO 4 and set 4 here -> held low at boot (no power-on pop)

// ---------------------------------------------------------------- display: 3.2" ILI9341 + XPT2046 (shared SPI2)
#define PIN_TFT_SCK     12     // SCK  + T_CLK
#define PIN_TFT_MOSI    11     // SDI(MOSI) + T_DIN
#define PIN_TFT_MISO    13     // SDO(MISO) + T_DO
#define PIN_TFT_CS      10
#define PIN_TFT_DC       9
#define PIN_TFT_RST     14
#define PIN_TFT_BL       8     // "LED" pin (PWM dimming). Module LED pins usually have a transistor.
#define PIN_TOUCH_CS    15     // T_CS
#define PIN_TOUCH_IRQ   -1     // T_IRQ not needed (polled)
#define TFT_SPI_HZ      40000000
#define TFT_INVERT      false  // set true if colours look negative
#define TFT_RGB_ORDER   false  // set true if red/blue are swapped

// ---------------------------------------------------------------- SD card slot on the TFT module (own SPI3 bus)
#define WW_ENABLE_SD     1
#define PIN_SD_SCK      47
#define PIN_SD_MOSI     21
#define PIN_SD_MISO     16
#define PIN_SD_CS        3     // GPIO3 is a JTAG strap only if that eFuse was burned (it is not by default)

// ---------------------------------------------------------------- MIDI shield (5-pin DIN IN / OUT / THRU)
#define PIN_MIDI_RX     18     // shield "RX"/D0  <- 6N138 output. Power the shield from 3V3 (works fine at 3.3V)
#define PIN_MIDI_TX     17     // shield "TX"/D1  -> MIDI OUT
#define WW_MIDI_UART     1     // Serial1

// ---------------------------------------------------------------- 2x CD74HC4067 (shared address lines)
#define PIN_MUX_S0      42
#define PIN_MUX_S1      41
#define PIN_MUX_S2      40
#define PIN_MUX_S3      39
#define PIN_MUX_POTS     1     // mux #1 SIG -> 16 pots (ADC1_CH0). Pot ends: 3V3 / GND, wiper -> Cx
#define PIN_MUX_BTNS     2     // mux #2 SIG -> 16 buttons (each button Cx -> GND). Internal pull-up used.
                               // both mux EN pins -> GND, VCC -> 3V3 (NOT 5V: ADC max is 3.3V)

// ---------------------------------------------------------------- optional extras
#define WW_RGB_LED_PIN  -1     // onboard WS2812 as beat light: 48 (DevKitC v1.0) or 38 (v1.1); -1 = off
#define WW_USB_MIDI      0     // 1 = class-compliant USB-MIDI on the native USB port
                               //     (Tools > USB Mode: "USB-OTG (TinyUSB)"; upload via the UART port)
#define WW_BLE           1     // Bluetooth LE: Werewolf app service + BLE-MIDI

// ---------------------------------------------------------------- engine
#define WW_VOICES        8     // total voices shared by part A + B. 10 usually fits on S3; watch CPU% on HOME
#define WW_SAMPLE_RATE   48000
#define WW_DEVICE_NAME   "WEREWOLF"
