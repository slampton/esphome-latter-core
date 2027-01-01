#pragma once
#ifdef USE_TIME_TIMEZONE
#include <cstdint>
namespace esphome::time {
enum class DSTRuleType : uint8_t { NONE = 0, MONTH_WEEK_DAY, JULIAN_NO_LEAP, DAY_OF_YEAR };
struct DSTRule {
  int32_t time_seconds{0};
  uint16_t day{0};
  DSTRuleType type{DSTRuleType::NONE};
  uint8_t month{0};
  uint8_t week{0};
  uint8_t day_of_week{0};
};
struct ParsedTimezone {
  int32_t std_offset_seconds{0};
  int32_t dst_offset_seconds{0};
  DSTRule dst_start{};
  DSTRule dst_end{};
  bool has_dst() const { return this->dst_start.type != DSTRuleType::NONE; }
};
inline ParsedTimezone &stub_global_tz_() { static ParsedTimezone tz{}; return tz; }
inline void set_global_tz(const ParsedTimezone &tz) { stub_global_tz_() = tz; }
inline const ParsedTimezone &get_global_tz() { return stub_global_tz_(); }
}  // namespace esphome::time
#endif
