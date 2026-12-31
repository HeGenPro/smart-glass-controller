// 独立热点扩展，经典 ESP32-WROOM-32 开发板。需配套 GlassUno，无高压或负载控制代码。
// UNO 的 D0/D1 为 5 V 逻辑，必须经过电平转换。连接前先读上一级目录的手册。
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_system.h>
#include "Protocol.h"
#include "Page.h"

constexpr int RX_FROM_UNO = 16, TX_TO_UNO = 17;
WebServer server(80);
String address, sessionKey, ssid, passphrase;
bool started = false;
uint32_t lastWrite = 0;
bool wrote = false;

// RF 开启后取随机数。持久口令和每次重启轮换的网页请求令牌分开生成。
String randomHex() {
  uint8_t bytes[16];
  esp_fill_random(bytes, sizeof(bytes));
  char hex[33];
  for (int i=0; i<16; ++i) snprintf(hex+2*i, 3, "%02x", bytes[i]);
  return String(hex);
}

bool startAP() {
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_AP)) return false;
  Preferences prefs;
  if (!prefs.begin("glass-ap", false)) return false;
  passphrase = prefs.getString("psk", "");
  if (!passphrase.length()) {
    passphrase = randomHex();
    if (passphrase.length()!=32 || !prefs.putString("psk",passphrase)) {
      prefs.end();
      return false;
    }
  }
  prefs.end();
  sessionKey = randomHex();
  if (sessionKey.length()!=32 || passphrase.length()!=32) return false;
  char id[20];
  snprintf(id, sizeof(id), "Glass-%06X", (unsigned)(ESP.getEfuseMac() >> 24) & 0xFFFFFFu);
  ssid = id;
  IPAddress ip(192,168,4,1);
  if (!WiFi.softAPConfig(ip, ip, IPAddress(255,255,255,0)) ||
      !WiFi.softAP(ssid.c_str(), passphrase.c_str(), 1, 0, 1)) return false;
  address = WiFi.softAPIP().toString();
  return address == "192.168.4.1";
}

void headers() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.sendHeader("Content-Security-Policy",
      "default-src 'none'; connect-src 'self'; style-src 'unsafe-inline'; "
      "script-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
}

void errorReply(int status, const char *code) {
  headers();
  server.send(status, "application/json", String("{\"error\":\"")+code+"\"}");
}

bool localRequest() {
  const String host=server.hostHeader();
  const String origin=server.header("Origin");
  if ((host!=address && host!=address+":80") ||
      (origin.length() && origin!="http://"+address)) {
    errorReply(403, "ORIGIN");
    return false;
  }
  return true;
}

void showPage() {
  if (!localRequest()) return;
  String html=PAGE;
  html.replace("__SESSION__", sessionKey);
  headers();
  server.send(200, "text/html; charset=utf-8", html);
}

bool query(const char *request, uint32_t before, JsonDocument &reply) {
  // 清掉旧的周期上报。一次只等一条匹配的回执，超时后绝不自动重发控制命令。
  for (int n=0; n<1024 && Serial2.available(); ++n) Serial2.read();
  glass::FrameReader reader;
  Serial2.print(request);
  Serial2.write('\n');
  uint32_t start=millis();
  while (uint32_t(millis()-start)<900) {
    int c=Serial2.read();
    if (c<0) delay(1);
    else if (reader.push((char)c, request, before, reply)) return true;
  }
  return false;
}

void handleApi(bool writeMode) {
  if (!localRequest()) return;
  if (server.header("X-Glass-Session") != sessionKey) return errorReply(403, "SESSION");
  String command;
  if (writeMode) {
    if (server.args()!=1 || server.header("Content-Type")!="text/plain") return errorReply(400,"MODE");
    command=server.arg("plain");
    if (command!="FOG" && command!="CLEAR" && command!="AUTO")
      return errorReply(400, "MODE");
    if (wrote && uint32_t(millis()-lastWrite)<850) return errorReply(429, "WAIT");
  }
  JsonDocument reply;
  // 每次指令先要一份新鲜 STATUS。即使手机仍连在热点上，断线的 Uno 也不能显示成功。
  if (!query("STATUS", 0, reply)) return errorReply(503,"NO_STATUS");
  if (writeMode) {
    uint32_t before=reply["seq"].as<uint32_t>();
    lastWrite=millis();
    wrote=true;
    if (!query(command.c_str(), before, reply)) return errorReply(504,"NO_ACK");
  }
  String json;
  serializeJson(reply, json);
  headers();
  server.send(200,"application/json",json);
}

void setup() {
  Serial.begin(115200);  // ESP32 自己的 USB 调试口
  Serial2.setRxBufferSize(1024);
  Serial2.begin(115200, SERIAL_8N1, RX_FROM_UNO, TX_TO_UNO);
  if (!startAP()) {
    WiFi.mode(WIFI_OFF);
    Serial.println("AP failed. Check board / NVS. Web control disabled.");
    return;
  }
  const char *keys[]={"Origin","X-Glass-Session","Content-Type"};
  server.collectHeaders(keys,3);
  server.on("/", HTTP_GET,showPage);
  server.on("/api/status", HTTP_GET,[](){ handleApi(false); });
  server.on("/api/mode", HTTP_POST,[](){ handleApi(true); });
  server.onNotFound([](){ errorReply(404,"ROUTE"); });
  server.begin();
  started=true;
  Serial.printf("%s   http://%s/   Send ? here for Wi-Fi password\n",ssid.c_str(),address.c_str());
}

void loop() {
  if (started) {
    if (Serial.available() && Serial.read()=='?')
      Serial.printf("SSID %s   Password %s   http://%s/\n",ssid.c_str(),passphrase.c_str(),address.c_str());
    server.handleClient();
  }
  // 未发请求时丢弃自发上报，确保不向手机缓存旧读数。
  for (int n=0; n<512 && Serial2.available(); ++n) Serial2.read();
  delay(1);
}
