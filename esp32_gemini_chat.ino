#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "secrets.h"

constexpr int AUDIO_PIN     = 25;     // GPIO 25 (D25) -> HW-301 LIN
constexpr int PWM_FREQ      = 32000;
constexpr int PWM_RES_BITS  = 8;

static const char* MODELS[] = {
  "gemini-3.5-flash-lite",
  "gemini-3.8-flash",
  "gemini-helium"
};
constexpr size_t MODEL_COUNT = sizeof(MODELS) / sizeof(MODELS[0]);

WebServer server(80);
static bool audioReady = false;
static bool busy = false;
static String serialBuffer = "";

struct ChatEntry {
  String role;
  String text;
};
constexpr size_t MAX_HISTORY = 24;
static ChatEntry history[MAX_HISTORY];
static size_t historyCount = 0;

void pushHistory(const String& role, const String& text) {
  if (historyCount < MAX_HISTORY) {
    history[historyCount++] = {role, text};
  } else {
    for (size_t i = 1; i < MAX_HISTORY; ++i) history[i - 1] = history[i];
    history[MAX_HISTORY - 1] = {role, text};
  }
}

void clearHistory() {
  historyCount = 0;
}

inline void writeSample(uint8_t val) {
  if (!audioReady) return;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcWrite(AUDIO_PIN, val);
#else
  ledcWrite(0, val);
#endif
}

void playAckTone() {
  for (int i = 0; i < 160; ++i) {
    uint8_t sample = (i % 16 < 8) ? 175 : 80;
    writeSample(sample);
    delayMicroseconds(220);
  }
  writeSample(128);
}

String jsonEscape(const String& in) {
  String out;
  out.reserve(in.length() + 24);
  for (size_t i = 0; i < in.length(); ++i) {
    char c = in[i];
    if (c == '\\') out += "\\\\";
    else if (c == '"') out += "\\\"";
    else if (c == '\n' || c == '\r') out += ' ';
    else out += c;
  }
  return out;
}

String extractGeminiText(const String& json) {
  const char* key = "\"text\":";
  int idx = json.indexOf(key);
  if (idx < 0) return "";
  idx += strlen(key);

  while (idx < static_cast<int>(json.length()) &&
         (json[idx] == ' ' || json[idx] == '\n' || json[idx] == '\r' || json[idx] == '\t')) {
    ++idx;
  }
  if (idx >= static_cast<int>(json.length()) || json[idx] != '"') return "";
  ++idx;

  String out;
  bool esc = false;
  for (int i = idx; i < static_cast<int>(json.length()); ++i) {
    char c = json[i];
    if (esc) {
      if (c == 'n') out += ' ';
      else if (c == 'r') {}
      else out += c;
      esc = false;
    } else if (c == '\\') {
      esc = true;
    } else if (c == '"') {
      break;
    } else {
      out += c;
    }
  }
  out.trim();
  return out;
}

String callGeminiWithRetry(const String& userMsg) {
  String payload =
      String("{\"system_instruction\":{\"parts\":[{\"text\":\"Reply in 1-2 short plain sentences.\"}]},") +
      "\"contents\":[{\"parts\":[{\"text\":\"" + jsonEscape(userMsg) + "\"}]}]," +
      "\"generationConfig\":{\"maxOutputTokens\":120}}";

  int lastCode = 0;
  String lastErr = "unknown";

  for (size_t m = 0; m < MODEL_COUNT; ++m) {
    const char* model = MODELS[m];
    String url = String("https://generativelanguage.googleapis.com/v1beta/models/") +
                 model + ":generateContent";

    for (int attempt = 1; attempt <= 2; ++attempt) {
      if (WiFi.status() != WL_CONNECTED) {
        WiFi.reconnect();
        delay(1000);
      }

      WiFiClientSecure client;
      client.setInsecure();
      client.setTimeout(25);

      HTTPClient http;
      http.setReuse(false);
      http.setTimeout(25000);

      if (!http.begin(client, url)) {
        lastErr = "begin failed";
        continue;
      }

      http.addHeader("Content-Type", "application/json");
      http.addHeader("Connection", "close");
      http.addHeader("x-goog-api-key", GEMINI_API_KEY);

      int code = http.POST(payload);
      lastCode = code;

      if (code >= 200 && code < 300) {
        String body = http.getString();
        http.end();
        client.stop();
        String text = extractGeminiText(body);
        if (text.length() > 0) {
          Serial.printf("[GEMINI] OK via %s (attempt %d)\n", model, attempt);
          return text;
        }
        lastErr = "empty parse";
      } else if (code < 0) {
        lastErr = http.errorToString(code);
        http.end();
        client.stop();
      } else {
        lastErr = "HTTP " + String(code);
        http.end();
        client.stop();
        if (code == 400 || code == 401 || code == 403 || code == 404) {
          break;
        }
      }

      delay(600UL * attempt);
      server.handleClient();
    }
  }

  return "Gemini unavailable (" + (lastCode < 0 ? lastErr : String(lastCode)) + "). Try again in a moment.";
}

