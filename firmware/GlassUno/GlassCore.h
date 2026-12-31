#pragma once
// 纯 C++11。主机测试和 Uno 固件共用这些函数，修改策略后可先在电脑上验证。
#include <stdint.h>
#include <math.h>
#include <string.h>

namespace glass {

enum class Command : uint8_t { None, Fog, Clear, Auto, Status, Error };
enum class Cause : uint8_t { Startup, Sensor, Manual, UV, Sun, Rain, Hot, Default };

inline const char *name(Command c) {
  switch (c) {
    case Command::Fog: return "FOG";
    case Command::Clear: return "CLEAR";
    case Command::Auto: return "AUTO";
    case Command::Status: return "STATUS";
    case Command::Error: return "ERROR";
    default: return "";
  }
}
inline const char *name(Cause r) {
  switch (r) {
    case Cause::Startup: return "STARTUP";
    case Cause::Sensor: return "SENSOR";
    case Cause::Manual: return "MANUAL";
    case Cause::UV: return "UV";
    case Cause::Sun: return "SUN";
    case Cause::Rain: return "RAIN";
    case Cause::Hot: return "HOT";
    default: return "DEFAULT";
  }
}

// 只接受完整的一行。超长、错误或中途停止的帧直至换行全部丢弃，防止尾部变成另一条命令。
class Parser {
  char line[7] = {};
  uint8_t used = 0;
  bool bad = false, cr = false;
  uint32_t last = 0;
 public:
  Command push(char c, uint32_t now) {
    if ((used || cr) && now - last > 500) bad = true;
    last = now;
    if (c == '\n') {
      line[used] = 0;
      Command answer = Command::Error;
      if (!bad) {
        if (!strcmp(line,"FOG")) answer = Command::Fog;
        else if (!strcmp(line,"CLEAR")) answer = Command::Clear;
        else if (!strcmp(line,"AUTO")) answer = Command::Auto;
        else if (!strcmp(line,"STATUS")) answer = Command::Status;
      }
      used = 0; bad = cr = false;
      return answer;
    }
    if (cr) bad = true;
    else if (c == '\r') cr = true;
    else if (c < 'A' || c > 'Z' || used == sizeof(line)-1) bad = true;
    else line[used++] = c;
    return Command::None;
  }
};

inline Command irCommand(uint16_t address, uint16_t command) {
  if (address != 0) return Command::None;
  switch (command) {
    case 0x45: return Command::Fog;   // 旧码 0x00FFA25D
    case 0x46: return Command::Clear; // 旧码 0x00FF629D
    case 0x47: return Command::Auto;  // 旧码 0x00FFE21D
    default: return Command::None;
  }
}

// NTC 下拉、上拉 10 kΩ、R25 = 10 kΩ，参考电压和分压电源相同。
inline float ntcC(int adc) {
  if (adc <= 0 || adc >= 1023) return NAN;
  const float ratio = float(adc) / (1023 - adc);
  const float t = 1.0f / (1.0f / 298.15f + logf(ratio) / 3950.0f) - 273.15f;
  return (t >= -20 && t <= 80) ? t : NAN; // 室内实验采用的可信区间
}

// 第一段为响应低电平 + 高电平，此后每段为一位的低电平 + 高电平。
// 一共 42 次下降沿形成 41 段。计时偏差超出窗口或校验不合格就弃帧。
inline float humidityFromIntervals(const volatile uint8_t *us, uint8_t edges) {
  if (edges != 42 || us[0] < 132 || us[0] > 192) return NAN;
  uint8_t b[5] = {};
  for (uint8_t i = 0; i < 40; ++i) {
    uint8_t width = us[i+1];
    if (width < 56 || width > 140 || (width > 96 && width < 100)) return NAN;
    b[i/8] = (b[i/8] << 1) | (width >= 100);
  }
  if (uint8_t(b[0] + b[1] + b[2] + b[3]) != b[4] || b[1] > 9) return NAN;
  float h = b[0] + 0.1f*b[1];
  return (h > 0 && h <= 100) ? h : NAN;
}

struct Sample {
  float humidity = NAN, temp = NAN;
  int light = -1, rain = -1, uv = -1;
  bool firstDhtDone = false;
  bool valid() const {
    return humidity > 0 && humidity <= 100 && temp >= -20 && temp <= 80 &&
      light >= 0 && light <= 1023 && rain >= 0 && rain <= 1023 && uv >= 0 && uv <= 1023;
  }
};

class Controller {
  bool dryAir = false, dryPlate = false, bright = false, wet = false, hot = false, strongUV = false;
  uint32_t targetSince = 0, switchedAt = 0;

  void updateBands(const Sample& s) {
    // 进入条件尽量沿用旧版，退出留出回差。光敏、雨滴板方向须在装置上复测。
    dryAir = s.humidity <= (dryAir ? 53.0f : 50.0f);
    dryPlate = s.rain >= (dryPlate ? 470 : 500);
    bright = s.light <= (bright ? 220 : 200);
    wet = s.rain < (wet ? 130 : 100);
    hot = s.temp >= (hot ? 26.5f : 27.5f);
    strongUV = s.uv >= (strongUV ? 840 : 881);
  }

 public:
  static const uint32_t STABLE_MS = 1500, MIN_HOLD_MS = 3000;
  Command mode = Command::Auto;
  bool targetFog = true, outputFog = true;
  Cause reason = Cause::Startup;
  uint32_t seq = 0;

  bool accept(Command c, bool serial) {
    if (c != Command::Fog && c != Command::Clear && c != Command::Auto) return false;
    if (serial) ++seq;
    mode = c;
    return true;
  }

  void tick(const Sample& s, uint32_t now) {
    const bool valid = s.firstDhtDone && s.valid();
    if (valid) updateBands(s);
    else dryAir = dryPlate = bright = wet = hot = strongUV = false;

    Cause r;
    if (mode != Command::Auto) r = Cause::Manual;
    else if (!s.firstDhtDone) r = Cause::Startup;
    else if (!valid) r = Cause::Sensor;
    else if (strongUV) r = Cause::UV;
    else if (dryAir && dryPlate && bright) r = Cause::Sun;
    else if (!bright && wet) r = Cause::Rain;
    else if (dryAir && hot) r = Cause::Hot;
    else r = Cause::Default;

    const bool wantFog = r == Cause::Manual ? mode == Command::Fog
                                           : r != Cause::Rain && r != Cause::Default;
    if (wantFog != targetFog || (reason == Cause::Manual && r != Cause::Manual))
      targetSince = now;
    targetFog = wantFog;
    reason = r;

    if (targetFog == outputFog) return;
    // 第一条手动命令也要从上电算满最短保持，避免启动时短脉冲。
    if (now - switchedAt < MIN_HOLD_MS) return;
    if (mode == Command::Auto && now - targetSince < STABLE_MS) return;
    outputFog = targetFog;
    switchedAt = now;
  }
};
} // namespace glass
