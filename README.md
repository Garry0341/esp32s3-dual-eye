# esp32s3-dual-eye

ESP32-S3 双圆屏（GC9A01 × 2）大眼睛桌面机器人开源方案合集，提供 Arduino 独立桌宠与 `xiaozhi-esp32` 板级适配两套路线。

## 目录结构

- `arduino-ai-bot/`：基于 Arduino + LovyanGFX 的双屏矢量大眼睛 AI 桌宠固件，含手机收音 Web UI 与电脑端 Edge-TTS 语音桥脚本。
  - 详情见 [arduino-ai-bot/README.md](arduino-ai-bot/README.md)
- `xiaozhi-board/`：面向 `xiaozhi-esp32` 固件的双圆屏自定义板级配置（`dual-eye-s3-wifi`）。
  - 详情见 [xiaozhi-board/README.md](xiaozhi-board/README.md)

## 配置与脱敏说明

`arduino-ai-bot/esp32s3_dual_eye_bot/esp32s3_dual_eye_bot.ino` 中的 Wi-Fi 与 AI API 配置已替换为占位符，编译烧录前请自行填写：

- `WIFI_SSID` → 你的 2.4GHz Wi-Fi 名称
- `WIFI_PASS` → 你的 Wi-Fi 密码
- `AI_API_URL` → OpenAI 兼容接口地址
- `AI_API_KEY` → 你的 API Key

`arduino-ai-bot/tools/free_tts_bridge.py` 与 `web_ui.h` 中的局域网 IP 示例也已脱敏为通用示例值。
