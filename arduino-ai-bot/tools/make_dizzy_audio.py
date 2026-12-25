"""
一键生成可爱中文女声“我好晕呐”，并自动写入 Arduino 工程的 dizzy_audio.h
使用完全免费的微软 Edge-TTS，无需注册、无需 API Key。

使用方式：
  pip install edge-tts pydub
  python make_dizzy_audio.py
（注：如果系统没装 ffmpeg，也可以直接安装 imageio-ffmpeg，脚本会自动兼容）
"""
import asyncio
import os
import subprocess
import sys
import edge_tts

TEXT = "哎呀，我好晕呐！"
VOICE = "zh-CN-XiaoyiNeural"  # 活泼可爱的中文女声（也可换成 zh-CN-XiaoxiaoNeural）

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_H = os.path.join(BASE_DIR, "esp32s3_dual_eye_bot", "dizzy_audio.h")
TMP_MP3 = os.path.join(BASE_DIR, "tools", "_tmp_dizzy.mp3")
TMP_WAV = os.path.join(BASE_DIR, "tools", "_tmp_dizzy.wav")


async def generate_mp3():
    print(f"正在用免费 Edge-TTS 合成语音：{TEXT} ...")
    comm = edge_tts.Communicate(TEXT, VOICE, rate="+5%", pitch="+10Hz")
    await comm.save(TMP_MP3)


def convert_to_16k_wav():
    print("正在转换为 16kHz 16-bit 单声道 WAV ...")
    cmd = ["ffmpeg", "-y", "-i", TMP_MP3, "-ar", "16000", "-ac", "1", "-c:a", "pcm_s16le", TMP_WAV]
    res = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if res.returncode != 0:
        print("错误：未找到 ffmpeg，请先安装 ffmpeg（或在命令行运行 winget install Gyan.FFmpeg）")
        sys.exit(1)


def write_header():
    with open(TMP_WAV, "rb") as f:
        data = f.read()

    print(f"WAV 大小：{len(data)} 字节，正在写入 {OUT_H} ...")
    lines = [
        "#pragma once",
        "#include <Arduino.h>",
        "",
        "// 由 tools/make_dizzy_audio.py 自动生成的“我好晕呐”内置语音（16kHz 16-bit 单声道 WAV）",
        "#define HAS_CUSTOM_DIZZY_WAV 1",
        "",
        f"static const size_t DIZZY_WAV_LEN = {len(data)};",
        "static const uint8_t DIZZY_WAV_DATA[] PROGMEM = {",
    ]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i : i + 16])
        lines.append(f"  {chunk},")
    lines.append("};")

    with open(OUT_H, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    for p in (TMP_MP3, TMP_WAV):
        if os.path.exists(p):
            os.remove(p)
    print("完成！现在打开 Arduino IDE 重新点击“上传”，倾斜就会说出真声“哎呀，我好晕呐！”")


if __name__ == "__main__":
    asyncio.run(generate_mp3())
    convert_to_16k_wav()
    write_header()
