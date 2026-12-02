// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_gfx.h : LovyanGFX setup for the 3.2" ILI9341
//  red module (240x320, XPT2046 resistive touch, SD slot). Display + touch share SPI2.
//  Library: "LovyanGFX" by lovyan03 (Library Manager), v1.1.12 or newer.
// =====================================================================================
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "ww_config.h"

class LGFX : public lgfx::LGFX_Device {
    lgfx::Panel_ILI9341  _panel;
    lgfx::Bus_SPI        _bus;
    lgfx::Light_PWM      _light;
    lgfx::Touch_XPT2046  _touch;
public:
    LGFX() {
        {
            auto cfg = _bus.config();
            cfg.spi_host    = SPI2_HOST;
            cfg.spi_mode    = 0;
            cfg.freq_write  = TFT_SPI_HZ;
            cfg.freq_read   = 16000000;
            cfg.spi_3wire   = false;
            cfg.use_lock    = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk    = PIN_TFT_SCK;
            cfg.pin_mosi    = PIN_TFT_MOSI;
            cfg.pin_miso    = PIN_TFT_MISO;
            cfg.pin_dc      = PIN_TFT_DC;
            _bus.config(cfg);
            _panel.setBus(&_bus);
        }
        {
            auto cfg = _panel.config();
            cfg.pin_cs           = PIN_TFT_CS;
            cfg.pin_rst          = PIN_TFT_RST;
            cfg.pin_busy         = -1;
            cfg.panel_width      = 240;
            cfg.panel_height     = 320;
            cfg.offset_x         = 0;
            cfg.offset_y         = 0;
            cfg.offset_rotation  = 0;
            cfg.dummy_read_pixel = 8;
            cfg.dummy_read_bits  = 1;
            cfg.readable         = true;
            cfg.invert           = TFT_INVERT;
            cfg.rgb_order        = TFT_RGB_ORDER;
            cfg.dlen_16bit       = false;
            cfg.bus_shared       = true;      // touch controller sits on the same bus
            _panel.config(cfg);
        }
        {
            auto cfg = _light.config();
            cfg.pin_bl      = PIN_TFT_BL;
            cfg.invert      = false;
            cfg.freq        = 12000;
            cfg.pwm_channel = 7;
            _light.config(cfg);
            _panel.setLight(&_light);
        }
        {
            auto cfg = _touch.config();
            cfg.x_min           = 300;        // replaced by the stored calibration after first boot
            cfg.x_max           = 3900;
            cfg.y_min           = 200;
            cfg.y_max           = 3800;
            cfg.pin_int         = PIN_TOUCH_IRQ;
            cfg.bus_shared      = true;
            cfg.offset_rotation = 0;
            cfg.spi_host        = SPI2_HOST;
            cfg.freq            = 1000000;
            cfg.pin_sclk        = PIN_TFT_SCK;
            cfg.pin_mosi        = PIN_TFT_MOSI;
            cfg.pin_miso        = PIN_TFT_MISO;
            cfg.pin_cs          = PIN_TOUCH_CS;
            _touch.config(cfg);
            _panel.setTouch(&_touch);
        }
        setPanel(&_panel);
    }
};
