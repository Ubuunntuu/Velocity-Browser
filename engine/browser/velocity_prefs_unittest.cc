#include "velocity/browser/velocity_prefs.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

TEST(Settings, OnlyKnownKeysAndValuesAccepted) {
  using prefs::ValidateSetting;
  EXPECT_TRUE(ValidateSetting(prefs::kSearchEngine, base::Value("brave")));
  EXPECT_TRUE(ValidateSetting(prefs::kStartup, base::Value("new_tab")));
  EXPECT_TRUE(ValidateSetting(prefs::kWebsiteAppearance, base::Value("light")));
  EXPECT_TRUE(ValidateSetting(prefs::kShowBookmarksBar, base::Value(false)));
  EXPECT_TRUE(ValidateSetting(prefs::kSuspendAfterMinutes, base::Value(10)));
  EXPECT_TRUE(ValidateSetting(prefs::kSuspendAfterMinutes, base::Value(0)));
  EXPECT_FALSE(ValidateSetting(prefs::kSuspendAfterMinutes, base::Value(1)));
  EXPECT_FALSE(ValidateSetting(prefs::kSuspendAfterMinutes, base::Value("30")));
  EXPECT_TRUE(ValidateSetting(prefs::kHttpsOnly, base::Value(false)));
  EXPECT_FALSE(ValidateSetting(prefs::kHttpsOnly, base::Value("off")));
  EXPECT_TRUE(ValidateSetting(prefs::kBlockThirdPartyCookies, base::Value(true)));
  EXPECT_FALSE(ValidateSetting(prefs::kBlockThirdPartyCookies, base::Value(0)));
  EXPECT_TRUE(ValidateSetting(prefs::kReduceFingerprinting, base::Value(false)));
  EXPECT_TRUE(ValidateSetting(prefs::kNewTabPage, base::Value("blank")));
  EXPECT_FALSE(ValidateSetting(prefs::kNewTabPage, base::Value("https://evil")));
  // The new tab page writes its own settings; Settings can't.
  EXPECT_FALSE(ValidateSetting(prefs::kNtpBackground, base::Value("default")));
  EXPECT_FALSE(ValidateSetting(prefs::kReduceFingerprinting, base::Value("no")));
  EXPECT_TRUE(ValidateSetting(prefs::kFreezeAfterMinutes, base::Value(1)));
  EXPECT_TRUE(ValidateSetting(prefs::kFreezeAfterMinutes, base::Value(0)));
  EXPECT_FALSE(ValidateSetting(prefs::kFreezeAfterMinutes, base::Value(30)));
  EXPECT_TRUE(ValidateSetting(prefs::kPerformanceProfile, base::Value("gaming")));
  EXPECT_TRUE(ValidateSetting(prefs::kPerformanceProfile, base::Value("auto")));
  EXPECT_FALSE(ValidateSetting(prefs::kPerformanceProfile, base::Value("turbo")));
  EXPECT_FALSE(ValidateSetting(prefs::kPerformanceProfile, base::Value(1)));
  // Wrong values or types.
  EXPECT_FALSE(ValidateSetting(prefs::kSearchEngine, base::Value("evil.example")));
  EXPECT_FALSE(ValidateSetting(prefs::kStartup, base::Value(1)));
  EXPECT_FALSE(ValidateSetting(prefs::kShowBookmarksBar, base::Value("yes")));
  // Anything that isn't a user setting, e.g. internal Chromium prefs.
  EXPECT_FALSE(ValidateSetting("velocity.unknown", base::Value("x")));
  EXPECT_FALSE(ValidateSetting("profile.content_settings", base::Value("x")));
}

TEST(Settings, SearchUsesChosenEngineAndEscapes) {
  GURL url = OmniboxTextToURL("rust & c++",
                              prefs::SearchEngineById("startpage"));
  EXPECT_TRUE(url.SchemeIs("https"));
  EXPECT_EQ("www.startpage.com", url.host());
  // The query is one escaped parameter: '&' and '+' can't inject new ones.
  EXPECT_EQ("q=rust+%26+c%2B%2B", url.query());
}

TEST(Settings, UnknownEngineFallsBackToDefault) {
  EXPECT_STREQ("duckduckgo", prefs::SearchEngineById("nope").id);
}

}  // namespace velocity
