#include "velocity/common/ad_index.h"

#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace velocity {

namespace {

namespace p = url_pattern_index::proto;

constexpr char kList[] = R"([Adblock Plus 2.0]
! Title: test list
||ads.example^
/banner/*$image
||tracker.example^$third-party
||cdn.example/ads.js$script
@@||ads.example/allowed^
example.com##.ad-box
)";

url::Origin O(const char* s) {
  return url::Origin::Create(GURL(s));
}

}  // namespace

TEST(AdIndex, MatchesAdblockSyntax) {
  std::optional<AdIndex> index = BuildAdIndex(kList, /*min_rules=*/1);
  ASSERT_TRUE(index);
  EXPECT_EQ(5u, index->url_rules);  // the ## rule isn't a URL rule
  subresource_filter::IndexedRulesetMatcher m(index->data);
  const url::Origin page = O("https://news.com/");
  // Domain anchor, any type.
  EXPECT_TRUE(IsAdRequest(m, GURL("https://ads.example/x.js"), page,
                          p::ELEMENT_TYPE_SCRIPT));
  EXPECT_TRUE(IsAdRequest(m, GURL("https://sub.ads.example/a.png"), page,
                          p::ELEMENT_TYPE_IMAGE));
  // @@ exception wins.
  EXPECT_FALSE(IsAdRequest(m, GURL("https://ads.example/allowed/x"), page,
                           p::ELEMENT_TYPE_SCRIPT));
  // Path rule limited to images.
  EXPECT_TRUE(IsAdRequest(m, GURL("https://a.com/banner/1.gif"), page,
                          p::ELEMENT_TYPE_IMAGE));
  EXPECT_FALSE(IsAdRequest(m, GURL("https://a.com/banner/1.js"), page,
                           p::ELEMENT_TYPE_SCRIPT));
  // $third-party: blocked from news.com, not on its own site.
  EXPECT_TRUE(IsAdRequest(m, GURL("https://tracker.example/p"), page,
                          p::ELEMENT_TYPE_XMLHTTPREQUEST));
  EXPECT_FALSE(IsAdRequest(m, GURL("https://tracker.example/p"),
                           O("https://tracker.example/"),
                           p::ELEMENT_TYPE_XMLHTTPREQUEST));
  // Unrelated requests load.
  EXPECT_FALSE(IsAdRequest(m, GURL("https://cdn.example/app.js"), page,
                           p::ELEMENT_TYPE_SCRIPT));
}

TEST(AdIndex, RejectsTinyLists) {
  EXPECT_FALSE(BuildAdIndex("! only a comment\n", /*min_rules=*/1));
  EXPECT_FALSE(BuildAdIndex(kList, /*min_rules=*/1000));
}

TEST(AdIndex, CacheRoundTripAndStaleness) {
  std::optional<AdIndex> index = BuildAdIndex(kList, 1);
  ASSERT_TRUE(index);
  const std::string_view lists[] = {kList};
  const uint64_t hash = HashAdLists(lists);
  std::vector<uint8_t> file = SerializeAdIndexCache(*index, hash);
  std::optional<AdIndex> back = ParseAdIndexCache(file, hash);
  ASSERT_TRUE(back);
  EXPECT_EQ(index->data, back->data);
  EXPECT_EQ(index->url_rules, back->url_rules);
  EXPECT_EQ(index->style_rules, back->style_rules);
  // A new list text, lists split differently, a corrupt byte, or a
  // truncated file: rebuild.
  const std::string changed = std::string(kList) + "||new.example^\n";
  const std::string_view changed_lists[] = {changed};
  EXPECT_FALSE(ParseAdIndexCache(file, HashAdLists(changed_lists)));
  const std::string_view split[] = {std::string_view(kList).substr(0, 10),
                                    std::string_view(kList).substr(10)};
  EXPECT_NE(hash, HashAdLists(split));
  std::vector<uint8_t> corrupt = file;
  corrupt[corrupt.size() / 2] ^= 0xFF;
  EXPECT_FALSE(ParseAdIndexCache(corrupt, hash));
  EXPECT_FALSE(ParseAdIndexCache(base::span(file).first(20u), hash));
}

TEST(AdIndex, ElementTypes) {
  using network::mojom::RequestDestination;
  EXPECT_EQ(p::ELEMENT_TYPE_SCRIPT, AdElementTypeFor(RequestDestination::kScript));
  EXPECT_EQ(p::ELEMENT_TYPE_IMAGE, AdElementTypeFor(RequestDestination::kImage));
  EXPECT_EQ(p::ELEMENT_TYPE_XMLHTTPREQUEST,
            AdElementTypeFor(RequestDestination::kEmpty));
  EXPECT_EQ(p::ELEMENT_TYPE_SUBDOCUMENT,
            AdElementTypeFor(RequestDestination::kIframe));
}

}  // namespace velocity
