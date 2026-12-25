#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

// ============================================================================
// 引脚总定义（与接线表 100% 对应，避开 N16R8 PSRAM 引脚 35/36/37）
// ============================================================================
#define PIN_LCD_SCLK      12
#define PIN_LCD_MOSI      11
#define PIN_LCD_DC        10
#define PIN_LCD_RST       9
#define PIN_LCD_BL        14
#define PIN_LCD_LEFT_CS   13
#define PIN_LCD_RIGHT_CS  21

#define PIN_I2S_DIN       7
#define PIN_I2S_BCLK      15
#define PIN_I2S_LRC       16

#define PIN_BTN_EMOTION   1   // 黄色大帽按键 OUT
#define PIN_TILT_SENSOR   2   // SW-520D 滚珠倾斜模块 DO

// 如果实测按键或倾斜反了（松手才触发/放平才眩晕），把对应的 0 改成 1 即可
#define BTN_ACTIVE_LEVEL  0
#define TILT_ACTIVE_LEVEL 0

// ============================================================================
// 左眼 GC9A01 配置（负责硬件复位 RST；7 针屏幕无 BL 脚，背光默认常亮）
// ============================================================================
class LGFX_GC9A01_Left : public lgfx::LGFX_Device {
  lgfx::Panel_GC9A01 _panel;
  lgfx::Bus_SPI      _bus;

public:
  LGFX_GC9A01_Left() {
    {
      auto cfg = _bus.config();
      cfg.spi_host   = SPI2_HOST;
      cfg.spi_mode   = 0;
      cfg.freq_write = 40000000; // 40MHz 稳定高速
      cfg.freq_read  = 16000000;
      cfg.spi_3wire  = true;
      cfg.use_lock   = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk   = PIN_LCD_SCLK;
      cfg.pin_mosi   = PIN_LCD_MOSI;
      cfg.pin_miso   = -1;
      cfg.pin_dc     = PIN_LCD_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs           = PIN_LCD_LEFT_CS;
      cfg.pin_rst          = PIN_LCD_RST;
      cfg.pin_busy         = -1;
      cfg.panel_width      = 240;
      cfg.panel_height     = 240;
      cfg.offset_x         = 0;
      cfg.offset_y         = 0;
      cfg.invert           = true;  // GC9A01 必须反色
      cfg.rgb_order        = false; // BGR
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};

// ============================================================================
// 右眼 GC9A01 配置（共用 SPI 总线与 RST/BL，独立 CS）
// ============================================================================
class LGFX_GC9A01_Right : public lgfx::LGFX_Device {
  lgfx::Panel_GC9A01 _panel;
  lgfx::Bus_SPI      _bus;

public:
  LGFX_GC9A01_Right() {
    {
      auto cfg = _bus.config();
      cfg.spi_host   = SPI2_HOST;
      cfg.spi_mode   = 0;
      cfg.freq_write = 40000000;
      cfg.freq_read  = 16000000;
      cfg.spi_3wire  = true;
      cfg.use_lock   = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk   = PIN_LCD_SCLK;
      cfg.pin_mosi   = PIN_LCD_MOSI;
      cfg.pin_miso   = -1;
      cfg.pin_dc     = PIN_LCD_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs           = PIN_LCD_RIGHT_CS;
      cfg.pin_rst          = -1;    // 已与左眼并联 RST，左眼初始化时已统一复位
      cfg.pin_busy         = -1;
      cfg.panel_width      = 240;
      cfg.panel_height     = 240;
      cfg.offset_x         = 0;
      cfg.offset_y         = 0;
      cfg.invert           = true;
      cfg.rgb_order        = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};
