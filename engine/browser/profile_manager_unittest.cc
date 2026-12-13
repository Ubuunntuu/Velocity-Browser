#include "velocity/browser/profile_manager.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(Profiles, NamesAreCleanedUp) {
  EXPECT_EQ("Gaming", SanitizeProfileName("  Gaming \n"));
  EXPECT_EQ("WorkStuff", SanitizeProfileName("Work\x01\x7f" "Stuff"));
  EXPECT_EQ("", SanitizeProfileName("   "));
  EXPECT_LE(SanitizeProfileName(std::string(200, 'x')).size(), 40u);
  // Multi-byte characters are never cut in half.
  std::string cut = SanitizeProfileName(std::string(30, 'a') + "ééééééé");
  EXPECT_LE(cut.size(), 40u);
  EXPECT_EQ(cut, SanitizeProfileName(cut));
}

TEST(Profiles, OnlyGeneratedFolderNamesAreValid) {
  EXPECT_TRUE(IsValidProfileDir("Default"));
  EXPECT_TRUE(IsValidProfileDir("Profile 1"));
  EXPECT_TRUE(IsValidProfileDir("Profile 42"));
  for (const char* bad : {"", "..", "../etc", "Profile 0", "Profile -1",
                          "Profile 1/..", "Profile x", "profile 1",
                          "Profile 01", "/tmp", "Gaming"}) {
    EXPECT_FALSE(IsValidProfileDir(bad)) << bad;
  }
}

TEST(Profiles, NextFolderFillsGaps) {
  std::vector<ProfileInfo> p = {{"Default", "Personal", 0}};
  EXPECT_EQ("Profile 1", NextProfileDir(p));
  p.push_back({"Profile 1", "A", 1});
  p.push_back({"Profile 3", "B", 2});
  EXPECT_EQ("Profile 2", NextProfileDir(p));
}

}  // namespace velocity
