#pragma once

#include "display/display.h"
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <atomic>
#include <cstdint>

// 眼睛表情枚举
enum class EyeMood {
    NORMAL = 0,   // 正常（自动眨眼 + 偶尔左右瞟）
    HAPPY,        // 开心（弯月笑眼 + 弹性跳动）
    SAD,          // 伤心（八字下垂眼睑 + 蓝色微颤）
    ANGRY,        // 生气（倒八字压低眼睑 + 橙红高光）
    SLEEP,        // 睡觉（眯眼呼吸）
    DIZZY,        // 眩晕（旋转蚊香圈，由倾斜传感器触发）
    LISTENING,    // AI 倾听中（大眼专注）
    SPEAKING      // AI 说话中（随节奏微微跳动）
};

/**
 * 双 GC9A01 圆形大眼睛显示引擎
 * 继承自 xiaozhi-esp32 的 Display 基类，直接接管小智的表情与状态回调，
 * 在独立后台任务中以矢量图形实时渲染左右眼，避免方形 UI 裁切问题。
 */
class DualEyeDisplay : public Display {
public:
    DualEyeDisplay(esp_lcd_panel_handle_t left_panel, esp_lcd_panel_handle_t right_panel);
    ~DualEyeDisplay() override;

    // 供外部按键循环切换表情（正常 -> 开心 -> 伤心 -> 生气 -> 睡觉）
    void CycleManualMood();

    // 供倾斜传感器强制进入/退出眩晕模式
    void SetDizzy(bool dizzy);

    // 直接设定表情
    void SetMood(EyeMood mood);
    EyeMood GetMood() const { return current_mood_.load(); }

    // 覆写 xiaozhi-esp32 Display 基类接口，与 AI 对话状态自动联动
    void SetEmotion(const char* emotion) override;
    void SetStatus(const char* status) override;
    void SetChatMessage(const char* role, const char* content) override {}
    void ShowNotification(const char* notification, int duration_ms = 3000) override {}

protected:
    bool Lock(int timeout_ms = 0) override;
    void Unlock() override;

private:
    static void RenderTaskEntry(void* arg);
    void RenderLoop();

    // 矢量绘图原语（直接画在 PSRAM 帧缓冲里，极速且丝滑）
    void ClearBuffer(uint16_t* buf, uint16_t color);
    void FillRect(uint16_t* buf, int x, int y, int w, int h, uint16_t color);
    void FillRoundRect(uint16_t* buf, int x, int y, int w, int h, int r, uint16_t color);
    void FillCircle(uint16_t* buf, int cx, int cy, int r, uint16_t color);
    void DrawSpiralDizzy(uint16_t* buf, int cx, int cy, float phase, uint16_t color);

    // 绘制单只眼睛（is_left 用于区分左右对称的八字眉/倒八字眉方向）
    void RenderOneEye(uint16_t* buf, EyeMood mood, bool is_left,
                      float blink_ratio, int look_x, int look_y, float anim_t);

    // 颜色转换工具（RGB888 -> GC9A01 高低字节交换后的 RGB565）
    static inline uint16_t Rgb565Swap(uint8_t r, uint8_t g, uint8_t b) {
        uint16_t c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
        return (c >> 8) | (c << 8);
    }

    esp_lcd_panel_handle_t left_panel_ = nullptr;
    esp_lcd_panel_handle_t right_panel_ = nullptr;

    // 放在 8MB PSRAM 里的两块 240x240 帧缓冲（每块约 115KB）
    uint16_t* left_fb_ = nullptr;
    uint16_t* right_fb_ = nullptr;

    SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t render_task_ = nullptr;
    std::atomic<bool> running_{true};

    std::atomic<EyeMood> current_mood_{EyeMood::NORMAL};
    std::atomic<EyeMood> manual_mood_{EyeMood::NORMAL};
    std::atomic<bool> is_dizzy_{false};
};
