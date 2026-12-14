#include "velocity/common/tracker_index.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity {

namespace {

constexpr char kList[] =
    "[Adblock Plus 1.1]\n"
    "! Title: test\n"
    "||tracker.example^\n"
    "||ads.metrics.net^$third-party\n"
    "||pixel.shop^$image,script\n"
    "||cdn.analytics.org^\n"
    "@@||ok.cdn.analytics.org^\n"
    "||path.example/track.js\n"          // path: skipped
    "||scoped.example^$domain=news.com\n"  // site-specific: skipped
    "||weird.example^$~third-party\n"      // first-party only: skipped
    "example.com##.banner\n"               // cosmetic: skipped
    "||UPPER.example^\n";                  // not normalised: skipped

TrackerIndex Index(const std::vector<uint8_t>& bytes) {
  std::optional<TrackerIndex> index = TrackerIndex::FromBytes(bytes);
  EXPECT_TRUE(index);
  return *index;
}

}  // namespace

TEST(TrackerIndex, ParsesDomainRulesOnly) {
  TrackerRules rules = ParseFilterList(kList);
  EXPECT_EQ((std::vector<std::string>{"tracker.example", "ads.metrics.net",
                                      "pixel.shop", "cdn.analytics.org"}),
            rules.block);
  EXPECT_EQ(std::vector<std::string>{"ok.cdn.analytics.org"}, rules.allow);
}

TEST(TrackerIndex, MatchesDomainAndSubdomains) {
  std::vector<uint8_t> bytes = BuildTrackerIndex(ParseFilterList(kList));
  TrackerIndex index = Index(bytes);
  EXPECT_EQ(4u, index.block_count());
  EXPECT_TRUE(index.BlocksHost("tracker.example"));
  EXPECT_TRUE(index.BlocksHost("a.b.tracker.example"));
  EXPECT_TRUE(index.BlocksHost("tracker.example."));
  EXPECT_FALSE(index.BlocksHost("nottracker.example"));
  EXPECT_FALSE(index.BlocksHost("example"));
  EXPECT_FALSE(index.BlocksHost("metrics.net"));  // only the subdomain is
  EXPECT_TRUE(index.BlocksHost("x.cdn.analytics.org"));
  EXPECT_FALSE(index.BlocksHost("ok.cdn.analytics.org"));    // exception
  EXPECT_FALSE(index.BlocksHost("a.ok.cdn.analytics.org"));  // exception
}

TEST(TrackerIndex, RejectsDamagedIndexes) {
  std::vector<uint8_t> bytes = BuildTrackerIndex(ParseFilterList(kList));
  EXPECT_FALSE(TrackerIndex::FromBytes({}));
  for (size_t len = 0; len < bytes.size(); ++len) {
    EXPECT_FALSE(
        TrackerIndex::FromBytes(base::span(bytes).first(len)))
        << len;
  }
  std::vector<uint8_t> bad_magic = bytes;
  bad_magic[0] ^= 0xff;
  EXPECT_FALSE(TrackerIndex::FromBytes(bad_magic));
  std::vector<uint8_t> huge_count = bytes;
  huge_count[15] = 0x7f;  // block count far beyond the data
  EXPECT_FALSE(TrackerIndex::FromBytes(huge_count));
}

TEST(TrackerIndex, EmptyListBlocksNothing) {
  std::vector<uint8_t> bytes = BuildTrackerIndex({});
  EXPECT_FALSE(Index(bytes).BlocksHost("tracker.example"));
}

TEST(TrackerIndex, ThirdPartyIsBySite) {
  const GURL page("https://www.news.com/article");
  EXPECT_FALSE(IsThirdParty(GURL("https://static.news.com/a.js"), page));
  EXPECT_TRUE(IsThirdParty(GURL("https://tracker.example/p.gif"), page));
  EXPECT_TRUE(IsThirdParty(GURL("wss://tracker.example/s"), page));
  // github.io is a public suffix: different users are different sites.
  EXPECT_TRUE(IsThirdParty(GURL("https://b.github.io/"),
                           GURL("https://a.github.io/")));
  EXPECT_FALSE(IsThirdParty(GURL("data:image/png;base64,AA"), page));
  EXPECT_FALSE(IsThirdParty(GURL("https://tracker.example/"), GURL()));
}

}  // namespace velocity
