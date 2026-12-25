# ESP32-S3 双圆屏大眼睛桌面机器人（`esp32s3-dual-eye`）

> **一句话看懂它是干嘛的**
> 用一块 **ESP32-S3-N16R8** 带两块 **1.28 寸圆形屏（GC9A01 × 2）**，做一只会眨眼、能切表情、晃它会“头晕喊我好晕呐”、还能连 AI 聊天的桌面双屏大眼睛机器人。仓库同时给你**两套完整路线**：零门槛 Arduino 独立桌宠版，以及接入开源 `xiaozhi-esp32` 小智语音版。

---

## 1. 两种玩法对比（怎么选？）

| 对比维度 | 路线 A：`arduino-ai-bot/`（独立 AI 桌宠） | 路线 B：`xiaozhi-board/`（接入开源小智固件） |
| :--- | :--- | :--- |
| **一句话定位** | 拿到手边零件就能跑，手机网页收音对话 | 补一块麦克风，直接变成正宗“小智 AI”语音机器人 |
| **是否需要麦克风** | ❌ 不需要（用手机浏览器键盘自带语音输入） | ✅ 需要补一块 `INMP441` I2S 麦克风 |
| **开发工具** | Arduino IDE（只需装 1 个库 `LovyanGFX`） | ESP-IDF（需要拉取 `78/xiaozhi-esp32` 仓库） |
| **AI 语音怎么来** | 固件直连 OpenAI 兼容 API（如免费智谱 `glm-4-flash`），可选运行电脑端 `free_tts_bridge.py` 用 Edge-TTS 发声 | 直接走小智官方服务端全双工语音对话 |
| **本地物理交互** | 黄色按键切 5 种表情；`SW-520D` 倾斜触发蚊香眼 + 喇叭喊“我好晕呐” | 黄色按键短按切表情/长按打断；`SW-520D` 倾斜触发眩晕 + 本地音频 |
| **适合谁** | 想快速点亮双屏、零额外采购、先玩起来 | 想做纯桌面脱机免手机语音对话 |

---

## 2. 它是怎么运转的？（系统框图）

```text
 路线 A（arduino-ai-bot）：
 [手机浏览器 Web UI] ──(Wi-Fi 局域网 / 语音输入)──► [ESP32-S3-N16R8] ──► [OpenAI 兼容 API]
                                                        │   │   │
                        ┌───────────────────────────────┘   │   └───────────────┐
                        ▼                                   ▼                   ▼
              [GC9A01 左/右圆屏]                    [MAX98357A + 喇叭]   [按键 + SW-520D 倾斜]
              (共用 SPI 总线，CS 分开)               (可选接电脑 Edge-TTS 语音桥)

 路线 B（xiaozhi-board）：
 [INMP441 麦克风] ──► [ESP32-S3-N16R8 + xiaozhi-esp32 固件] ◄──► [小智 AI 云端]
                        │                   │                   │
              [GC9A01 左/右圆屏]    [MAX98357A + 喇叭]   [按键 + SW-520D 倾斜]
```

**机械/生活类比**：两块圆形屏就像共用一根水管的两个水龙头（`SCL/SDA/DC/RES/BLK` 并联），唯一分开的是各自的小开关（左眼片选 `CS = GPIO 13`，右眼片选 `CS = GPIO 21`），所以只需要很少的引脚就能分别控制左右眼同步丝滑刷新。

---

## 3. 硬件清单与完整引脚接线表（ESP32-S3-N16R8）

> 所有引脚均已严格避开 N16R8 内部 Octal PSRAM 占用脚（35/36/37）及启动敏感脚。

### 3.1 硬件清单
- 主控：`ESP32-S3-N16R8`（16MB Flash + 8MB OPI PSRAM）
- 显示：`GC9A01` 1.28 寸圆形屏（240×240）× 2
- 功放与喇叭：`MAX98357A` I2S 数字功放模块 + 腔体小喇叭（**严禁把喇叭直接插 ESP32 GPIO**）
- 交互外设：黄色大帽按键模块 × 1、`SW-520D` 滚珠倾斜传感器模块 × 1
- 路线 B 额外需补：`INMP441` I2S 全向数字麦克风模块 × 1

