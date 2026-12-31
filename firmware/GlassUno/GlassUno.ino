// GlassUno · Arduino Uno R3 (ATmega328P) + IRremote 4.4.1
// 出厂为 LED 台架模式。调试时务必物理断开继电器和玻璃驱动器。
// 改接实际系统前请阅读上层 README.md 的启用条件。
#include <Arduino.h>
#if !defined(ARDUINO_AVR_UNO)
#error "Select Arduino AVR Boards > Arduino Uno (ATmega328P)"
#endif
#define DECODE_NEC
#include <IRremote.hpp>
#include "GlassCore.h"

constexpr bool ENABLE_D6 = false;
constexpr uint8_t FOG_LEVEL = LOW;  // 仅据旧程序注释假定，必须按低压实测复核
constexpr uint8_t DHT_PIN = 2, RELAY_PIN = 6, RAIN_DO = 7, BUZZER = 9, IR_PIN = 11;
constexpr uint32_t DHT_MS = 2200, ADC_MS = 200, REPORT_MS = 2000;
glass::Sample sample;
glass::Controller control;
glass::Parser parser;
uint32_t lastSample = 0, lastReport = 0, buzzStarted = 0;
bool buzzing = false;

// D2 / INT0 记录相邻下降沿的时间间隔。中断内不算浮点、不输出串口。
volatile uint8_t widths[41], edgeCount = 0;
volatile uint32_t previousEdge = 0;
void dhtFalling() {
  uint8_t n = edgeCount;
  if (n > 42) return;
  uint32_t now = micros(), delta = now - previousEdge;
  previousEdge = now;
  if (n && n <= 41) widths[n-1] = delta > 255 ? 255 : uint8_t(delta);
  edgeCount = n+1; // 多余的边沿令整帧无效
}

void pollDht(uint32_t now) {
  enum Phase { IDLE, START_LOW, CAPTURE };
  static Phase phase = IDLE;
  static uint32_t started = 0, releasedUs = 0;
  if (phase == IDLE && now - started >= DHT_MS) {
    started = now;
    digitalWrite(DHT_PIN, LOW);
    pinMode(DHT_PIN, OUTPUT);
    phase = START_LOW;
  } else if (phase == START_LOW && now - started >= 20) {
    noInterrupts();
    edgeCount = 0;
    attachInterrupt(digitalPinToInterrupt(DHT_PIN), dhtFalling, FALLING);
    EIFR = _BV(INTF0); // 清除上一次拉低时可能遗留的 INT0 标志
    pinMode(DHT_PIN, INPUT_PULLUP);
    interrupts();
    releasedUs = micros();
    phase = CAPTURE;
  } else if (phase == CAPTURE && uint32_t(micros() - releasedUs) >= 7000) {
    detachInterrupt(digitalPinToInterrupt(DHT_PIN));
    sample.humidity = glass::humidityFromIntervals(widths, edgeCount);
    sample.firstDhtDone = true;
    phase = IDLE;
  }
}

// 切通道后先读一次，接着取五次采样的中位数。
int filteredAdc(uint8_t pin) {
  int v[5];
  analogRead(pin);
  for (int i = 0; i < 5; ++i) {
    int x = analogRead(pin), j = i;
    while (j && v[j-1] > x) { v[j] = v[j-1]; --j; }
    v[j] = x;
  }
  return v[2];
}
void pollAdc(uint32_t now) {
  if (now - lastSample < ADC_MS) return;
  lastSample = now;
  sample.temp = glass::ntcC(filteredAdc(A0));
  sample.light = filteredAdc(A1);
  sample.rain = filteredAdc(A2);
  sample.uv = filteredAdc(A3);
}

void applyState() {
  digitalWrite(LED_BUILTIN, control.outputFog ? LOW : HIGH);
  if (ENABLE_D6)
    digitalWrite(RELAY_PIN, control.outputFog ? FOG_LEVEL : !FOG_LEVEL);
}
void beep(uint32_t now) {
  buzzStarted = now;
  buzzing = true;
  digitalWrite(BUZZER, LOW);
}

