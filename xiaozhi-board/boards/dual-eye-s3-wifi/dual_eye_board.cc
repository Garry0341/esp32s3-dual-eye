#include "wifi_board.h"
#include "audio_codecs/no_audio_codec.h"
#include "dual_eye_display.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "assets/lang_config.h"

#include <esp_log.h>
#include <driver/spi_master.h>
#include <driver/gpio.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_gc9a01.h>
#include <esp_timer.h>

static const char* TAG = "DualEyeBoard";

// 如果你把 "我好晕呐" 转成了 ogg/p3 音频并按 README 注册到小智资源表，
// 把下面这行取消注释，即可在倾斜时零延迟秒播本地语音：
// #define HAS_LOCAL_DIZZY_SOUND

class DualEyeBoard : public WifiBoard {
private:
    Button boot_button_;
    Button emotion_button_;
    DualEyeDisplay* display_ = nullptr;

    void InitializeSpiAndDualScreens() {
        ESP_LOGI(TAG, "初始化共享 SPI 总线与双 GC9A01 圆形屏...");

        // 1. 初始化共享 SPI2 总线（两块屏共用 SCLK / MOSI）
        spi_bus_config_t buscfg = {};
        buscfg.sclk_io_num = DISPLAY_SPI_SCLK_PIN;
        buscfg.mosi_io_num = DISPLAY_SPI_MOSI_PIN;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(DISPLAY_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));

        // 2. 打开背光（高电平点亮）
        gpio_config_t bk_cfg = {};
        bk_cfg.pin_bit_mask = (1ULL << DISPLAY_BACKLIGHT_PIN);
        bk_cfg.mode = GPIO_MODE_OUTPUT;
        gpio_config(&bk_cfg);
        gpio_set_level(DISPLAY_BACKLIGHT_PIN, 1);

        // 3. 辅助 lambda：初始化单块 GC9A01（仅左眼执行硬件复位，避免右眼重复拉低共用 RST）
        auto init_one_gc9a01 = [](gpio_num_t cs_pin, gpio_num_t rst_pin) -> esp_lcd_panel_handle_t {
            esp_lcd_panel_io_handle_t io_handle = nullptr;
            esp_lcd_panel_io_spi_config_t io_config = {};
            io_config.dc_gpio_num = DISPLAY_DC_PIN;
            io_config.cs_gpio_num = cs_pin;
            io_config.pclk_hz = DISPLAY_SPI_CLOCK_HZ;
            io_config.lcd_cmd_bits = 8;
            io_config.lcd_param_bits = 8;
            io_config.spi_mode = 0;
            io_config.trans_queue_depth = 10;
            ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)DISPLAY_SPI_HOST, &io_config, &io_handle));

            esp_lcd_panel_handle_t panel_handle = nullptr;
            esp_lcd_panel_dev_config_t panel_config = {};
            panel_config.reset_gpio_num = rst_pin;
            panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;
            panel_config.bits_per_pixel = 16;
            ESP_ERROR_CHECK(esp_lcd_new_panel_gc9a01(io_handle, &panel_config, &panel_handle));

            ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
            ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
            ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_handle, true)); // GC9A01 通常需要反色
            ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));
            return panel_handle;
        };

        // 左眼负责硬件复位，右眼跳过复位引脚（因为 RST 线已并联，左眼已经把两块屏一起复位了）
        esp_lcd_panel_handle_t left_panel  = init_one_gc9a01(DISPLAY_LEFT_CS_PIN, DISPLAY_RST_PIN);
        esp_lcd_panel_handle_t right_panel = init_one_gc9a01(DISPLAY_RIGHT_CS_PIN, GPIO_NUM_NC);

        display_ = new DualEyeDisplay(left_panel, right_panel);
    }

    void InitializeButtons() {
        // 板载 BOOT 键：保留小智默认配网 / 唤醒打断功能
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting && !WifiStation::GetInstance().IsConnected()) {
                ResetWifiConfiguration();
            }
            app.ToggleChatState();
        });

        // 你的黄色大帽按键模块（GPIO 1）：
        // - 短按：循环切换表情（正常 -> 开心 -> 伤心 -> 生气 -> 睡觉）
        // - 长按：一键触发/打断 AI 对话
        emotion_button_.OnClick([this]() {
            if (display_) {
                display_->CycleManualMood();
            }
        });
        emotion_button_.OnLongPress([this]() {
            Application::GetInstance().ToggleChatState();
        });
    }

    // 倾斜传感器后台监控任务（SW-520D 滚珠开关，接 GPIO 2）
    static void TiltMonitorTask(void* arg) {
        auto* self = static_cast<DualEyeBoard*>(arg);

        gpio_config_t io_conf = {};
        io_conf.pin_bit_mask = (1ULL << TILT_SENSOR_GPIO);
        io_conf.mode = GPIO_MODE_INPUT;
        io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
        gpio_config(&io_conf);

        bool dizzy_active = false;
        int tilt_confirm_cnt = 0;
        int flat_confirm_cnt = 0;
        int64_t last_sound_us = 0;

        while (true) {
            bool is_tilted = (gpio_get_level(TILT_SENSOR_GPIO) == TILT_SENSOR_ACTIVE_LEVEL);

            if (is_tilted) {
                flat_confirm_cnt = 0;
                if (++tilt_confirm_cnt >= 6) { // 持续倾斜约 180ms 确认（过滤误碰抖动）
                    if (!dizzy_active) {
                        dizzy_active = true;
                        ESP_LOGW(TAG, "检测到机身倾斜！触发眩晕表情 + 播报“我好晕呐”");
                        if (self->display_) {
                            self->display_->SetDizzy(true);
                        }
                        // 冷却 4 秒防鬼畜复读
                        int64_t now = esp_timer_get_time();
                        if (now - last_sound_us > 4000000) {
                            last_sound_us = now;
#ifdef HAS_LOCAL_DIZZY_SOUND
                            Application::GetInstance().PlaySound(Lang::Sounds::P3_DIZZY);
#else
                            // 未替换自定义音频前，先用小智内置提示音占位验证通路
                            Application::GetInstance().PlaySound(Lang::Sounds::P3_EXCLAMATION);
#endif
                        }
                    }
                }
            } else {
                tilt_confirm_cnt = 0;
                if (dizzy_active && ++flat_confirm_cnt >= 50) { // 放平持续 1.5 秒后恢复正常表情
                    dizzy_active = false;
                    ESP_LOGI(TAG, "机身已放平，恢复原表情");
                    if (self->display_) {
                        self->display_->SetDizzy(false);
                    }
                }
            }
            vTaskDelay(pdMS_TO_TICKS(30));
        }
    }

public:
    DualEyeBoard()
        : boot_button_(BOOT_BUTTON_GPIO),
          emotion_button_(EMOTION_BUTTON_GPIO, EMOTION_BUTTON_ACTIVE_LEVEL == 0) {
        InitializeSpiAndDualScreens();
        InitializeButtons();
        xTaskCreate(TiltMonitorTask, "tilt_monitor", 3072, this, 3, nullptr);
    }

    virtual AudioCodec* GetAudioCodec() override {
        // 标准小智无编解码芯片双路 I2S：INMP441 麦克风 + MAX98357A 功放
        static NoAudioCodecSimplex audio_codec(
            AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK, AUDIO_I2S_SPK_GPIO_DOUT,
            AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
};

DECLARE_BOARD(DualEyeBoard);