### 3.2 总接线表
| 模块 | 模块引脚 | 接 ESP32-S3 | 说明 |
| :--- | :--- | :--- | :--- |
| **双 GC9A01 圆屏**（并联） | `VCC` / `GND` | `3V3` / `GND` | 两块屏并联供电 |
| | `SCL` (SCLK) | `GPIO 12` | 两块屏并联 |
| | `SDA` (MOSI) | `GPIO 11` | 两块屏并联 |
| | `DC` | `GPIO 10` | 两块屏并联 |
| | `RES` (RST) | `GPIO 9` | 两块屏并联 |
| | `BLK` (BL) | `GPIO 14` | 两块屏并联（也可直连 `3V3` 常亮） |
| | **左眼 `CS`** | **`GPIO 13`** | 左眼独立片选 |
| | **右眼 `CS`** | **`GPIO 21`** | 右眼独立片选 |
| **MAX98357A 功放** | `DIN` / `BCLK` / `LRC` | `GPIO 7` / `15` / `16` | `VIN` 接 `5V`，`GND` 接 `GND`，`+/-` 接喇叭红黑线 |
| **INMP441 麦克风**（仅路线 B） | `WS` / `SCK` / `SD` | `GPIO 4` / `5` / `6` | `VDD` 接 `3V3`，`GND` 和 `L/R` 均接 `GND` |
| **黄色按键模块** | `VCC` / `GND` / `OUT` | `3V3` / `GND` / **`GPIO 1`** | 切表情（路线 B 长按可打断对话） |
| **SW-520D 倾斜模块** | `VCC` / `GND` / `DO` | `3V3` / `GND` / **`GPIO 2`** | 倾斜触发蚊香眼 + 播“我好晕呐” |

---

## 4. 怎么用 / 怎么跑起来

### 4.1 路线 A：Arduino IDE 编译烧录（详细见 [arduino-ai-bot/README.md](arduino-ai-bot/README.md)）
1. **安装开发板包与唯一第三方库**：
   - 开发板包：`esp32 by Espressif Systems`（**3.x 版本**）
   - 库管理搜并安装：**`LovyanGFX`**
2. **打开工程并填配置占位符**：
   用 Arduino IDE 打开 `arduino-ai-bot/esp32s3_dual_eye_bot/esp32s3_dual_eye_bot.ino`，把顶部的脱敏占位符改成你自己的值：
   ```cpp
   const char* WIFI_SSID    = "YOUR_WIFI_SSID";       // 改成你的 2.4GHz Wi-Fi 名称
   const char* WIFI_PASS    = "YOUR_WIFI_PASSWORD";   // 改成你的 Wi-Fi 密码
   const char* AI_API_URL   = "https://your-openai-compatible-endpoint/v1/chat/completions";
   const char* AI_API_MODEL = "glm-5.3-flash";        // 按你的服务商模型名修改（如 glm-4-flash）
   const char* AI_API_KEY   = "YOUR_API_KEY";         // 改成你自己的 API Key
   ```
   > 即使暂时不填 Wi-Fi / 连不上网，开机 8 秒后依然可以正常玩双屏大眼睛、按键和倾斜传感器。
3. **检查 Arduino IDE「工具」菜单 3 个关键选项**：
   - **开发板**：`ESP32S3 Dev Module`
   - **Flash Size**：`16MB (128Mb)`
   - **PSRAM**：`OPI PSRAM`（**N16R8 必选，不选会黑屏！**）
4. **上传并打开串口监视器（115200）**，手机连同一 Wi-Fi 打开串口打印的 `http://192.168.x.x` 即可开始对话。
5. **可选 Python 辅助工具**：
   - 生成真声“哎呀，我好晕呐！”替换内置卡通滑音：
     ```powershell
     python arduino-ai-bot/tools/make_dizzy_audio.py
     ```
     运行后会覆盖 `arduino-ai-bot/esp32s3_dual_eye_bot/dizzy_audio.h`，重新上传一次 Arduino 固件即可生效。
   - 启动电脑端免费 Edge-TTS 语音桥（让 AI 回复从喇叭说出来，依赖 `edge-tts` 与 `ffmpeg`）：
     ```powershell
     python arduino-ai-bot/tools/free_tts_bridge.py
     ```
     默认监听端口 `5050`，把终端打印的局域网地址填进手机网页的“语音桥地址”即可。

### 4.2 路线 B：接入 `xiaozhi-esp32` 编译烧录（详细见 [xiaozhi-board/README.md](xiaozhi-board/README.md)）
1. 拉取官方仓库：`git clone https://github.com/78/xiaozhi-esp32.git`
2. 把本仓库的 `xiaozhi-board/boards/dual-eye-s3-wifi/` 整个文件夹复制到 `xiaozhi-esp32/main/boards/` 下。
3. 按 `xiaozhi-board/README.md` 在 `main/Kconfig.projbuild`、`main/CMakeLists.txt`、`main/idf_component.yml` 各加几行注册板子。
4. 编译烧录：
   ```bash
   idf.py set-target esp32s3
   idf.py menuconfig   # Board Type 选 "Dual Eye GC9A01 ESP32-S3 (WiFi)"，Flash 16MB，PSRAM Octal Mode
   idf.py build flash monitor
   ```
5. 按键或倾斜如果触发方向反了，把 `xiaozhi-board/boards/dual-eye-s3-wifi/config.h` 里的 `EMOTION_BUTTON_ACTIVE_LEVEL` 或 `TILT_SENSOR_ACTIVE_LEVEL` 从 `0` 改成 `1`。