bool pollIr(uint32_t now) {
  if (!IrReceiver.decode()) return false;
  const auto &d = IrReceiver.decodedIRData;
  glass::Command c = glass::Command::None;
  if (d.protocol == NEC && !(d.flags & (IRDATA_FLAGS_IS_REPEAT | IRDATA_FLAGS_WAS_OVERFLOW |
                                        IRDATA_FLAGS_PARITY_FAILED)))
    c = glass::irCommand(d.address, d.command);
  IrReceiver.resume(); // 包括返回自动、重复帧和未知按键
  if (!control.accept(c, false)) return false;
  beep(now);
  return true;
}

glass::Command pollSerial(uint32_t now) {
  for (uint8_t count = 0; count < 16 && Serial.available(); ++count) {
    glass::Command c = parser.push(char(Serial.read()), now);
    if (c != glass::Command::None) {
      if (control.accept(c, true)) beep(now);
      return c;
    }
  }
  return glass::Command::None;
}

void printSensor(float x) {
  if (isnan(x)) Serial.print(F("null"));
  else Serial.print(x, 1);
}
void printAdc(int x) {
  if (x < 0) Serial.print(F("null"));
  else Serial.print(x);
}
void report(glass::Command ack, uint32_t now) {
  Serial.print(F("{\"mode\":\"")); Serial.print(glass::name(control.mode));
  Serial.print(F("\",\"target\":\"")); Serial.print(control.targetFog ? F("FOG") : F("CLEAR"));
  Serial.print(F("\",\"output\":\"")); Serial.print(control.outputFog ? F("FOG") : F("CLEAR"));
  Serial.print(F("\",\"enabled\":")); Serial.print(ENABLE_D6 ? F("true") : F("false"));
  Serial.print(F(",\"reason\":\"")); Serial.print(glass::name(control.reason));
  Serial.print(F("\",\"humidity\":")); printSensor(sample.humidity);
  Serial.print(F(",\"temp\":")); printSensor(sample.temp);
  Serial.print(F(",\"light\":")); printAdc(sample.light);
  Serial.print(F(",\"rain\":")); printAdc(sample.rain);
  Serial.print(F(",\"uv\":")); printAdc(sample.uv);
  Serial.print(F(",\"seq\":")); Serial.print(control.seq);
  Serial.print(F(",\"ack\":\"")); Serial.print(glass::name(ack));
  Serial.print(F("\",\"pending\":")); Serial.print(control.outputFog != control.targetFog ? F("true") : F("false"));
  Serial.print(F(",\"uptime_ms\":")); Serial.print(now); Serial.print(F("}\n"));
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  if (ENABLE_D6) {
    digitalWrite(RELAY_PIN, FOG_LEVEL);
    pinMode(RELAY_PIN, OUTPUT);
  } else {
    pinMode(RELAY_PIN, INPUT); // 只用于断开驱动的演示，悬空输入不是安全联锁
  }
  digitalWrite(BUZZER, HIGH);
  pinMode(BUZZER, OUTPUT);
  pinMode(DHT_PIN, INPUT_PULLUP);
  pinMode(RAIN_DO, INPUT); // 原 D7 预留，自动逻辑使用 A2
  applyState();
  IrReceiver.begin(IR_PIN, DISABLE_LED_FEEDBACK);
  Serial.begin(115200);
  report(glass::Command::None, millis());
}

void loop() {
  const uint32_t now = millis();
  if (buzzing && now - buzzStarted >= 80) {
    digitalWrite(BUZZER, HIGH);
    buzzing = false;
  }
  pollDht(now);
  pollAdc(now);
  bool irChanged = pollIr(now);
  glass::Command ack = pollSerial(now); // 同一轮冲突时以串口为准
  const bool oldOutput = control.outputFog;
  const glass::Cause oldReason = control.reason;
  control.tick(sample, now);
  const bool switched = oldOutput != control.outputFog;
  if (switched) applyState();
  if (ack != glass::Command::None || irChanged || switched || oldReason != control.reason ||
      now - lastReport >= REPORT_MS) {
    report(ack, now);
    lastReport = now;
  }
}