String runTurn(const String& prompt, const char* source) {
  if (busy) {
    return "Still busy with the previous message.";
  }
  busy = true;
  pushHistory("user", prompt);
  Serial.printf("[%s] YOU: %s\n", source, prompt.c_str());

  String reply = callGeminiWithRetry(prompt);
  pushHistory("bot", reply);
  Serial.printf("[GEMINI] BOT: %s\n", reply.c_str());
  playAckTone();

  busy = false;
  return reply;
}

const char UI_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>ESP32 Gemini Console</title>
  <style>
    :root{--bg:#0b0f17;--panel:#121826;--panel2:#182133;--line:#263248;--txt:#e6edf7;--mut:#8ea0bd;--acc:#4f8cff;--bot:#1b263b}
    *{box-sizing:border-box}
    body{margin:0;background:radial-gradient(circle at top,#172238,var(--bg) 55%);color:var(--txt);font-family:Inter,system-ui,-apple-system,sans-serif;min-height:100vh;display:flex;justify-content:center;padding:18px}
    .app{width:100%;max-width:780px;background:var(--panel);border:1px solid var(--line);border-radius:16px;overflow:hidden;display:flex;flex-direction:column;height:calc(100vh - 36px)}
    .top{display:flex;align-items:center;justify-content:space-between;padding:14px 18px;border-bottom:1px solid var(--line);background:rgba(255,255,255,.02)}
    .brand{display:flex;align-items:center;gap:10px;font-weight:600}
    .dot{width:9px;height:9px;border-radius:50%;background:#22c55e}
    .meta{font-size:12px;color:var(--mut)}
    .chat{flex:1;overflow:auto;padding:18px;display:flex;flex-direction:column;gap:12px}
    .msg{max-width:82%;padding:11px 14px;border-radius:14px;line-height:1.45;font-size:14px;word-wrap:break-word}
    .user{align-self:flex-end;background:var(--acc);color:#fff;border-bottom-right-radius:4px}
    .bot{align-self:flex-start;background:var(--bot);border:1px solid var(--line);border-bottom-left-radius:4px}
    .role{font-size:11px;opacity:.75;margin-bottom:3px}
    .bar{display:flex;gap:8px;padding:12px 14px;border-top:1px solid var(--line);background:var(--panel2)}
    input{flex:1;padding:11px 14px;border-radius:10px;border:1px solid var(--line);background:var(--bg);color:var(--txt);font-size:14px;outline:none}
    button{padding:11px 14px;border-radius:10px;border:0;background:var(--acc);color:#fff;font-weight:600;cursor:pointer}
    button:disabled{opacity:.5;cursor:not-allowed}
    button.ghost{background:transparent;border:1px solid var(--line);color:var(--mut)}
  </style>
</head>
<body>
  <div class="app">
    <div class="top">
      <div class="brand"><span class="dot"></span><span>ESP32 Gemini Chat</span></div>
      <div class="meta" id="ip">IP 192.168.1.11</div>
    </div>
    <div class="chat" id="chat"></div>
    <div class="bar">
      <input id="inp" placeholder="Type here (synced with Serial Monitor)..." onkeydown="if(event.key==='Enter')sendMsg()">
      <button class="ghost" onclick="clearChat()">Clear</button>
      <button class="ghost" onclick="toggleVoice()" id="vbtn">Voice: ON</button>
      <button id="sendBtn" onclick="sendMsg()">Send</button>
    </div>
  </div>
  <script>
    let voiceOn = true, lastLen = 0, sending = false;
    function toggleVoice(){ voiceOn=!voiceOn; document.getElementById('vbtn').textContent='Voice: '+(voiceOn?'ON':'OFF'); }
    function speak(t){ if(!voiceOn||!('speechSynthesis' in window)||t.startsWith('Gemini unavailable'))return; speechSynthesis.cancel(); speechSynthesis.speak(new SpeechSynthesisUtterance(t)); }
    function render(items){
      const box=document.getElementById('chat');
      box.innerHTML='';
      items.forEach(m=>{
        const d=document.createElement('div');
        d.className='msg '+(m.role==='user'?'user':'bot');
        d.innerHTML='<div class="role">'+(m.role==='user'?'You':'Gemini')+'</div>'+m.text.replace(/</g,'&lt;');
        box.appendChild(d);
      });
      box.scrollTop=box.scrollHeight;
    }
    async function poll(){
      if(sending) return;
      try{
        const r=await fetch('/history'); const items=await r.json();
        if(items.length!==lastLen){
          const prev=items[items.length-1];
          render(items); lastLen=items.length;
          if(prev && prev.role==='bot') speak(prev.text);
        }
      }catch(e){}
    }
    async function clearChat(){
      await fetch('/clear',{method:'POST'});
      lastLen=0; render([]);
    }
    async function sendMsg(){
      if(sending) return;
      const inp=document.getElementById('inp'); const btn=document.getElementById('sendBtn');
      const text=inp.value.trim();
      if(!text) return;
      sending=true; btn.disabled=true; inp.value='';
      try{
        const r=await fetch('/chat',{method:'POST',body:text});
        await r.text();
      }catch(e){}
      sending=false; btn.disabled=false;
      await poll();
    }
    document.getElementById('ip').textContent='IP '+location.host;
    poll(); setInterval(poll, 2500);
  </script>
</body>
</html>
)HTML";

void handleHistory() {
  String out = "[";
  for (size_t i = 0; i < historyCount; ++i) {
    if (i) out += ",";
    out += "{\"role\":\"" + history[i].role + "\",\"text\":\"" + jsonEscape(history[i].text) + "\"}";
  }
  out += "]";
  server.send(200, "application/json", out);
}

void handleClear() {
  clearHistory();
  server.send(200, "text/plain", "OK");
}

void handleRoot() {
  server.send_P(200, "text/html", UI_HTML);
}

void handleChat() {
  String prompt = server.arg("plain");
  prompt.trim();
  if (!prompt.length()) {
    server.send(400, "text/plain", "Empty prompt");
    return;
  }
  String reply = runTurn(prompt, "WEB");
  server.send(200, "text/plain", reply);
}

void pollSerialConsole() {
  while (Serial.available()) {
    char c = static_cast<char>(Serial.read());
    if (c == '\n') {
      serialBuffer.trim();
      if (serialBuffer.length() > 0) {
        runTurn(serialBuffer, "SERIAL");
      }
      serialBuffer = "";
    } else if (c != '\r') {
      serialBuffer += c;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  audioReady = ledcAttach(AUDIO_PIN, PWM_FREQ, PWM_RES_BITS);
#else
  ledcSetup(0, PWM_FREQ, PWM_RES_BITS);
  ledcAttachPin(AUDIO_PIN, 0);
  audioReady = true;
#endif
  writeSample(128);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Connecting Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.println("\nConsole + Web ready: http://" + WiFi.localIP().toString());
  Serial.println("Type a message and press Enter to chat.");

  server.on("/", HTTP_GET, handleRoot);
  server.on("/history", HTTP_GET, handleHistory);
  server.on("/clear", HTTP_POST, handleClear);
  server.on("/chat", HTTP_POST, handleChat);
  server.begin();
}

void loop() {
  server.handleClient();
  pollSerialConsole();
}