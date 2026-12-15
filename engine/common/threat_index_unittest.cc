#include "velocity/common/threat_index.h"

#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity {

TEST(ThreatIndex, RuleConversion) {
  EXPECT_EQ("||evil.example^$subdocument", ThreatRuleFrom("Evil.Example", false));
  EXPECT_EQ("||x.com/path^$subdocument", ThreatRuleFrom("||x.com/path^$all", false));
  EXPECT_EQ("||scam.net^$subdocument", ThreatRuleFrom("||scam.net^$doc", true));
  // Badware lists: only document rules.
  EXPECT_FALSE(ThreatRuleFrom("||cdn.example/miner.js$script", true));
  EXPECT_FALSE(ThreatRuleFrom("evil.example", true));
  // Narrowed rules, cosmetics, comments, match-everything.
  EXPECT_FALSE(ThreatRuleFrom("||a.com^$doc,domain=b.com", true));
  EXPECT_FALSE(ThreatRuleFrom("a.com##.x", false));
  EXPECT_FALSE(ThreatRuleFrom("! comment", false));
  EXPECT_FALSE(ThreatRuleFrom("*$all", false));
  EXPECT_FALSE(ThreatRuleFrom("localhost", false));  // no dot
  EXPECT_FALSE(ThreatRuleFrom("login$all", false));  // unanchored
  EXPECT_FALSE(ThreatRuleFrom("||*.com^$all", false));
  EXPECT_EQ("|https://bad.example/x$subdocument",
            ThreatRuleFrom("|https://bad.example/x$doc", false));
}

TEST(ThreatIndex, MatchesWholeSitesAndPaths) {
  constexpr char kList[] = R"(! Title: test
evil.example
||files.example/payload.exe^$all
!#if env_safari
safari-only.example
!#endif
)";
  std::optional<ThreatIndex> index = BuildThreatIndex(kList, false, 1);
  ASSERT_TRUE(index);
  EXPECT_EQ(2u, index->rules);
  subresource_filter::IndexedRulesetMatcher m(index->data);
  EXPECT_TRUE(IsThreatUrl(m, GURL("https://evil.example/login")));
  EXPECT_TRUE(IsThreatUrl(m, GURL("http://secure.evil.example/")));
  EXPECT_FALSE(IsThreatUrl(m, GURL("https://notevil.example/")));
  EXPECT_FALSE(IsThreatUrl(m, GURL("https://evil.example.org/")));
  EXPECT_FALSE(IsThreatUrl(m, GURL("https://good.com/?r=evil.example")));
  EXPECT_TRUE(IsThreatUrl(m, GURL("https://files.example/payload.exe")));
  EXPECT_FALSE(IsThreatUrl(m, GURL("https://files.example/readme.txt")));
  EXPECT_FALSE(IsThreatUrl(m, GURL("https://safari-only.example/")));
  EXPECT_FALSE(IsThreatUrl(m, GURL("file:///evil.example")));
  EXPECT_FALSE(BuildThreatIndex(kList, false, 100));
}

}  // namespace velocity
