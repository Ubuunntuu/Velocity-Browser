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

TEST(AdIndex, Redirects) {
  constexpr char kRedirectList[] = R"(! redirects
||ads.example^
||gpt.example/tag/gpt.js$script,redirect=googletagservices.com/gpt.js:5
||pixel.example/p.gif$image,redirect-rule=1x1.gif
||ads.example/ad.js$script,redirect-rule=noopjs
@@||ads.example/ad.js$script,redirect-rule,domain=keep.com
||unknown.example/x.js$script,redirect=does-not-exist.js
||frames.example^$redirect=noop.html
||untyped.example^$redirect=noop.txt
||ads.example/v.xml$xhr,redirect=noopvast-2.0
)";
  std::optional<AdIndex> index = BuildAdIndex(kRedirectList, /*min_rules=*/1);
  ASSERT_TRUE(index);
  // gpt, pixel, ad.js, v.xml; unknown resources and frame/untyped rules
  // are dropped (the exception is in the index but isn't counted).
  EXPECT_EQ(4u, index->redirect_rules);
  // Packed and unpacked like the shared copy page processes get.
  const std::vector<uint8_t> packed = PackAdIndex(*index);
  std::optional<AdIndexView> view = UnpackAdIndex(packed);
  ASSERT_TRUE(view);
  subresource_filter::IndexedRulesetMatcher main(view->main);
  subresource_filter::IndexedRulesetMatcher redirects(view->redirects);
  RedirectTable table(view->redirect_table);
  const url::Origin page = O("https://news.com/");
  auto find = [&](const char* url, p::ElementType type,
                  const url::Origin& origin) {
    return FindAdRedirect(main, redirects, table, GURL(url), origin, type);
  };

  // $redirect blocks by itself, and serves the stand-in.
  EXPECT_TRUE(IsAdRequest(main, GURL("https://gpt.example/tag/gpt.js"), page,
                          p::ELEMENT_TYPE_SCRIPT));
  EXPECT_EQ("googletagservices_gpt.js",
            find("https://gpt.example/tag/gpt.js", p::ELEMENT_TYPE_SCRIPT, page));
  // Only for the type it names.
  EXPECT_FALSE(find("https://gpt.example/tag/gpt.js", p::ELEMENT_TYPE_IMAGE, page));
  // $redirect-rule doesn't block by itself...
  EXPECT_FALSE(IsAdRequest(main, GURL("https://pixel.example/p.gif"), page,
                           p::ELEMENT_TYPE_IMAGE));
  EXPECT_FALSE(find("https://pixel.example/p.gif", p::ELEMENT_TYPE_IMAGE, page));
  // ...but replaces what another rule blocks.
  EXPECT_EQ("noop.js",
            find("https://ads.example/ad.js", p::ELEMENT_TYPE_SCRIPT, page));
  EXPECT_EQ("noop-vast2.xml",
            find("https://ads.example/v.xml", p::ELEMENT_TYPE_XMLHTTPREQUEST, page));
  // @@...$redirect-rule: still blocked, but no stand-in on that site.
  const url::Origin keep = O("https://keep.com/");
  EXPECT_TRUE(IsAdRequest(main, GURL("https://ads.example/ad.js"), keep,
                          p::ELEMENT_TYPE_SCRIPT));
  EXPECT_FALSE(find("https://ads.example/ad.js", p::ELEMENT_TYPE_SCRIPT, keep));
  // Dropped rules: neither blocked nor redirected.
  EXPECT_FALSE(IsAdRequest(main, GURL("https://unknown.example/x.js"), page,
                           p::ELEMENT_TYPE_SCRIPT));
  EXPECT_FALSE(find("https://frames.example/", p::ELEMENT_TYPE_SUBDOCUMENT, page));
  EXPECT_FALSE(find("https://untyped.example/a", p::ELEMENT_TYPE_SCRIPT, page));

  // Survives the on-disk cache.
  const uint64_t hash = 42;
  std::optional<AdIndex> cached =
      ParseAdIndexCache(SerializeAdIndexCache(*index, hash), hash);
  ASSERT_TRUE(cached);
  EXPECT_EQ(index->redirect_rules, cached->redirect_rules);
  EXPECT_EQ(index->redirect_table, cached->redirect_table);
  EXPECT_EQ(index->redirect_index, cached->redirect_index);
}

TEST(AdIndex, ProceduralRulesBecomeScriptlets) {
  constexpr char kProceduralList[] = R"(! procedural
||ads.example^
example.com##.card:has-text(Sponsored)
example.com##.card:has-text(/promot(ed|ion)/i):upward(2)
example.com#?#.plain-via-extended-syntax
##.generic:has-text(ad)
example.com##.x:style(background: url(https://evil.example/t.png))
example.com##.y:matches-prop(foo)
example.com##.plain-css
)";
  std::optional<AdIndex> index = BuildAdIndex(kProceduralList, /*min_rules=*/1);
  ASSERT_TRUE(index);
  // The three site-specific procedural rules; the generic one, the
  // :style(url()) one, the unsupported operator and plain CSS aren't.
  EXPECT_EQ(3u, index->scriptlet_rules);
  EXPECT_NE(std::string::npos, index->scriptlets.find(".card:has-text(Sponsored)"));
  EXPECT_EQ(std::string::npos, index->scriptlets.find("evil.example"));
  EXPECT_EQ(std::string::npos, index->scriptlets.find(".plain-css"));
}

}  // namespace velocity
