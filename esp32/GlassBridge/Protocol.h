#pragma once
#include <stdint.h>
#include <string.h>
#include <ArduinoJson.h>

// 与 GlassUno 约定的 ASCII 单行协议。这里只决定能否相信回包，不接触继电器。
namespace glass {
inline bool optical(const char *s) {
  return s && (!strcmp(s,"FOG") || !strcmp(s,"CLEAR"));
}

inline bool mode(const char *s) {
  return optical(s) || (s && !strcmp(s,"AUTO"));
}

inline bool measured(JsonVariantConst value, float lower, float upper) {
  if (value.isUnbound()) return false;
  if (value.isNull()) return true;  // 传感器可能暂时不可用
  return value.is<float>() && value.as<float>() >= lower && value.as<float>() <= upper;
}

inline bool adc(JsonVariantConst value) {
  if (value.isUnbound()) return false;
  return value.isNull() || (value.is<uint16_t>() && value.as<uint16_t>() <= 1023);
}

inline bool valid(const JsonDocument &d) {
  const char *choice=d["mode"].as<const char*>();
  const char *target=d["target"].as<const char*>();
  const char *output=d["output"].as<const char*>();
  if (!mode(choice) || !optical(target) || !optical(output)) return false;
  if (!d["pending"].is<bool>() || d["pending"].as<bool>()!=(strcmp(target,output)!=0)) return false;
  if (strcmp(choice,"AUTO") && strcmp(choice,target)) return false;
  if ((strcmp(choice,"AUTO") != 0) != (d["reason"]=="MANUAL")) return false;
  bool known=false;
  const char* reasons[]={"MANUAL","STARTUP","SENSOR","UV","SUN","RAIN","HOT","DEFAULT"};
  for (auto r:reasons) if (d["reason"]==r) known=true;
  return known && d["enabled"].is<bool>() && d["ack"].is<const char*>() &&
         d["seq"].is<uint32_t>() && d["uptime_ms"].is<uint32_t>() &&
         measured(d["temp"], -20, 80) && measured(d["humidity"], 0, 100) &&
         adc(d["rain"]) && adc(d["light"]) && adc(d["uv"]);
}

class FrameReader {
  char line[512];
  size_t used = 0;
  bool discard = false, trailingCR = false;
 public:
  // 超长行、半行、非法字符一律不给确认。周期上报的 ack 为空，不会误判。
  bool push(char ch, const char *command, uint32_t before, JsonDocument &result) {
    if (trailingCR && ch != '\n') discard = true;
    trailingCR = (ch == '\r');
    if (trailingCR) return false;
    if (ch != '\n') {
      if (ch < 32 || ch > 126 || used >= sizeof(line)-1) discard = true;
      if (!discard) line[used++] = ch;
      return false;
    }
    bool complete = !discard && used && line[0]=='{' && line[used-1]=='}';
    line[used] = 0;
    discard = false;
    used = 0;
    if (!complete || deserializeJson(result, static_cast<const char*>(line),
                                      DeserializationOption::NestingLimit(2)) ||
        !valid(result) || result["ack"] != command) return false;
    if (!strcmp(command, "STATUS")) return true;
    return mode(command) && result["mode"] == command &&
           result["seq"].as<uint32_t>() == uint32_t(before + 1u);
  }
};
}
