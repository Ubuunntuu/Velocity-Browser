#include "velocity/browser/performance_profile.h"

#include <algorithm>

namespace velocity {

std::optional<PerfProfile> ParseProfile(std::string_view value) {
  if (value == "balanced") return PerfProfile::kBalanced;
  if (value == "maximum") return PerfProfile::kMaximum;
  if (value == "gaming") return PerfProfile::kGaming;
  if (value == "battery") return PerfProfile::kBatterySaver;
  if (value == "custom") return PerfProfile::kCustom;
  return std::nullopt;  // "auto" or unknown
}

std::string_view ProfileName(PerfProfile profile) {
  switch (profile) {
    case PerfProfile::kBalanced: return "Balanced";
    case PerfProfile::kMaximum: return "Maximum performance";
    case PerfProfile::kGaming: return "Gaming";
    case PerfProfile::kBatterySaver: return "Battery saver";
    case PerfProfile::kCustom: return "Custom";
  }
  return "Balanced";
}

Tuning ComputeTuning(std::string_view setting,
                     const TabPolicy& custom,
                     const Conditions& now) {
  Tuning t;
  std::optional<PerfProfile> chosen = ParseProfile(setting);
  t.automatic = !chosen;
  t.profile = chosen.value_or(now.on_battery ? PerfProfile::kBatterySaver
                                             : PerfProfile::kBalanced);
  switch (t.profile) {
    case PerfProfile::kBalanced:
      t.tabs = {base::Minutes(5), base::Minutes(30)};
      break;
    case PerfProfile::kMaximum:  // background tabs keep running at full speed
      t.tabs = {};
      break;
    case PerfProfile::kGaming:  // leave the CPU/GPU to the game
      t.tabs = {base::Seconds(30), base::Minutes(10)};
      t.efficiency_mode = true;
      break;
    case PerfProfile::kBatterySaver:
      t.tabs = {base::Minutes(1), base::Minutes(10)};
      t.efficiency_mode = true;
      break;
    case PerfProfile::kCustom:
      t.tabs = custom;
      break;
  }
  if (now.low_memory) {
    auto tighten = [](base::TimeDelta& d, base::TimeDelta cap) {
      d = d.is_zero() ? cap : std::min(d, cap);
    };
    tighten(t.tabs.freeze_after, base::Seconds(30));
    tighten(t.tabs.suspend_after, base::Minutes(1));
  }
  return t;
}

bool OnBattery(const std::vector<PowerSupply>& supplies) {
  bool discharging = false;
  for (const PowerSupply& s : supplies) {
    if ((s.type == "Mains" || s.type == "USB") && s.online == "1")
      return false;  // plugged in
    if (s.type == "Battery" && s.scope != "Device" &&
        s.status == "Discharging") {
      discharging = true;
    }
  }
  return discharging;
}

bool IsLowMemory(int64_t available_bytes, int64_t total_bytes) {
  constexpr int64_t kFloor = 512LL * 1024 * 1024;
  if (total_bytes <= 0 || available_bytes < 0) return false;  // unknown
  return available_bytes < kFloor || available_bytes * 10 < total_bytes;
}

}  // namespace velocity
