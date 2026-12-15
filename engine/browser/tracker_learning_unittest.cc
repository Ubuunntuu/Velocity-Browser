#include "velocity/browser/tracker_learning.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(TrackerLearning, IdentifierCookies) {
  for (const char* id : {"GA1.2.1384736561.1702510000", "a7f3c09e4b1d2e8f",
                         "AKEyXzVg3m_9fQ2LpR", "v1|2c7e1f0a|9b3d"}) {
    EXPECT_TRUE(LooksLikeIdentifier(id)) << id;
  }
  for (const char* flag : {"", "1", "true", "en-US", "dismissed",
                           "1702510000", "aaaaaaaaaaaaaaaa", "yes,no,yes,no",
                           "----------==========",
                           "accepted_all_cookies"}) {
    EXPECT_FALSE(LooksLikeIdentifier(flag)) << flag;
  }
}

TEST(TrackerLearning, HashesAreStableAndOneWay) {
  EXPECT_EQ(HashSiteForLearning("news.com"), HashSiteForLearning("news.com"));
  EXPECT_NE(HashSiteForLearning("news.com"), HashSiteForLearning("shop.com"));
  EXPECT_EQ(16u, HashSiteForLearning("news.com").size());
  EXPECT_EQ(std::string::npos, HashSiteForLearning("news.com").find("news"));
}

TEST(TrackerLearning, LearnedOnTheThirdDifferentSite) {
  base::DictValue seen;
  const std::string a = HashSiteForLearning("a.com");
  const std::string b = HashSiteForLearning("b.com");
  const std::string c = HashSiteForLearning("c.com");
  EXPECT_FALSE(RecordSighting(seen, "tracker.net", a));
  EXPECT_FALSE(RecordSighting(seen, "tracker.net", a));  // same site again
  EXPECT_FALSE(RecordSighting(seen, "tracker.net", b));
  EXPECT_TRUE(RecordSighting(seen, "tracker.net", c));
  EXPECT_FALSE(seen.contains("tracker.net"));  // moved to the learned list
  // Another tracker is counted separately.
  EXPECT_FALSE(RecordSighting(seen, "other.net", a));
  EXPECT_EQ(1u, seen.size());
}

TEST(TrackerLearning, TableIsBounded) {
  base::DictValue seen;
  for (size_t i = 0; i < kMaxWatchedTrackers + 50; ++i)
    RecordSighting(seen, "t" + std::to_string(i) + ".net", "x");
  EXPECT_EQ(kMaxWatchedTrackers, seen.size());
}

}  // namespace velocity
