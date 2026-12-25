#pragma once

#include <driver/gpio.h>

// ============================================================================
// 1. 音频引脚（100% 沿用 xiaozhi-esp32 官方 bread-compact-wifi 默认配置）
//    硬件：INMP441 (I2S 麦克风) + MAX98357A (I2S 功放 -> 接腔体喇叭)
// ============================================================================
#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

// 使用独立双路 I2S（Simplex 模式：麦和喇叭各走各的线，最稳定）
#define AUDIO_I2S_METHOD_SIMPLEX

#ifdef AUDIO_I2S_METHOD_SIMPLEX
// INMP441 麦克风
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_4
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_5
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_6

// MAX98357A 功放
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_7
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_15
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_16
#endif

// ============================================================================
// 2. 双 GC9A01 圆形屏引脚（1.28寸 240x240）
//    两块屏共用 SPI 总线（SCLK/MOSI/DC/RST/BL 并联），只分开左右眼片选 CS
// ============================================================================
#define DISPLAY_SPI_HOST        SPI2_HOST
#define DISPLAY_SPI_SCLK_PIN    GPIO_NUM_12
#define DISPLAY_SPI_MOSI_PIN    GPIO_NUM_11
#define DISPLAY_DC_PIN          GPIO_NUM_10
#define DISPLAY_RST_PIN         GPIO_NUM_9
#define DISPLAY_BACKLIGHT_PIN   GPIO_NUM_14

#define DISPLAY_LEFT_CS_PIN     GPIO_NUM_13   // 左眼片选
#define DISPLAY_RIGHT_CS_PIN    GPIO_NUM_21   // 右眼片选

#define DISPLAY_WIDTH           240
#define DISPLAY_HEIGHT          240
#define DISPLAY_SPI_CLOCK_HZ    (40 * 1000 * 1000)  // 40MHz 稳定高速刷新

// ============================================================================
// 3. 物理交互外设（避开 PSRAM 引脚 35/36/37 与 Strapping 引脚）
// ============================================================================
#define BUILTIN_LED_GPIO        GPIO_NUM_48   // 板载 RGB 灯
#define BOOT_BUTTON_GPIO        GPIO_NUM_0    // 板载 BOOT 键（小智默认配网/打断）

#define EMOTION_BUTTON_GPIO     GPIO_NUM_1    // 黄色大帽按键模块 OUT（短按切表情）
#define TILT_SENSOR_GPIO        GPIO_NUM_2    // SW-520D 滚珠倾斜模块 DO（倾斜触发眩晕）

// 根据你手头模块实测电平可在此一键翻转（常见模块默认触发为低电平 0）
#define EMOTION_BUTTON_ACTIVE_LEVEL  0
#define TILT_SENSOR_ACTIVE_LEVEL     0
