# ESP32-S3 双圆屏大眼睛 × 小智 AI（`xiaozhi-esp32`）集成方案

本目录提供一套完整的自定义板级代码（`dual-eye-s3-wifi`），直接放入开源项目 `xiaozhi-esp32/main/boards/` 即可编译烧录。

---

## 一、 硬件缺口提醒（非常重要！）

根据你发来的现场照片，**必须先补齐 2 个小模块**：
- 砍掉天问 ASRPRO 2.0 之后，ESP32-S3 自己**没有内置功放和麦克风**。
- **千万不要把图 2 的红黑线喇叭直接插到 ESP32-S3 的 GPIO 上**（推不动且容易烧 IO 口）。
- 补买小智官方标配的 2 个几块钱模块即可一步到位：
  1. **`MAX98357A` I2S 数字功放模块**（接你手头的腔体喇叭）
  2. **`INMP441` I2S 全向数字麦克风模块**（负责收音，给小智 AI 自由对话）

---

## 二、 一步到位总接线表（ESP32-S3-N16R8）

> 所有引脚已严格避开 N16R8 内部 PSRAM 占用脚（35/36/37）及启动敏感脚，音频脚 100% 沿用小智官方默认。

### 1. 两块 GC9A01 1.28寸圆形屏（共用总线，只分开 CS）
| GC9A01 引脚 | 接 ESP32-S3 引脚 | 说明 |
| :--- | :--- | :--- |
| `VCC` | `3V3` | 两块屏并联 |
| `GND` | `GND` | 两块屏并联 |
| `SCL` (SCLK) | `GPIO 12` | 两块屏并联 |
| `SDA` (MOSI) | `GPIO 11` | 两块屏并联 |
| `DC` | `GPIO 10` | 两块屏并联 |
| `RES` (RST) | `GPIO 9` | 两块屏并联 |
| `BLK` (BL) | `GPIO 14` | 两块屏并联（也可直接接 3V3 常亮） |
| **左眼 `CS`** | **`GPIO 13`** | 左眼独立片选 |
| **右眼 `CS`** | **`GPIO 21`** | 右眼独立片选 |

### 2. 物理交互外设（你手头已有的模块）
| 模块 | 模块引脚 | 接 ESP32-S3 引脚 | 说明 |
| :--- | :--- | :--- | :--- |
| 黄色按键模块 | `VCC` / `GND` / `OUT` | `3V3` / `GND` / **`GPIO 1`** | 短按循环切表情；长按触发/打断 AI 对话 |
| SW-520D 倾斜模块 | `VCC` / `GND` / `DO` | `3V3` / `GND` / **`GPIO 2`** | 倾斜触发眩晕蚊香眼 + 秒播“我好晕呐” |

> **小提示**：如果接好后发现按键或倾斜是反着触发的（松手触发/放平眩晕），直接去 `config.h` 里把 `EMOTION_BUTTON_ACTIVE_LEVEL` 或 `TILT_SENSOR_ACTIVE_LEVEL` 从 `0` 改成 `1` 即可。SW-520D 模块上的蓝色电位器可以微调倾斜灵敏度。

### 3. 音频模块（买到后直接按表插上，不改代码）
| 模块 | 模块引脚 | 接 ESP32-S3 引脚 | 说明 |
| :--- | :--- | :--- | :--- |
| `INMP441` 麦克风 | `WS` / `SCK` / `SD` | `GPIO 4` / `GPIO 5` / `GPIO 6` | `VDD` 接 `3V3`，`GND` 和 `L/R` 均接 `GND` |
| `MAX98357A` 功放 | `DIN` / `BCLK` / `LRC` | `GPIO 7` / `GPIO 15` / `GPIO 16` | `VIN` 接 `5V`，`GND` 接 `GND`，`+/-` 接喇叭红黑线 |

---

## 三、 接入 `xiaozhi-esp32` 编译烧录步骤

### 1. 拉取官方仓库并拷贝板级代码
```bash
git clone https://github.com/78/xiaozhi-esp32.git
cd xiaozhi-esp32
```
把本目录下的 `boards/dual-eye-s3-wifi` 整个文件夹复制到 `xiaozhi-esp32/main/boards/` 下。

### 2. 注册新板子（改 2 个文件，各加 3 行）
1. 打开 `main/Kconfig.projbuild`，在 `choice BOARD_TYPE` 里加上：
   ```kconfig
   config BOARD_TYPE_DUAL_EYE_S3_WIFI
       bool "Dual Eye GC9A01 ESP32-S3 (WiFi)"
   ```
2. 打开 `main/CMakeLists.txt`，在判断 `BOARD_TYPE` 的地方加上：
   ```cmake
   elseif(CONFIG_BOARD_TYPE_DUAL_EYE_S3_WIFI)
       set(BOARD_TYPE "dual-eye-s3-wifi")
   ```
3. 打开 `main/idf_component.yml`，确认包含 GC9A01 驱动依赖（如果没有就加上）：
   ```yaml
   espressif/esp_lcd_gc9a01: "^2.0.1"
   ```

### 3. 把“我好晕呐”做成内置秒播音频
1. 用任意 TTS 网站（如剪映/豆包/Edge-TTS）生成一句可爱的“我好晕呐”，保存为 `dizzy.mp3`。
2. 用小智仓库自带的转换脚本把 `dizzy.mp3` 转成小智专用的 `dizzy.p3` 格式：
   ```bash
   python scripts/p3_tools/convert_audio_to_p3.py dizzy.mp3 main/assets/zh-CN/dizzy.p3
   ```
3. 在 `main/assets/lang_config.h`（或 `CMakeLists.txt` 的音频资源列表）里照着 `exclamation.p3` 的写法加上 `dizzy.p3`，然后把 `dual_eye_board.cc` 顶部的 `// #define HAS_LOCAL_DIZZY_SOUND` 取消注释即可！

### 4. 选择板子、编译并烧录
```bash
idf.py set-target esp32s3
idf.py menuconfig
# 进入 Xiaozhi Assistant -> Board Type -> 选择 "Dual Eye GC9A01 ESP32-S3 (WiFi)"
# 确认 Serial flasher config -> Flash size 为 16MB
# 确认 Component config -> ESP PSRAM -> Mode 为 Octal Mode (N16R8)

idf.py build flash monitor
```
烧录完成后，手机连接热点 `Xiaozhi-XXXX` 访问 `192.168.4.1` 配网并绑定小智后台即可自由对话！
