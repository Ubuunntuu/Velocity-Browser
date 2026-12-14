#include "velocity/browser/site_data_summary.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(SiteDataSummary, GroupsHostsIntoSites) {
  std::vector<SiteData> rows = GroupBySite({
      {"www.news.com", 1000, 2},
      {"news.com", 500, 3},
      {"static.news.com", 0, 1},
      {"shop.example.co.uk", 50, 0},
      {"192.168.1.1", 10, 1},
      {"", 999, 9},  // ignored
  });
  ASSERT_EQ(3u, rows.size());
  EXPECT_EQ("news.com", rows[0].site);
  EXPECT_EQ(1500u, rows[0].bytes);
  EXPECT_EQ(6u, rows[0].cookies);
  EXPECT_EQ((std::vector<std::string>{"news.com", "static.news.com",
                                      "www.news.com"}),
            rows[0].hosts);
  EXPECT_EQ("example.co.uk", rows[1].site);  // public suffix aware
  EXPECT_EQ("192.168.1.1", rows[2].site);    // IPs stay as they are
}

TEST(SiteDataSummary, SortsBySizeThenCookiesThenName) {
  std::vector<SiteData> rows = GroupBySite({
      {"b.com", 0, 5}, {"a.com", 0, 5}, {"c.com", 10, 0}, {"d.com", 0, 9}});
  ASSERT_EQ(4u, rows.size());
  EXPECT_EQ("c.com", rows[0].site);
  EXPECT_EQ("d.com", rows[1].site);
  EXPECT_EQ("a.com", rows[2].site);
  EXPECT_EQ("b.com", rows[3].site);
}

TEST(SiteDataSummary, PrivateRegistriesAreSeparateSites) {
  // Two github.io users must never be merged (and deleted together).
  std::vector<SiteData> rows =
      GroupBySite({{"alice.github.io", 1, 0}, {"bob.github.io", 1, 0}});
  EXPECT_EQ(2u, rows.size());
}

}  // namespace velocity
