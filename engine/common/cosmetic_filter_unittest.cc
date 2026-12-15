#include "velocity/common/cosmetic_filter.h"

#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "velocity/common/ad_index.h"

namespace velocity {

namespace {

constexpr char kList[] = R"([Adblock Plus 2.0]
||ads.example^
##.ad-banner
###sponsor-box
##div.promo > .inner
##[data-ad]
##div
news.com##.news-ad
news.com,blog.org##aside[data-sponsored]
shop.com#@#.ad-banner
example.com##+js(set-constant, ads, false)
example.com##.x:has-text(Sponsored)
evil.com##a{} body{display:none}
@@||quiet.com^$elemhide
@@||nogeneric.com^$generichide
@@||ubo.net^$ghide
@@||off.org^$document
)";

AdIndex Index() {
  std::optional<AdIndex> index = BuildAdIndex(kList, /*min_rules=*/1);
  CHECK(index);
  return *index;
}

CosmeticFilter For(const AdIndex& index, const char* url) {
  return CosmeticFilter({index.data, index.hide_exceptions}, GURL(url),
                        url::Origin::Create(GURL(url)));
}

}  // namespace

TEST(CosmeticFilter, IndexKeepsOnlyUsableSelectors) {
  // Kept: .ad-banner, #sponsor-box, div.promo > .inner, news.com's two,
  // the shared aside rule, shop.com's exception and evil.com's (made safe
  // later). Dropped: unanchored generics ([data-ad], div), scriptlets and
  // procedural selectors.
  EXPECT_GE(Index().style_rules, 6u);
}

TEST(CosmeticFilter, SiteRulesForThatSiteOnly) {
  AdIndex index = Index();
  CosmeticFilter news = For(index, "https://www.news.com/a");
  const std::string css = news.SiteCss();
  EXPECT_NE(std::string::npos, css.find(".news-ad{display:none!important}"));
  EXPECT_NE(std::string::npos, css.find("aside[data-sponsored]{"));
  CosmeticFilter other = For(index, "https://other.com/");
  EXPECT_EQ("", other.SiteCss());
}

TEST(CosmeticFilter, GenericRulesOnlyForNamesOnThePage) {
  AdIndex index = Index();
  CosmeticFilter f = For(index, "https://other.com/");
  const std::vector<std::string> none_classes = {"article", "nav"};
  EXPECT_EQ("", f.CssForNames(none_classes, {}));
  const std::vector<std::string> classes = {"ad-banner", "inner"};
  const std::vector<std::string> ids = {"sponsor-box"};
  const std::string css = f.CssForNames(classes, ids);
  EXPECT_NE(std::string::npos, css.find(".ad-banner{display:none!important}"));
  EXPECT_NE(std::string::npos, css.find("#sponsor-box{"));
  EXPECT_NE(std::string::npos, css.find("div.promo > .inner{"));
  // Asked again: nothing new.
  EXPECT_EQ("", f.CssForNames(classes, ids));
  EXPECT_TRUE(f.AlreadyChecked(".ad-banner"));
  // Unanchored generic rules are never applied.
  EXPECT_EQ(std::string::npos, css.find("[data-ad]"));
}

TEST(CosmeticFilter, ExceptionsApply) {
  AdIndex index = Index();
  // #@# for one selector on one site.
  CosmeticFilter shop = For(index, "https://shop.com/");
  const std::vector<std::string> classes = {"ad-banner"};
  EXPECT_EQ("", shop.CssForNames(classes, {}));
  // $elemhide: nothing at all.
  CosmeticFilter quiet = For(index, "https://quiet.com/");
  EXPECT_FALSE(quiet.enabled());
  EXPECT_EQ("", quiet.CssForNames(classes, {}));
  // $generichide: site rules only.
  CosmeticFilter nogeneric = For(index, "https://nogeneric.com/");
  EXPECT_TRUE(nogeneric.enabled());
  EXPECT_EQ("", nogeneric.CssForNames(classes, {}));
  // uBlock Origin's alias, and $document.
  CosmeticFilter ubo = For(index, "https://www.ubo.net/");
  EXPECT_EQ("", ubo.CssForNames(classes, {}));
  CosmeticFilter off = For(index, "https://off.org/");
  EXPECT_FALSE(off.enabled());
  // Unaffected site.
  CosmeticFilter other = For(index, "https://other.com/");
  EXPECT_NE("", other.CssForNames(classes, {}));
}

TEST(AdIndex, PackedRoundTrip) {
  AdIndex index = Index();
  std::vector<uint8_t> packed = PackAdIndex(index);
  std::optional<AdIndexView> view = UnpackAdIndex(packed);
  ASSERT_TRUE(view);
  EXPECT_TRUE(std::ranges::equal(view->main, index.data));
  EXPECT_TRUE(std::ranges::equal(view->hide_exceptions, index.hide_exceptions));
  EXPECT_FALSE(UnpackAdIndex(base::span(packed).first(4u)));
}

TEST(CosmeticFilter, ListsCannotInjectCss) {
  AdIndex index = Index();
  CosmeticFilter evil = For(index, "https://evil.com/");
  const std::string css = evil.SiteCss();
  EXPECT_EQ(std::string::npos, css.find("body"));
  EXPECT_EQ(std::string::npos, css.find("+js("));
  CosmeticFilter example = For(index, "https://example.com/");
  EXPECT_EQ("", example.SiteCss());
}

}  // namespace velocity