### 4.3 Windows 中文路径编译提示
- 如果本机用户名或工程所在路径包含中文/空格，Arduino CLI、ESP-IDF (`idf.py`) 或某些编译链接器可能报错。
- 建议把本仓库或 `xiaozhi-esp32` 放在**纯英文、无空格路径**（例如 `C:\_dev\work\esp32s3-dual-eye`）下编译；如遇工具报错，可将当前终端的 `TEMP`/`TMP` 指向英文临时目录（如 `C:\temp`）。

---

## 5. 文件夹大白话地图

| 路径 | 大白话说明 |
| :--- | :--- |
| `arduino-ai-bot/` | **路线 A：独立 AI 桌宠固件** |
| `arduino-ai-bot/esp32s3_dual_eye_bot/esp32s3_dual_eye_bot.ino` | 主程序：Wi-Fi、表情状态机、I2S 播放、AI 接口调用、Web 服务 |
| `arduino-ai-bot/esp32s3_dual_eye_bot/dual_gc9a01.h` | 双 GC9A01 圆形屏的 LovyanGFX 驱动与引脚定义 |
| `arduino-ai-bot/esp32s3_dual_eye_bot/dizzy_audio.h` | 内置“我好晕呐”音频数据头文件 |
| `arduino-ai-bot/esp32s3_dual_eye_bot/web_ui.h` | 内嵌在固件里的手机网页控制台（已脱敏局域网 IP 示例） |
| `arduino-ai-bot/tools/free_tts_bridge.py` | 电脑端免费 Edge-TTS 语音桥脚本（监听 5050 端口，依赖 `edge-tts` + `ffmpeg`） |
| `arduino-ai-bot/tools/make_dizzy_audio.py` | 把 TTS 真声转成 C 数组覆盖 `dizzy_audio.h` 的生成脚本 |
| `xiaozhi-board/` | **路线 B：`xiaozhi-esp32` 板级适配包** |
| `xiaozhi-board/boards/dual-eye-s3-wifi/config.h` | 小智版引脚与极性配置（音频、双屏、按键、倾斜） |
| `xiaozhi-board/boards/dual-eye-s3-wifi/config.json` | 板级构建配置 |
| `xiaozhi-board/boards/dual-eye-s3-wifi/dual_eye_board.cc` | 板级初始化与交互事件绑定 |
| `xiaozhi-board/boards/dual-eye-s3-wifi/dual_eye_display.h / .cc` | 双圆屏显示与表情驱动实现 |

---

## 6. 版本与未入库说明

- **当前版本 Tag**：`v1.0.0`
- **已脱敏 / 未入库内容**：
  - `arduino-ai-bot/esp32s3_dual_eye_bot/esp32s3_dual_eye_bot.ino` 中的 `WIFI_SSID`、`WIFI_PASS`、`AI_API_URL`、`AI_API_KEY` 已全部替换为占位符。
  - `arduino-ai-bot/tools/free_tts_bridge.py` 与 `web_ui.h` 中的局域网 IP 示例已脱敏为通用示例值。
  - 编译缓存与本地临时音频均未入库，绝不包含任何个人 API Key 或真实 Wi-Fi 密码。

---

## 7. 给未来 AI 的接手卡片

- **核心入口文件**：
  - 路线 A：`arduino-ai-bot/esp32s3_dual_eye_bot/esp32s3_dual_eye_bot.ino`、`dual_gc9a01.h`、`web_ui.h`
  - 路线 B：`xiaozhi-board/boards/dual-eye-s3-wifi/config.h`、`dual_eye_board.cc`、`dual_eye_display.cc`
  - 语音工具：`arduino-ai-bot/tools/free_tts_bridge.py`、`arduino-ai-bot/tools/make_dizzy_audio.py`
- **依赖的本机工具链**：
  - 路线 A：Arduino IDE / `esp32` 核心 3.x + `LovyanGFX` 库
  - 路线 B：ESP-IDF + 外部 `xiaozhi-esp32` 仓库
  - Python 工具：Python 3 + `edge-tts` + `ffmpeg`（均在 PATH）
- **修改后怎么验证**：
  - 改 `arduino-ai-bot/` → 检查是否仍保持占位符脱敏、在 Arduino IDE（`ESP32S3 Dev Module` + `16MB` + `OPI PSRAM`）中编译通过。
  - 改 `xiaozhi-board/` → 拷入 `xiaozhi-esp32/main/boards/` 后跑 `idf.py build` 验证无编译错误。
  - 提交前绝不把真实 Wi-Fi 密码或 API Key 写进代码。
- **绝对不能踩的坑**：
  - **PSRAM 选项不能错**：N16R8 必须选 `OPI PSRAM`（ESP-IDF 里是 Octal Mode），因为双 240×240 画布和 512KB WAV 缓冲全放在 PSRAM 里，选错必黑屏或重启。
  - **不要改 35/36/37 脚**：这些是 N16R8 内部 PSRAM 占用脚。
  - **不要直推喇叭**：必须经过 `MAX98357A` I2S 功放模块。
  - **保持 `config.h` 与 `dual_gc9a01.h` 引脚一致**：两套路线共用同一套接线，修改引脚时需同步检查两处。
