#include "velocity/browser/privacy_level.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "velocity/browser/velocity_prefs.h"

namespace velocity {

TEST(PrivacyLevel, BundlesGetStricter) {
  const auto standard = PrivacyBundle("standard");
  const auto strict = PrivacyBundle("strict");
  const auto maximum = PrivacyBundle("maximum");
  ASSERT_TRUE(standard && strict && maximum);
  EXPECT_FALSE(PrivacyBundle("custom"));
  EXPECT_FALSE(PrivacyBundle("none"));
  // Every level keeps every protection on.
  for (const auto* b : {&*standard, &*strict, &*maximum}) {
    for (const char* p : {prefs::kHttpsOnly, prefs::kBlockTrackers,
                          prefs::kBlockAds, prefs::kWarnDangerousSites,
                          prefs::kBlockThirdPartyCookies}) {
      EXPECT_TRUE(b->prefs.at(p)) << p;
    }
  }
  EXPECT_EQ("automatic", standard->dns_mode);
  EXPECT_TRUE(standard->blocked_by_default.empty());
  EXPECT_FALSE(standard->prefs.at(prefs::kClearCacheOnExit));
  EXPECT_EQ("strict", strict->dns_mode);
  EXPECT_TRUE(strict->blocked_by_default.contains("location"));
  EXPECT_FALSE(strict->blocked_by_default.contains("camera"));  // calls work
  EXPECT_TRUE(strict->prefs.at(prefs::kClearCacheOnExit));
  EXPECT_FALSE(strict->prefs.at(prefs::kClearCookiesOnExit));
  EXPECT_TRUE(maximum->prefs.at(prefs::kClearCookiesOnExit));
  EXPECT_TRUE(maximum->prefs.at(prefs::kClearHistoryOnExit));
}

TEST(PrivacyLevel, LevelIsWhatTheSettingsMatch) {
  for (std::string_view level : kPrivacyLevels)
    EXPECT_EQ(level, PrivacyLevelOf(*PrivacyBundle(level)));
  PrivacySnapshot s = *PrivacyBundle("strict");
  s.prefs[prefs::kBlockAds] = false;
  EXPECT_EQ("custom", PrivacyLevelOf(s));
  s = *PrivacyBundle("standard");
  s.dns_mode = "off";
  EXPECT_EQ("custom", PrivacyLevelOf(s));
  s = *PrivacyBundle("standard");
  s.blocked_by_default.insert("notifications");
  EXPECT_EQ("custom", PrivacyLevelOf(s));
}

}  // namespace velocity
