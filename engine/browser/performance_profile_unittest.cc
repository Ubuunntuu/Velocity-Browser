#include "velocity/browser/performance_profile.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {
constexpr TabPolicy kCustom{base::Minutes(15), base::Minutes(60)};
constexpr int64_t kGB = 1024LL * 1024 * 1024;
}  // namespace

TEST(PerformanceProfile, AutomaticFollowsPower) {
  Tuning plugged = ComputeTuning(kProfileAuto, kCustom, {});
  EXPECT_TRUE(plugged.automatic);
  EXPECT_EQ(PerfProfile::kBalanced, plugged.profile);
  EXPECT_FALSE(plugged.efficiency_mode);

  Tuning battery = ComputeTuning(kProfileAuto, kCustom, {.on_battery = true});
  EXPECT_EQ(PerfProfile::kBatterySaver, battery.profile);
  EXPECT_TRUE(battery.efficiency_mode);
  EXPECT_EQ(base::Minutes(1), battery.tabs.freeze_after);
}

TEST(PerformanceProfile, ChosenProfileIgnoresPower) {
  Tuning t = ComputeTuning("maximum", kCustom, {.on_battery = true});
  EXPECT_FALSE(t.automatic);
  EXPECT_EQ(PerfProfile::kMaximum, t.profile);
  EXPECT_TRUE(t.tabs.freeze_after.is_zero());   // never
  EXPECT_TRUE(t.tabs.suspend_after.is_zero());  // never
}

TEST(PerformanceProfile, EachProfileTunesTabs) {
  EXPECT_EQ(base::Minutes(30),
            ComputeTuning("balanced", kCustom, {}).tabs.suspend_after);
  Tuning gaming = ComputeTuning("gaming", kCustom, {});
  EXPECT_EQ(base::Seconds(30), gaming.tabs.freeze_after);
  EXPECT_TRUE(gaming.efficiency_mode);
  Tuning custom = ComputeTuning("custom", kCustom, {});
  EXPECT_EQ(kCustom.freeze_after, custom.tabs.freeze_after);
  EXPECT_EQ(kCustom.suspend_after, custom.tabs.suspend_after);
}

TEST(PerformanceProfile, UnknownSettingIsAutomatic) {
  EXPECT_TRUE(ComputeTuning("turbo!!", kCustom, {}).automatic);
}

TEST(PerformanceProfile, LowMemoryTightensEveryProfile) {
  for (const char* p :
       {"auto", "balanced", "maximum", "gaming", "battery", "custom"}) {
    Tuning t = ComputeTuning(p, TabPolicy{}, {.low_memory = true});
    EXPECT_EQ(base::Minutes(1), t.tabs.suspend_after) << p;
    EXPECT_LE(t.tabs.freeze_after, base::Seconds(30)) << p;
    EXPECT_FALSE(t.tabs.freeze_after.is_zero()) << p;
  }
}

TEST(PerformanceProfile, DetectsBattery) {
  EXPECT_FALSE(OnBattery({}));  // desktop
  EXPECT_TRUE(OnBattery({{"Battery", "", "Discharging"}}));
  EXPECT_FALSE(OnBattery({{"Battery", "", "Charging"}}));
  EXPECT_FALSE(OnBattery({{"Mains", "1", ""}, {"Battery", "", "Discharging"}}));
  EXPECT_TRUE(OnBattery({{"Mains", "0", ""}, {"Battery", "", "Discharging"}}));
  EXPECT_FALSE(OnBattery({{"USB", "1", ""}, {"Battery", "", "Discharging"}}));
  // A desktop's wireless mouse: always discharging, but not the system's.
  EXPECT_FALSE(OnBattery({{"Battery", "", "Discharging", "Device"}}));
}

TEST(PerformanceProfile, LowMemoryThresholds) {
  EXPECT_FALSE(IsLowMemory(8 * kGB, 32 * kGB));
  EXPECT_TRUE(IsLowMemory(3 * kGB, 32 * kGB));   // < 10%
  EXPECT_TRUE(IsLowMemory(400LL << 20, 2 * kGB));  // < 512 MB
  EXPECT_FALSE(IsLowMemory(-1, 32 * kGB));        // unknown
}

}  // namespace velocity
