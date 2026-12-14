#include "velocity/common/velocity_urls.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/url_util.h"

namespace velocity {

class VelocityUrls : public testing::Test {
 protected:
  void SetUp() override {
    // In the browser this is done by VelocityContentClient.
    url::AddStandardScheme(kVelocityScheme, url::SCHEME_WITH_HOST);
  }
  url::ScopedSchemeRegistryForTests registry_;
};

TEST_F(VelocityUrls, MapsKnownPagesBothWays) {
  GURL url("velocity://settings/");
  ASSERT_TRUE(VelocityToInternalURL(&url));
  EXPECT_EQ(GURL("chrome://settings/"), url);
  ASSERT_TRUE(InternalToVelocityURL(&url));
  EXPECT_EQ(GURL("velocity://settings/"), url);
  EXPECT_EQ(GURL("velocity://history/"), VelocityPageURL("history"));
  GURL site_data("velocity://site-data/");
  EXPECT_TRUE(VelocityToInternalURL(&site_data));
  EXPECT_EQ(GURL("chrome://site-data/"), site_data);
  GURL perf("velocity://performance/");
  EXPECT_TRUE(VelocityToInternalURL(&perf));
  EXPECT_EQ(GURL("chrome://performance/"), perf);
}

TEST_F(VelocityUrls, ShortFormNormalizes) {
  // Standard scheme: "velocity:settings" canonicalizes like "chrome:settings".
  GURL url("velocity:settings");
  EXPECT_EQ(GURL("velocity://settings/"), url);
  EXPECT_TRUE(VelocityToInternalURL(&url));
}

TEST_F(VelocityUrls, GpuPageHasItsOwnInternalName) {
  GURL url("velocity://gpu/");
  ASSERT_TRUE(VelocityToInternalURL(&url));
  EXPECT_EQ(GURL("chrome://velocity-gpu/"), url);
  ASSERT_TRUE(InternalToVelocityURL(&url));
  EXPECT_EQ(GURL("velocity://gpu/"), url);
  // Chromium's own chrome://gpu is not ours and is never renamed.
  GURL theirs("chrome://gpu/");
  EXPECT_FALSE(InternalToVelocityURL(&theirs));
  // The internal name isn't a velocity:// page either.
  GURL internal_name("velocity://velocity-gpu/");
  EXPECT_FALSE(VelocityToInternalURL(&internal_name));
}

TEST_F(VelocityUrls, LeavesEverythingElseAlone) {
  for (const char* spec :
       {"velocity://evil/", "chrome://gpu/", "https://settings/"}) {
    GURL url(spec);
    GURL before = url;
    EXPECT_FALSE(VelocityToInternalURL(&url)) << spec;
    EXPECT_FALSE(InternalToVelocityURL(&url)) << spec;
    EXPECT_EQ(before, url) << spec;
  }
}

}  // namespace velocity
