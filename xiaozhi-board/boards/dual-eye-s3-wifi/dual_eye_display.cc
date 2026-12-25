#include "dual_eye_display.h"
#include "config.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <algorithm>
#include <cmath>
#include <cstring>

static const char* TAG = "DualEyeDisplay";

static const uint16_t COLOR_BLACK = 0x0000;

DualEyeDisplay::DualEyeDisplay(esp_lcd_panel_handle_t left_panel, esp_lcd_panel_handle_t right_panel)
    : left_panel_(left_panel), right_panel_(right_panel) {
    width_ = DISPLAY_WIDTH;
    height_ = DISPLAY_HEIGHT;
    mutex_ = xSemaphoreCreateMutex();

    // 在 8MB PSRAM 中申请双帧缓冲，避免挤占 ESP32-S3 片内 SRAM
    size_t fb_bytes = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
    left_fb_  = static_cast<uint16_t*>(heap_caps_malloc(fb_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    right_fb_ = static_cast<uint16_t*>(heap_caps_malloc(fb_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    assert(left_fb_ != nullptr && right_fb_ != nullptr);

    ClearBuffer(left_fb_, COLOR_BLACK);
    ClearBuffer(right_fb_, COLOR_BLACK);

    // 绑定到 Core 1 独立刷屏，不卡顿 Core 0 的 Wi-Fi 与语音流
    xTaskCreatePinnedToCore(RenderTaskEntry, "dual_eye_render", 4096, this, 4, &render_task_, 1);
    ESP_LOGI(TAG, "双 GC9A01 矢量大眼睛引擎已启动");
}

DualEyeDisplay::~DualEyeDisplay() {
    running_.store(false);
    vTaskDelay(pdMS_TO_TICKS(80));
    if (left_fb_) heap_caps_free(left_fb_);
    if (right_fb_) heap_caps_free(right_fb_);
    if (mutex_) vSemaphoreDelete(mutex_);
}

bool DualEyeDisplay::Lock(int timeout_ms) {
    if (!mutex_) return true;
    TickType_t ticks = (timeout_ms <= 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTake(mutex_, ticks) == pdTRUE;
}

void DualEyeDisplay::Unlock() {
    if (mutex_) xSemaphoreGive(mutex_);
}

void DualEyeDisplay::CycleManualMood() {
    // 若正在眩晕，忽略手动切表情
    if (is_dizzy_.load()) return;

    EyeMood next = EyeMood::NORMAL;
    switch (manual_mood_.load()) {
        case EyeMood::NORMAL: next = EyeMood::HAPPY;  break;
        case EyeMood::HAPPY:  next = EyeMood::SAD;    break;
        case EyeMood::SAD:    next = EyeMood::ANGRY;  break;
        case EyeMood::ANGRY:  next = EyeMood::SLEEP;  break;
        case EyeMood::SLEEP:  next = EyeMood::NORMAL; break;
        default:              next = EyeMood::NORMAL; break;
    }
    manual_mood_.store(next);
    current_mood_.store(next);
    ESP_LOGI(TAG, "按键切换表情 -> %d", static_cast<int>(next));
}

void DualEyeDisplay::SetDizzy(bool dizzy) {
    is_dizzy_.store(dizzy);
    if (dizzy) {
        current_mood_.store(EyeMood::DIZZY);
    } else {
        current_mood_.store(manual_mood_.load());
    }
}

void DualEyeDisplay::SetMood(EyeMood mood) {
    if (is_dizzy_.load() && mood != EyeMood::DIZZY) return;
    current_mood_.store(mood);
}

// 与 xiaozhi-esp32 云端下发的情感标签自动联动
void DualEyeDisplay::SetEmotion(const char* emotion) {
    if (!emotion || is_dizzy_.load()) return;

    if (strcmp(emotion, "happy") == 0 || strcmp(emotion, "laughing") == 0 || strcmp(emotion, "loving") == 0) {
        SetMood(EyeMood::HAPPY);
    } else if (strcmp(emotion, "sad") == 0 || strcmp(emotion, "crying") == 0) {
        SetMood(EyeMood::SAD);
    } else if (strcmp(emotion, "angry") == 0) {
        SetMood(EyeMood::ANGRY);
    } else if (strcmp(emotion, "sleepy") == 0) {
        SetMood(EyeMood::SLEEP);
    } else if (strcmp(emotion, "neutral") == 0 || strcmp(emotion, "relaxed") == 0) {
        SetMood(manual_mood_.load());
    }
}

// 与 xiaozhi-esp32 对话状态（倾听/说话/待机）自动联动
void DualEyeDisplay::SetStatus(const char* status) {
    if (!status || is_dizzy_.load()) return;

    if (strstr(status, "聆听") || strstr(status, "Listening") || strstr(status, "listening")) {
        SetMood(EyeMood::LISTENING);
    } else if (strstr(status, "说话") || strstr(status, "Speaking") || strstr(status, "speaking")) {
        SetMood(EyeMood::SPEAKING);
    } else if (strstr(status, "待命") || strstr(status, "Idle") || strstr(status, "Standby")) {
        SetMood(manual_mood_.load());
    }
}

// ============================================================================
// 基础矢量绘图原语（直接操作 240x240 RGB565 缓冲）
// ============================================================================
void DualEyeDisplay::ClearBuffer(uint16_t* buf, uint16_t color) {
    if (color == 0) {
        memset(buf, 0, DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t));
        return;
    }
    for (int i = 0; i < DISPLAY_WIDTH * DISPLAY_HEIGHT; ++i) {
        buf[i] = color;
    }
}

void DualEyeDisplay::FillRect(uint16_t* buf, int x, int y, int w, int h, uint16_t color) {
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(DISPLAY_WIDTH, x + w);
    int y1 = std::min(DISPLAY_HEIGHT, y + h);
    for (int py = y0; py < y1; ++py) {
        uint16_t* row = buf + py * DISPLAY_WIDTH;
        for (int px = x0; px < x1; ++px) {
            row[px] = color;
        }
    }
}

void DualEyeDisplay::FillCircle(uint16_t* buf, int cx, int cy, int r, uint16_t color) {
    if (r <= 0) return;
    int r2 = r * r;
    int y0 = std::max(0, cy - r);
    int y1 = std::min(DISPLAY_HEIGHT - 1, cy + r);
    for (int y = y0; y <= y1; ++y) {
        int dy = y - cy;
        int dx_max = static_cast<int>(sqrtf(static_cast<float>(r2 - dy * dy)));
        int x0 = std::max(0, cx - dx_max);
        int x1 = std::min(DISPLAY_WIDTH - 1, cx + dx_max);
        uint16_t* row = buf + y * DISPLAY_WIDTH;
        for (int x = x0; x <= x1; ++x) {
            row[x] = color;
        }
    }
}

void DualEyeDisplay::FillRoundRect(uint16_t* buf, int x, int y, int w, int h, int r, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    r = std::min(r, std::min(w / 2, h / 2));
    // 中间十字区域
    FillRect(buf, x + r, y, w - 2 * r, h, color);
    FillRect(buf, x, y + r, w, h - 2 * r, color);
    // 四个圆角
    FillCircle(buf, x + r, y + r, r, color);
    FillCircle(buf, x + w - r - 1, y + r, r, color);
    FillCircle(buf, x + r, y + h - r - 1, r, color);
    FillCircle(buf, x + w - r - 1, y + h - r - 1, r, color);
}

// 眩晕旋转蚊香圈 (@)
void DualEyeDisplay::DrawSpiralDizzy(uint16_t* buf, int cx, int cy, float phase, uint16_t color) {
    const float max_theta = 6.28318f * 3.2f; // 3.2 圈螺旋
    for (float theta = 0.0f; theta < max_theta; theta += 0.06f) {
        float r = 4.5f * theta;
        if (r > 88.0f) break;
        int px = cx + static_cast<int>(r * cosf(theta + phase));
        int py = cy + static_cast<int>(r * sinf(theta + phase));
        FillCircle(buf, px, py, 5, color);
    }
}

// ============================================================================
// 单眼渲染逻辑（左右眼共享同一套时间参数，实现高度同步）
// ============================================================================
void DualEyeDisplay::RenderOneEye(uint16_t* buf, EyeMood mood, bool is_left,
                                  float blink_ratio, int look_x, int look_y, float anim_t) {
    ClearBuffer(buf, COLOR_BLACK);

    const uint16_t eye_cyan   = Rgb565Swap(0, 235, 255);
    const uint16_t eye_blue   = Rgb565Swap(70, 150, 255);
    const uint16_t eye_red    = Rgb565Swap(255, 70, 50);
    const uint16_t eye_sleep  = Rgb565Swap(40, 140, 180);
    const uint16_t eye_dizzy  = Rgb565Swap(255, 220, 60);

    int cx = 120 + look_x;
    int cy = 120 + look_y;

    // 1. 眩晕：旋转蚊香圈（左右眼反方向或同方向旋转都很有喜感，这里设为同向疾转）
    if (mood == EyeMood::DIZZY) {
        float dir = is_left ? 1.0f : -1.0f;
        DrawSpiralDizzy(buf, 120, 120, anim_t * 8.0f * dir, eye_dizzy);
        return;
    }

    // 2. 睡觉：眯成一条柔和呼吸细缝
    if (mood == EyeMood::SLEEP) {
        int breathe = static_cast<int>(sinf(anim_t * 2.0f) * 5.0f);
        FillRoundRect(buf, 45, 114 + breathe, 150, 14, 7, eye_sleep);
        return;
    }

    // 基础大眼睛尺寸
    int eye_w = 116;
    int eye_h = 136;
    uint16_t color = eye_cyan;

    if (mood == EyeMood::LISTENING) {
        eye_w = 128;
        eye_h = 148;
    } else if (mood == EyeMood::SPEAKING) {
        int pulse = static_cast<int>(sinf(anim_t * 14.0f) * 10.0f);
        eye_h = 130 + pulse;
    } else if (mood == EyeMood::HAPPY) {
        int bounce = static_cast<int>(fabsf(sinf(anim_t * 6.0f)) * -12.0f);
        cy += bounce;
    } else if (mood == EyeMood::SAD) {
        color = eye_blue;
        cy += 10;
    } else if (mood == EyeMood::ANGRY) {
        color = eye_red;
        eye_h = 120;
    }

    // 应用眨眼缩放（blink_ratio: 1.0 完全睁开 -> 0.08 闭眼一条线）
    int cur_h = std::max(10, static_cast<int>(eye_h * blink_ratio));
    int r = std::min(36, cur_h / 2);

    // 绘制发光眼白主体
    FillRoundRect(buf, cx - eye_w / 2, cy - cur_h / 2, eye_w, cur_h, r, color);

    // 叠加不同表情的黑色眼睑遮罩（用纯黑覆盖即可裁切出极其丝滑的眉眼形状）
    if (mood == EyeMood::HAPPY && blink_ratio > 0.5f) {
        // 弯月笑眼：用大圆从下方顶出笑弧
        FillCircle(buf, cx, cy + 78, 72, COLOR_BLACK);
    } else if (mood == EyeMood::SAD) {
        // 八字下垂眼睑（左眼右上切斜角，右眼左上切斜角 -> 形成对称八字眉）
        for (int y = 0; y < 120; ++y) {
            for (int x = 0; x < DISPLAY_WIDTH; ++x) {
                int rel_x = is_left ? (DISPLAY_WIDTH - x) : x;
                if (y < (rel_x * 45 / 240) + 52) {
                    buf[y * DISPLAY_WIDTH + x] = COLOR_BLACK;
                }
            }
        }
    } else if (mood == EyeMood::ANGRY) {
        // 倒八字怒眉（内侧压低，外侧上挑）
        for (int y = 0; y < 130; ++y) {
            for (int x = 0; x < DISPLAY_WIDTH; ++x) {
                int rel_x = is_left ? x : (DISPLAY_WIDTH - x);
                if (y < (rel_x * 55 / 240) + 52) {
                    buf[y * DISPLAY_WIDTH + x] = COLOR_BLACK;
                }
            }
        }
    }
}

// ============================================================================
// 后台主渲染循环（约 30~40fps，左右眼同步刷新）
// ============================================================================
void DualEyeDisplay::RenderTaskEntry(void* arg) {
    static_cast<DualEyeDisplay*>(arg)->RenderLoop();
    vTaskDelete(nullptr);
}

void DualEyeDisplay::RenderLoop() {
    int64_t next_blink_us = esp_timer_get_time() + 2500000;
    int64_t blink_start_us = 0;
    bool blinking = false;

    int64_t next_look_us = esp_timer_get_time() + 3000000;
    float cur_look_x = 0, cur_look_y = 0;
    float target_look_x = 0, target_look_y = 0;

    while (running_.load()) {
        int64_t now_us = esp_timer_get_time();
        float anim_t = static_cast<float>(now_us) / 1000000.0f;
        EyeMood mood = current_mood_.load();

        // 1. 自然眨眼状态机（每隔 2.5~5.5 秒眨一次，持续 180ms）
        float blink_ratio = 1.0f;
        if (mood != EyeMood::SLEEP && mood != EyeMood::DIZZY) {
            if (!blinking && now_us >= next_blink_us) {
                blinking = true;
                blink_start_us = now_us;
            }
            if (blinking) {
                float p = static_cast<float>(now_us - blink_start_us) / 180000.0f;
                if (p >= 1.0f) {
                    blinking = false;
                    next_blink_us = now_us + (2500 + (esp_random() % 3000)) * 1000LL;
                } else {
                    // 0 -> 0.5 闭眼，0.5 -> 1.0 睁眼
                    blink_ratio = fabsf(1.0f - 2.0f * p);
                    if (blink_ratio < 0.08f) blink_ratio = 0.08f;
                }
            }
        }

        // 2. 正常模式下偶尔随机左右瞟一下（让桌宠像活的一样）
        if (mood == EyeMood::NORMAL) {
            if (now_us >= next_look_us) {
                target_look_x = static_cast<float>(static_cast<int>(esp_random() % 45) - 22);
                target_look_y = static_cast<float>(static_cast<int>(esp_random() % 25) - 12);
                next_look_us = now_us + (2000 + (esp_random() % 3500)) * 1000LL;
            }
        } else {
            target_look_x = 0;
            target_look_y = 0;
        }
        // 平滑插值缓动
        cur_look_x += (target_look_x - cur_look_x) * 0.2f;
        cur_look_y += (target_look_y - cur_look_y) * 0.2f;

        // 3. 同步渲染左眼和右眼到 PSRAM 缓冲
        RenderOneEye(left_fb_,  mood, true,  blink_ratio, static_cast<int>(cur_look_x), static_cast<int>(cur_look_y), anim_t);
        RenderOneEye(right_fb_, mood, false, blink_ratio, static_cast<int>(cur_look_x), static_cast<int>(cur_look_y), anim_t);

        // 4. 紧挨着推送到两块 GC9A01（40MHz SPI 下双屏总耗时约 25ms，肉眼完全同步）
        if (Lock(50)) {
            esp_lcd_panel_draw_bitmap(left_panel_,  0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, left_fb_);
            esp_lcd_panel_draw_bitmap(right_panel_, 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, right_fb_);
            Unlock();
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
