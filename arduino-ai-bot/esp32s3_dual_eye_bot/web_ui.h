#pragma once
#include <Arduino.h>

// 手机端网页控制台 + 开箱即用 AI 对话界面（API Key 已隐藏在 ESP32 后端，前端不暴露任何密钥）
static const char WEB_UI_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>双屏大眼睛 AI 桌宠控制台</title>
<style>
  :root { --bg:#0b0f17; --card:#141b29; --accent:#00e5ff; --text:#eaf2ff; --muted:#7b8ba8; }
  * { box-sizing:border-box; }
  body { margin:0; font-family:-apple-system,BlinkMacSystemFont,"PingFang SC","Microsoft YaHei",sans-serif; background:var(--bg); color:var(--text); padding:14px; }
  h2 { margin:0 0 12px; font-size:18px; color:var(--accent); display:flex; align-items:center; justify-content:space-between; }
  .card { background:var(--card); border-radius:14px; padding:14px; margin-bottom:12px; border:1px solid #1f2b42; }
  .mood-grid { display:grid; grid-template-columns:repeat(3,1fr); gap:8px; }
  button { border:none; border-radius:10px; padding:11px 8px; font-size:14px; font-weight:600; cursor:pointer; background:#1e293b; color:var(--text); transition:0.15s; }
  button:active { transform:scale(0.96); }
  button.primary { background:var(--accent); color:#041018; }
  button.warn { background:#f59e0b; color:#1a1000; }
  button:disabled { opacity:0.5; cursor:not-allowed; }
  #chatBox { height:280px; overflow-y:auto; display:flex; flex-direction:column; gap:8px; margin-bottom:10px; padding-right:4px; }
  .msg { max-width:86%; padding:9px 12px; border-radius:12px; font-size:14px; line-height:1.45; word-break:break-word; }
  .msg.user { align-self:flex-end; background:#1d4ed8; color:#fff; }
  .msg.bot { align-self:flex-start; background:#1e293b; border:1px solid #2d3d59; }
  .row { display:flex; gap:8px; }
  input[type=text] { flex:1; background:#0d1320; border:1px solid #2b3a55; color:var(--text); border-radius:10px; padding:10px 12px; font-size:14px; outline:none; }
  input:focus { border-color:var(--accent); }
  .small { font-size:12px; color:var(--muted); margin-top:6px; line-height:1.4; }
  label { display:block; font-size:12px; color:var(--muted); margin:8px 0 4px; }
  .toggle { display:flex; align-items:center; gap:8px; margin-top:8px; font-size:13px; }
</style>
</head>
<body>
  <h2>
    <span>👀 双眼桌宠控制台</span>
    <span id="statusDot" style="font-size:12px;color:#4ade80;">● 已就绪</span>
  </h2>

  <div class="card">
    <div style="font-size:13px;color:var(--muted);margin-bottom:8px;">快速切换眼睛表情</div>
    <div class="mood-grid">
      <button onclick="setMood('normal')">🙂 正常</button>
      <button onclick="setMood('happy')">😄 开心</button>
      <button onclick="setMood('sad')">😢 伤心</button>
      <button onclick="setMood('angry')">😠 生气</button>
      <button onclick="setMood('sleep')">😴 睡觉</button>
      <button class="warn" onclick="triggerDizzy()">😵 我好晕呐</button>
    </div>
  </div>

  <div class="card">
    <div style="font-size:13px;color:var(--muted);margin-bottom:8px;">🎙️ 手机收音 AI 自由对话（直接点键盘麦克风说话，开箱即用）</div>
    <div id="chatBox">
      <div class="msg bot">你好呀！云端大脑已经内置连接好啦，直接点手机键盘的语音麦克风或者打字就能跟我聊天，我的大眼睛会跟着你的话变表情哦~</div>
    </div>
    <div class="row">
      <input id="userInput" type="text" placeholder="用手机语音输入，或直接打字..." onkeydown="if(event.key==='Enter')sendChat()">
      <button id="sendBtn" class="primary" style="min-width:70px;" onclick="sendChat()">发送</button>
    </div>
    <div class="toggle">
      <input type="checkbox" id="phoneSpeak" checked>
      <label for="phoneSpeak" style="margin:0;color:var(--text);">未开电脑语音桥时，用手机朗读回复</label>
    </div>
  </div>

  <div class="card">
    <div style="font-size:13px;color:var(--muted);">🔊 可选：让 ESP32 小喇叭播报 AI 回复</div>
    <label>电脑 Edge-TTS 语音桥地址（留空则由手机朗读）</label>
    <div class="row">
      <input id="ttsBridge" type="text" placeholder="例如 http://192.168.1.xxx:5050/tts">
      <button onclick="saveCfg()">保存</button>
    </div>
  </div>

<script>
const historyMsgs = [
  { role: "system", content: "你是一个可爱的桌面双屏大眼睛机器人桌宠。回复请简短口语化（1~2句话，不超过45字）。每次回复开头必须带一个情绪标签，只能从 [NORMAL]、[HAPPY]、[SAD]、[ANGRY]、[SLEEP] 中选一个，例如：[HAPPY] 今天见到你真开心呀！" }
];

if (localStorage.getItem('ttsBridge')) {
  document.getElementById('ttsBridge').value = localStorage.getItem('ttsBridge');
}
function saveCfg() {
  localStorage.setItem('ttsBridge', document.getElementById('ttsBridge').value.trim());
  alert('语音桥地址已保存！');
}

function addMsg(role, text) {
  const box = document.getElementById('chatBox');
  const div = document.createElement('div');
  div.className = 'msg ' + role;
  div.textContent = text;
  box.appendChild(div);
  box.scrollTop = box.scrollHeight;
}

async function setMood(m) {
  await fetch('/api/mood?m=' + encodeURIComponent(m)).catch(()=>{});
}
async function triggerDizzy() {
  await fetch('/api/dizzy').catch(()=>{});
}

async function sendChat() {
  const inp = document.getElementById('userInput');
  const btn = document.getElementById('sendBtn');
  const text = inp.value.trim();
  if (!text || btn.disabled) return;

  inp.value = '';
  btn.disabled = true;
  btn.textContent = '思考中';
  addMsg('user', text);
  historyMsgs.push({ role: 'user', content: text });
  if (historyMsgs.length > 9) historyMsgs.splice(1, 2);

  try {
    // 由 ESP32 后端代理请求中转站，前端完全不接触 API Key
    const res = await fetch('/api/chat', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ messages: historyMsgs })
    });
    const data = await res.json();
    let reply = (data.choices && data.choices[0] && data.choices[0].message && data.choices[0].message.content)
                || (data.error ? ('服务异常：' + data.error) : '哎呀，我刚才走神了~');
    historyMsgs.push({ role: 'assistant', content: reply });

    // 解析情绪标签并同步控制 ESP32 眼睛
    let mood = 'normal';
    const match = reply.match(/^\[(NORMAL|HAPPY|SAD|ANGRY|SLEEP)\]\s*/i);
    if (match) {
      mood = match[1].toLowerCase();
      reply = reply.replace(match[0], '');
    }
    addMsg('bot', reply);

    const ttsBridge = document.getElementById('ttsBridge').value.trim();
    if (ttsBridge) {
      const ttsRes = await fetch(ttsBridge + '?text=' + encodeURIComponent(reply));
      if (ttsRes.ok) {
        const wavBlob = await ttsRes.blob();
        const fd = new FormData();
        fd.append('audio', wavBlob, 'reply.wav');
        await fetch('/api/play_wav?after=' + mood, { method: 'POST', body: fd });
        return;
      }
    }
    await setMood(mood);
    if (document.getElementById('phoneSpeak').checked && 'speechSynthesis' in window) {
      const u = new SpeechSynthesisUtterance(reply);
      u.lang = 'zh-CN';
      speechSynthesis.cancel();
      speechSynthesis.speak(u);
    }
  } catch (e) {
    addMsg('bot', '请求失败：' + e.message);
    setMood('sad');
  } finally {
    btn.disabled = false;
    btn.textContent = '发送';
  }
}
</script>
</body>
</html>
)rawliteral";
