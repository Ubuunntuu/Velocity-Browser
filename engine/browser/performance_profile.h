#ifndef VELOCITY_BROWSER_PERFORMANCE_PROFILE_H_
#define VELOCITY_BROWSER_PERFORMANCE_PROFILE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/time/time.h"
#include "velocity/browser/tab_suspension.h"

// Performance profiles: what VELOCITY does with tabs you aren't looking at
// and how hard pages work. Pure logic; PerformanceController applies it.
// No profile touches security (sandbox, Site Isolation, cert checks).
namespace velocity {

enum class PerfProfile { kBalanced, kMaximum, kGaming, kBatterySaver, kCustom };

// Setting values: "auto" | "balanced" | "maximum" | "gaming" | "battery" |
// "custom". Unknown values read as "auto".
inline constexpr char kProfileAuto[] = "auto";
std::optional<PerfProfile> ParseProfile(std::string_view value);
std::string_view ProfileName(PerfProfile profile);  // for display

// What the system is doing right now.
struct Conditions {
  bool on_battery = false;  // unplugged laptop (always false on desktops)
  bool low_memory = false;  // system almost out of RAM
};

struct Tuning {
  PerfProfile profile;      // the one in effect ("auto" resolved)
  bool automatic = false;   // chosen by Automatic
  TabPolicy tabs;
  // Asks page processes to favour energy over speed (Chromium's battery
  // saver signal to Blink/V8: e.g. fewer timer wake-ups).
  bool efficiency_mode = false;
};

// `custom` = the user's own freeze/suspend delays, used by Custom only.
// Low memory tightens every profile: idle tabs go after a minute, since the
// alternative is the system killing processes (losing more state).
Tuning ComputeTuning(std::string_view setting,
                     const TabPolicy& custom,
                     const Conditions& now);

// /sys/class/power_supply/<name>/{type,online,status,scope}, one per supply.
struct PowerSupply {
  std::string type;    // "Mains", "USB", "Battery", ...
  std::string online;  // "1"/"0" (AC adapters)
  std::string status;  // "Charging"/"Discharging"/"Full"... (batteries)
  std::string scope;   // "Device" = a peripheral's battery (wireless mouse)
};
// On battery = a system battery is discharging and no adapter is plugged in.
// Peripheral batteries never count (a desktop with a wireless mouse).
bool OnBattery(const std::vector<PowerSupply>& supplies);

// Low = under 10% of RAM available, or under 512 MB whatever the total.
// ("Available" includes reclaimable cache, as in /proc/meminfo.)
bool IsLowMemory(int64_t available_bytes, int64_t total_bytes);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERFORMANCE_PROFILE_H_
