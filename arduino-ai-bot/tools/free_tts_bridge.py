"""
电脑端免费 Edge-TTS 语音桥（零额外依赖版，仅需已安装的 edge-tts + ffmpeg）
作用：把手机网页里 AI 生成的文字回复，实时转成 16kHz 16-bit 单声道 WAV 音频，
     让手机网页推送给 ESP32-S3，直接从你的 MAX98357A 小喇叭播出来！

启动方式：
  python free_tts_bridge.py
"""
import asyncio
import os
import socket
import subprocess
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs
import edge_tts

VOICE = "zh-CN-XiaoyiNeural"
PORT = 5050


def get_local_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("8.8.8.8", 80))
        return s.getsockname()[0]
    except Exception:
        return "127.0.0.1"
    finally:
        s.close()


class TTSHandler(BaseHTTPRequestHandler):
    def _send_cors(self):
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "*")

    def do_OPTIONS(self):
        self.send_response(204)
        self._send_cors()
        self.end_headers()

    def do_GET(self):
        parsed = urlparse(self.path)
        if parsed.path != "/tts":
            self.send_response(200)
            self._send_cors()
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.end_headers()
            self.wfile.write("Free Edge-TTS Bridge is running! Use /tts?text=你好".encode("utf-8"))
            return

        qs = parse_qs(parsed.query)
        text = (qs.get("text", [""])[0]).strip()
        if not text:
            self.send_response(400)
            self._send_cors()
            self.end_headers()
            return

        print(f"[TTS] 合成语音: {text}", flush=True)
        try:
            with tempfile.TemporaryDirectory() as tmp:
                mp3_path = os.path.join(tmp, "out.mp3")
                wav_path = os.path.join(tmp, "out.wav")

                async def _gen():
                    comm = edge_tts.Communicate(text, VOICE, rate="+5%")
                    await comm.save(mp3_path)

                asyncio.run(_gen())
                subprocess.run(
                    ["ffmpeg", "-y", "-i", mp3_path, "-ar", "16000", "-ac", "1", "-c:a", "pcm_s16le", wav_path],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    check=True,
                )
                with open(wav_path, "rb") as f:
                    wav_bytes = f.read()

            self.send_response(200)
            self._send_cors()
            self.send_header("Content-Type", "audio/wav")
            self.send_header("Content-Length", str(len(wav_bytes)))
            self.end_headers()
            self.wfile.write(wav_bytes)
        except Exception as e:
            print(f"[TTS] 合成失败: {e}", flush=True)
            self.send_response(500)
            self._send_cors()
            self.end_headers()
            self.wfile.write(str(e).encode("utf-8"))


if __name__ == "__main__":
    ip = get_local_ip()
    print("============================================================", flush=True)
    print("免费 Edge-TTS 语音桥已启动！", flush=True)
    print(f"手机网页【电脑 Edge-TTS 语音桥地址】填：http://{ip}:{PORT}/tts", flush=True)
    print("============================================================", flush=True)
    ThreadingHTTPServer(("0.0.0.0", PORT), TTSHandler).serve_forever()
