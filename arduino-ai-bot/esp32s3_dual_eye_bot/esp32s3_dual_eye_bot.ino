/*
 * ESP32-S3-N16R8 双 GC9A01 大眼睛 + MAX98357A 喇叭 + 按钮 + 倾斜传感器 + 手机收音免费 AI 桌宠
 *
 * 【Arduino IDE 必选设置】（工具菜单里检查以下 3 项，否则会编译或运行异常）：
 *  1. 开发板：ESP32S3 Dev Module
 *  2. Flash Size：16MB (128Mb)
 *  3. PSRAM：OPI PSRAM   <-- N16R8 必须选 OPI PSRAM！
 *
 * 【唯一需要安装的第三方库】：
 *  在 Arduino IDE 左侧“库管理”搜并安装：LovyanGFX
 *  （其余 WiFi / WebServer / ESP_I2S 均为 ESP32 开发板包自带，无需额外安装）
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESP_I2S.h>
#include <cmath>

#include "dual_gc9a01.h"
#include "dizzy_audio.h"
#include "web_ui.h"

// ============================================================================
// 1. 在这里填入你家里的 Wi-Fi 名称和密码（仅支持 2.4GHz Wi-Fi）
//    提示：即使暂时不填/连不上 Wi-Fi，开机 8 秒后依然可以正常玩双屏眼睛、按键和倾斜！
// ============================================================================
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";

// 内置中转站 API 配置（仅保存在 ESP32 后端固件中，前端网页绝不暴露）
const char* AI_API_URL   = "https://your-openai-compatible-endpoint/v1/chat/completions";
const char* AI_API_MODEL = "glm-5.3-flash";
const char* AI_API_KEY   = "YOUR_API_KEY";

// ============================================================================
// 2. 全局对象与表情状态定义
// ============================================================================
enum EyeMood {
  MOOD_NORMAL = 0,
  MOOD_HAPPY,
  MOOD_SAD,
  MOOD_ANGRY,
  MOOD_SLEEP,
  MOOD_DIZZY,
  MOOD_LISTENING,
  MOOD_SPEAKING
};

LGFX_GC9A01_Left  lcdLeft;
LGFX_GC9A01_Right lcdRight;

// 两块 240x240 的内存画布（放在 8MB PSRAM 里，彻底消除闪烁，实现双屏同步丝滑刷新）
LGFX_Sprite sprLeft(&lcdLeft);
LGFX_Sprite sprRight(&lcdRight);

I2SClass  i2s;
WebServer server(80);

volatile EyeMood g_currentMood = MOOD_NORMAL;
volatile EyeMood g_manualMood  = MOOD_NORMAL;
volatile EyeMood g_afterSpeakMood = MOOD_NORMAL;
volatile bool    g_isDizzy     = false;

// 音频播放任务共享缓冲（PSRAM 512KB，可存约 16 秒 16kHz 16bit 单声道 WAV）
static const size_t MAX_WAV_BUF = 512 * 1024;
uint8_t* g_netWavBuf = nullptr;
size_t   g_netWavLen = 0;

volatile bool g_reqPlayDizzy  = false;
volatile bool g_reqPlayNetWav = false;

// ============================================================================
// 3. 工具函数：情绪字符串解析与手动循环切换
// ============================================================================
EyeMood parseMoodStr(const String& s) {
  if (s == "happy")     return MOOD_HAPPY;
  if (s == "sad")       return MOOD_SAD;
  if (s == "angry")     return MOOD_ANGRY;
  if (s == "sleep")     return MOOD_SLEEP;
  if (s == "dizzy")     return MOOD_DIZZY;
  if (s == "listening") return MOOD_LISTENING;
  if (s == "speaking")  return MOOD_SPEAKING;
  return MOOD_NORMAL;
}

void cycleManualMood() {
  if (g_isDizzy) return; // 眩晕期间忽略切表情
  switch (g_manualMood) {
    case MOOD_NORMAL: g_manualMood = MOOD_HAPPY;  break;
    case MOOD_HAPPY:  g_manualMood = MOOD_SAD;    break;
    case MOOD_SAD:    g_manualMood = MOOD_ANGRY;  break;
    case MOOD_ANGRY:  g_manualMood = MOOD_SLEEP;  break;
    case MOOD_SLEEP:  g_manualMood = MOOD_NORMAL; break;
    default:          g_manualMood = MOOD_NORMAL; break;
  }
  g_currentMood = g_manualMood;
  Serial.printf("[按键] 切换表情 -> %d\n", (int)g_currentMood);
}

// ============================================================================
// 4. 矢量大眼睛绘制引擎（运行在 Core 1，独立于网络与音频）
// ============================================================================
void drawSpiralDizzy(LGFX_Sprite& spr, int cx, int cy, float phase, uint16_t color) {
  const float maxTheta = 6.28318f * 3.2f;
  for (float theta = 0.0f; theta < maxTheta; theta += 0.06f) {
    float r = 4.5f * theta;
    if (r > 88.0f) break;
    int px = cx + (int)(r * cosf(theta + phase));
    int py = cy + (int)(r * sinf(theta + phase));
    spr.fillCircle(px, py, 5, color);
  }
}

void renderOneEye(LGFX_Sprite& spr, EyeMood mood, bool isLeft,
                  float blinkRatio, int lookX, int lookY, float animT) {
  spr.fillScreen(TFT_BLACK);

  const uint16_t COL_CYAN  = spr.color565(0, 235, 255);
  const uint16_t COL_BLUE  = spr.color565(70, 150, 255);
  const uint16_t COL_RED   = spr.color565(255, 70, 50);
  const uint16_t COL_SLEEP = spr.color565(40, 140, 180);
  const uint16_t COL_DIZZY = spr.color565(255, 220, 60);

  int cx = 120 + lookX;
  int cy = 120 + lookY;

  // 眩晕：双旋转蚊香圈
  if (mood == MOOD_DIZZY) {
    float dir = isLeft ? 1.0f : -1.0f;
    drawSpiralDizzy(spr, 120, 120, animT * 8.0f * dir, COL_DIZZY);
    return;
  }

  // 睡觉：眯眼呼吸细缝
  if (mood == MOOD_SLEEP) {
    int breathe = (int)(sinf(animT * 2.0f) * 5.0f);
    spr.fillRoundRect(45, 114 + breathe, 150, 14, 7, COL_SLEEP);
    return;
  }

  // 主体大眼睛尺寸与颜色
  int eyeW = 116;
  int eyeH = 136;
  uint16_t color = COL_CYAN;

  if (mood == MOOD_LISTENING) {
    eyeW = 128;
    eyeH = 148;
  } else if (mood == MOOD_SPEAKING) {
    int pulse = (int)(sinf(animT * 14.0f) * 12.0f);
    eyeH = 128 + pulse;
  } else if (mood == MOOD_HAPPY) {
    int bounce = (int)(fabsf(sinf(animT * 6.0f)) * -12.0f);
    cy += bounce;
  } else if (mood == MOOD_SAD) {
    color = COL_BLUE;
    // 委屈微颤效果
    cx += (int)(sinf(animT * 18.0f) * 2.0f);
    cy += 16;
    eyeW = 112;
    eyeH = 118;
  } else if (mood == MOOD_ANGRY) {
    // 气得高频发抖 + 怒气呼吸起伏 + 颜色在深红/亮橙红间脉冲闪烁
    int pulseColor = (int)(127.0f + 127.0f * sinf(animT * 10.0f));
    color = spr.color565(255, 45 + pulseColor / 6, 35);
    cx += (int)(sinf(animT * 36.0f) * 3.5f);
    cy += (int)(cosf(animT * 28.0f) * 2.5f);
    int ragePulse = (int)(sinf(animT * 8.0f) * 10.0f);
    eyeW = 118 + ragePulse / 2;
    eyeH = 122 + ragePulse;
  }

  int curH = max(10, (int)(eyeH * blinkRatio));
  int radius = min(36, curH / 2);

  spr.fillRoundRect(cx - eyeW / 2, cy - curH / 2, eyeW, curH, radius, color);

  // 叠加黑色眼睑遮罩，做出灵动眉眼
  if (mood == MOOD_HAPPY && blinkRatio > 0.5f) {
    // 弯月笑眼
    spr.fillCircle(cx, cy + 78, 72, TFT_BLACK);
  } else if (mood == MOOD_SAD) {
    // 大幅强化八字委屈眼睑（外眼角大幅压低，形成鲜明八字眉）
    if (isLeft) {
      spr.fillTriangle(0, 0, 240, 0, 0, 152, TFT_BLACK);
      spr.fillTriangle(0, 0, 240, 0, 240, 68, TFT_BLACK);
    } else {
      spr.fillTriangle(0, 0, 240, 0, 240, 152, TFT_BLACK);
      spr.fillTriangle(0, 0, 240, 0, 0, 68, TFT_BLACK);
    }
    // 眼底水光反光 + 循环往下滴落的大颗动态眼泪
    uint16_t tearCol = spr.color565(135, 225, 255);
    spr.fillCircle(cx - 20, cy + 28, 7, TFT_WHITE); // 泪光高光点
    float dropP = fmodf(animT * 1.15f, 1.0f);       // 0.0 -> 1.0 循环下落
    int tearX = isLeft ? (cx - 26) : (cx + 26);
    int tearY = cy + 42 + (int)(dropP * 68.0f);
    if (tearY < 226) {
      // 水滴形眼泪（下方圆球 + 上方尖角）
      spr.fillCircle(tearX, tearY, 9, tearCol);
      spr.fillTriangle(tearX - 8, tearY - 2, tearX + 8, tearY - 2, tearX, tearY - 18, tearCol);
      spr.fillCircle(tearX - 2, tearY - 1, 2, TFT_WHITE);
    }
  } else if (mood == MOOD_ANGRY) {
    // 倒八字怒眉随怒气上下狠狠压动
    int browDrop = (int)(sinf(animT * 8.0f) * 10.0f);
    if (isLeft) {
      spr.fillTriangle(0, 0, 240, 0, 240, 126 + browDrop, TFT_BLACK);
      spr.fillTriangle(0, 0, 240, 0, 0, 56 + browDrop / 2, TFT_BLACK);
    } else {
      spr.fillTriangle(0, 0, 240, 0, 0, 126 + browDrop, TFT_BLACK);
      spr.fillTriangle(0, 0, 240, 0, 240, 56 + browDrop / 2, TFT_BLACK);
    }
  }
}

// Core 1 独立刷屏任务：保证两只眼睛高度同步
void eyeRenderTask(void* param) {
  unsigned long nextBlinkMs = millis() + 2500;
  unsigned long blinkStartMs = 0;
  bool blinking = false;

  unsigned long nextLookMs = millis() + 3000;
  float curLookX = 0, curLookY = 0;
  float targetLookX = 0, targetLookY = 0;

  while (true) {
    unsigned long now = millis();
    float animT = now / 1000.0f;
    EyeMood mood = g_currentMood;

    // 1. 自动眨眼
    float blinkRatio = 1.0f;
    if (mood != MOOD_SLEEP && mood != MOOD_DIZZY) {
      if (!blinking && now >= nextBlinkMs) {
        blinking = true;
        blinkStartMs = now;
      }
      if (blinking) {
        float p = (now - blinkStartMs) / 180.0f;
        if (p >= 1.0f) {
          blinking = false;
          nextBlinkMs = now + 2500 + (esp_random() % 3000);
        } else {
          blinkRatio = fabsf(1.0f - 2.0f * p);
          if (blinkRatio < 0.08f) blinkRatio = 0.08f;
        }
      }
    }

    // 2. 正常状态下随机东张西望
    if (mood == MOOD_NORMAL) {
      if (now >= nextLookMs) {
        targetLookX = (float)((int)(esp_random() % 45) - 22);
        targetLookY = (float)((int)(esp_random() % 25) - 12);
        nextLookMs = now + 2000 + (esp_random() % 3500);
      }
    } else {
      targetLookX = 0;
      targetLookY = 0;
    }
    curLookX += (targetLookX - curLookX) * 0.2f;
    curLookY += (targetLookY - curLookY) * 0.2f;

    // 3. 同步渲染并推送到左、右两块 GC9A01
    renderOneEye(sprLeft,  mood, true,  blinkRatio, (int)curLookX, (int)curLookY, animT);
    renderOneEye(sprRight, mood, false, blinkRatio, (int)curLookX, (int)curLookY, animT);

    sprLeft.pushSprite(0, 0);
    sprRight.pushSprite(0, 0);

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ============================================================================
// 5. 音频播放后台任务（驱动 MAX98357A，不阻塞眼睛动画和网页）
// ============================================================================
void playFallbackDizzyBeep() {
  // 开箱默认：实时合成一段 1.2 秒的卡通“晕眩滑音”（验证 MAX98357A 接线用）
  const int sampleRate = 16000;
  const int totalSamples = sampleRate * 12 / 10;
  int16_t chunk[256];
  float phase = 0.0f;

  for (int i = 0; i < totalSamples; i += 256) {
    int n = min(256, totalSamples - i);
    for (int j = 0; j < n; ++j) {
      float t = (float)(i + j) / sampleRate;
      float freq = 520.0f + 260.0f * sinf(2.0f * 3.14159f * 3.5f * t);
      phase += 2.0f * 3.14159f * freq / sampleRate;
      chunk[j] = (int16_t)(sinf(phase) * 9000.0f);
    }
    i2s.write((uint8_t*)chunk, n * sizeof(int16_t));
  }
}

// 通用可靠 WAV 播放器：自动跳过 ffmpeg 插入的 LIST/INFO 元数据块，
// 找到真正的 "data" 块后通过片内缓冲分块送给 MAX98357A，100% 避免 playWAV() 哑火
void playWavReliable(const uint8_t* wavData, size_t wavLen) {
  if (!wavData || wavLen < 44) return;

  // 在前 256 字节内搜索 "data" 块标识
  size_t pos = 12;
  size_t searchLimit = min(wavLen - 8, (size_t)256);
  size_t pcmOffset = 44;
  size_t pcmLen = wavLen - 44;

  while (pos + 8 <= searchLimit) {
    if (wavData[pos] == 'd' && wavData[pos + 1] == 'a' &&
        wavData[pos + 2] == 't' && wavData[pos + 3] == 'a') {
      uint32_t chunkLen = (uint32_t)wavData[pos + 4] |
                          ((uint32_t)wavData[pos + 5] << 8) |
                          ((uint32_t)wavData[pos + 6] << 16) |
                          ((uint32_t)wavData[pos + 7] << 24);
      pcmOffset = pos + 8;
      pcmLen = min((size_t)chunkLen, wavLen - pcmOffset);
      break;
    }
    pos++;
  }

  Serial.printf("[音频] 开始输出 PCM: offset=%u, len=%u 字节\n", (unsigned)pcmOffset, (unsigned)pcmLen);

  // 分块拷贝并转为双声道镜像（左=右），确保无论 MAX98357A 处于左/右/混音声道都 100% 出声
  int16_t monoChunk[256];
  int16_t stereoChunk[512];
  size_t sent = 0;
  while (sent < pcmLen) {
    size_t bytesToRead = min((size_t)sizeof(monoChunk), pcmLen - sent);
    bytesToRead &= ~1; // 保证 16-bit 对齐
    if (bytesToRead == 0) break;
    memcpy(monoChunk, wavData + pcmOffset + sent, bytesToRead);
    size_t samples = bytesToRead / 2;
    for (size_t i = 0; i < samples; ++i) {
      stereoChunk[i * 2]     = monoChunk[i];
      stereoChunk[i * 2 + 1] = monoChunk[i];
    }
    i2s.write((uint8_t*)stereoChunk, samples * 4);
    sent += bytesToRead;
  }

  // 尾部补一小段静音，消除 MAX98357A 停止时的尾音杂声
  memset(stereoChunk, 0, sizeof(stereoChunk));
  i2s.write((uint8_t*)stereoChunk, sizeof(stereoChunk));
}

void audioPlayTask(void* param) {
  while (true) {
    if (g_reqPlayDizzy) {
      g_reqPlayDizzy = false;
      Serial.println("[音频] 播放：哎呀，我好晕呐！");
#if HAS_CUSTOM_DIZZY_WAV
      if (DIZZY_WAV_LEN > 44) {
        playWavReliable(DIZZY_WAV_DATA, DIZZY_WAV_LEN);
      }
#else
      playFallbackDizzyBeep();
#endif
      // 如果是网页按钮手动触发的眩晕（而非倾斜传感器持续歪着），播完稍等片刻恢复原表情
      if (!g_isDizzy && g_currentMood == MOOD_DIZZY) {
        vTaskDelay(pdMS_TO_TICKS(1200));
        if (!g_isDizzy && g_currentMood == MOOD_DIZZY) {
          g_currentMood = g_manualMood;
        }
      }
    }

    if (g_reqPlayNetWav) {
      g_reqPlayNetWav = false;
      if (g_netWavBuf && g_netWavLen > 44) {
        Serial.printf("[音频] 播报 AI 回复语音 (%u 字节)\n", (unsigned)g_netWavLen);
        if (!g_isDizzy) g_currentMood = MOOD_SPEAKING;
        playWavReliable(g_netWavBuf, g_netWavLen);
        if (!g_isDizzy) g_currentMood = g_afterSpeakMood;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(30));
  }
}

// ============================================================================
// 6. 网页与局域网 API 路由（手机浏览器直连）
// ============================================================================
void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html; charset=utf-8", WEB_UI_HTML);
  });

  server.on("/api/mood", HTTP_GET, []() {
    if (server.hasArg("m")) {
      EyeMood m = parseMoodStr(server.arg("m"));
      if (m != MOOD_LISTENING && m != MOOD_SPEAKING && m != MOOD_DIZZY) {
        g_manualMood = m;
      }
      if (!g_isDizzy) g_currentMood = m;
    }
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/dizzy", HTTP_GET, []() {
    g_currentMood = MOOD_DIZZY;
    g_reqPlayDizzy = true;
    server.send(200, "application/json", "{\"ok\":true}");
  });

  // ESP32 后端代理 AI 对话请求：所有连上设备的手机开箱即用，且前端不暴露 API Key
  server.on("/api/chat", HTTP_POST, []() {
    String clientBody = server.arg("plain");
    if (clientBody.length() < 2) {
      server.send(400, "application/json", "{\"error\":\"empty body\"}");
      return;
    }

    if (!g_isDizzy) g_currentMood = MOOD_LISTENING;

    // 从前端 JSON {"messages":[...]} 中拼入后端固定的 model 字段
    String reqPayload;
    int bracePos = clientBody.indexOf('{');
    if (bracePos >= 0) {
      reqPayload = String("{\"model\":\"") + AI_API_MODEL + "\",\"temperature\":0.8," + clientBody.substring(bracePos + 1);
    } else {
      server.send(400, "application/json", "{\"error\":\"invalid json\"}");
      return;
    }

    WiFiClientSecure client;
    client.setInsecure(); // 跳过证书校验，省内存且适配中转站

    HTTPClient http;
    http.setTimeout(25000);
    if (!http.begin(client, AI_API_URL)) {
      server.send(502, "application/json", "{\"error\":\"http begin failed\"}");
      return;
    }
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Authorization", String("Bearer ") + AI_API_KEY);

    int httpCode = http.POST(reqPayload);
    if (httpCode > 0) {
      String resp = http.getString();
      server.send(httpCode, "application/json; charset=utf-8", resp);
    } else {
      String err = String("{\"error\":\"") + http.errorToString(httpCode) + "\"}";
      server.send(502, "application/json", err);
    }
    http.end();
  });

  // 接收手机端转发过来的 16kHz WAV 语音并写入 PSRAM 播放
  server.on(
    "/api/play_wav", HTTP_POST,
    []() {
      if (server.hasArg("after")) {
        g_afterSpeakMood = parseMoodStr(server.arg("after"));
        g_manualMood = g_afterSpeakMood;
      } else {
        g_afterSpeakMood = g_manualMood;
      }
      g_reqPlayNetWav = true;
      server.send(200, "application/json", "{\"ok\":true}");
    },
    []() {
      HTTPUpload& up = server.upload();
      if (up.status == UPLOAD_FILE_START) {
        g_netWavLen = 0;
      } else if (up.status == UPLOAD_FILE_WRITE) {
        if (g_netWavBuf && (g_netWavLen + up.currentSize <= MAX_WAV_BUF)) {
          memcpy(g_netWavBuf + g_netWavLen, up.buf, up.currentSize);
          g_netWavLen += up.currentSize;
        }
      }
    }
  );

  server.begin();
  Serial.println("[网页] 控制面板已启动");
}

// ============================================================================
// 7. 主初始化 setup()
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== ESP32-S3 双屏大眼睛 AI 桌宠启动 ===");

  // 1. 初始化按键与倾斜传感器
  pinMode(PIN_BTN_EMOTION, INPUT_PULLUP);
  pinMode(PIN_TILT_SENSOR, INPUT_PULLUP);

  // 2. 在 8MB PSRAM 中分配网络语音缓存
  g_netWavBuf = (uint8_t*)ps_malloc(MAX_WAV_BUF);
  if (!g_netWavBuf) {
    Serial.println("[警告] PSRAM 未开启！请在 Arduino 工具菜单选择 PSRAM: OPI PSRAM");
  }

  // 3. 初始化左、右两块 GC9A01 圆屏与 PSRAM 双缓冲画布
  lcdLeft.init();
  lcdRight.init();

  sprLeft.setPsram(true);
  sprLeft.setColorDepth(16);
  sprLeft.createSprite(240, 240);

  sprRight.setPsram(true);
  sprRight.setColorDepth(16);
  sprRight.createSprite(240, 240);

  // 4. 启动 Core 1 独立大眼睛渲染任务（立刻点亮双眼）
  xTaskCreatePinnedToCore(eyeRenderTask, "EyeRender", 4096, nullptr, 2, nullptr, 1);

  // 5. 初始化 MAX98357A I2S 功放（用 STEREO 双声道模式，兼容所有 MAX98357A 模块）
  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DIN);
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
    Serial.println("[错误] MAX98357A I2S 初始化失败，请检查引脚！");
  } else {
    xTaskCreatePinnedToCore(audioPlayTask, "AudioPlay", 4096, nullptr, 2, nullptr, 0);
  }

  // 6. 连接 Wi-Fi（最多等 8 秒，连不上也能离线玩眼睛、按键和倾斜）
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("[WiFi] 正在连接 %s ", WIFI_SSID);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 8000) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("[WiFi] 连接成功！请用手机浏览器打开：http://");
    Serial.println(WiFi.localIP());
    setupWebServer();
  } else {
    Serial.println("[WiFi] 未连接，当前以离线模式运行（眼睛/按键/倾斜全功能可用）");
  }
}

// ============================================================================
// 8. 主循环 loop()：处理网页请求 + 按键防抖 + 倾斜眩晕检测
// ============================================================================
void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    server.handleClient();
  }

  static unsigned long lastPoll = 0;
  unsigned long now = millis();
  if (now - lastPoll < 20) return;
  lastPoll = now;

  // --- A. 黄色按键短按检测（带防抖） ---
  static bool lastBtnState = false;
  static unsigned long btnDownMs = 0;
  bool btnPressed = (digitalRead(PIN_BTN_EMOTION) == BTN_ACTIVE_LEVEL);
  if (btnPressed && !lastBtnState) {
    btnDownMs = now;
  } else if (!btnPressed && lastBtnState) {
    if (now - btnDownMs >= 40) {
      cycleManualMood();
    }
  }
  lastBtnState = btnPressed;

  // --- B. SW-520D 倾斜传感器检测（倾斜 180ms 确认触发，放平 1.5 秒恢复） ---
  static int tiltCnt = 0;
  static int flatCnt = 0;
  static unsigned long lastDizzySoundMs = 0;
  bool isTilted = (digitalRead(PIN_TILT_SENSOR) == TILT_ACTIVE_LEVEL);

  if (isTilted) {
    flatCnt = 0;
    if (++tiltCnt >= 9) { // 9 * 20ms = 180ms
      if (!g_isDizzy) {
        g_isDizzy = true;
        g_currentMood = MOOD_DIZZY;
        Serial.println("[倾斜] 检测到歪倒！进入眩晕状态");
        // 4 秒冷却，防止一直歪着时鬼畜复读
        if (now - lastDizzySoundMs > 4000) {
          lastDizzySoundMs = now;
          g_reqPlayDizzy = true;
        }
      }
    }
  } else {
    tiltCnt = 0;
    if (g_isDizzy && ++flatCnt >= 75) { // 75 * 20ms = 1.5s
      g_isDizzy = false;
      g_currentMood = g_manualMood;
      Serial.println("[倾斜] 已放平，恢复原表情");
    }
  }
}
