#include "velocity/common/scriptlets.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "velocity/common/ad_index.h"

namespace velocity {

using Calls = std::vector<std::vector<std::string>>;

TEST(Scriptlets, ParsesAliasesArgsAndDomains) {
  auto r = ParseScriptletRule(
      "a.com,~b.a.com,ex.*##+js(set, ads.enabled, false)");
  ASSERT_TRUE(r);
  EXPECT_EQ("set-constant", r->name);
  EXPECT_EQ((std::vector<std::string>{"ads.enabled", "false"}), r->args);
  EXPECT_EQ((std::vector<std::string>{"a.com", "ex.*"}), r->include);
  EXPECT_EQ((std::vector<std::string>{"b.a.com"}), r->exclude);
  // Escaped commas and quotes.
  auto r2 = ParseScriptletRule(R"(x.com##+js(nostif, /a\,b/, '100'))");
  ASSERT_TRUE(r2);
  EXPECT_EQ((std::vector<std::string>{"/a,b/", "100"}), r2->args);
}

TEST(Scriptlets, RejectsTrustedUnknownAndGeneric) {
  EXPECT_FALSE(ParseScriptletRule("x.com##+js(trusted-rpnt, script, a, b)"));
  EXPECT_FALSE(ParseScriptletRule("x.com##+js(no-such-thing)"));
  EXPECT_FALSE(ParseScriptletRule("##+js(aopr, foo)"));  // every site
  EXPECT_FALSE(ParseScriptletRule("x.com##.ad"));
  EXPECT_FALSE(ParseScriptletRule("x.com##+js(set, a, b\tc)"));
  EXPECT_TRUE(ParseScriptletRule("#@#+js(aopr, foo)"));  // generic exception
}

TEST(Scriptlets, MatchingAndExceptions) {
  std::vector<ScriptletRule> rules;
  for (const char* line : {
           "news.com##+js(aopr, adblock)",
           "news.com,~live.news.com##+js(set, ads, false)",
           "example.*##+js(nowoif)",
           "shop.com##+js(aeld, click, popunder)",
           "shop.com#@#+js(aeld, click, popunder)",
           "quiet.org##+js(aopr, x)",
           "quiet.org#@#+js()",
           "#@#+js(nowoif)",
           "other.net##+js(nowoif)",
       }) {
    auto r = ParseScriptletRule(line);
    ASSERT_TRUE(r) << line;
    rules.push_back(*r);
  }
  // Round trip through the stored form.
  ScriptletTable table(DeserializeScriptlets(SerializeScriptlets(rules)));
  EXPECT_EQ(rules.size(), table.size());

  EXPECT_EQ((Calls{{"abort-on-property-read", "adblock"},
                   {"set-constant", "ads", "false"}}),
            table.ForHost("www.news.com"));
  EXPECT_EQ((Calls{{"abort-on-property-read", "adblock"}}),
            table.ForHost("live.news.com"));
  EXPECT_EQ(Calls{}, table.ForHost("news.com.evil.org"));
  EXPECT_EQ(Calls{}, table.ForHost("fakenews.com"));
  // Entity, but the generic nowoif exception wins everywhere.
  EXPECT_EQ(Calls{}, table.ForHost("www.example.co.uk"));
  EXPECT_EQ(Calls{}, table.ForHost("other.net"));
  // Exact exception; "#@#+js()" turns off all.
  EXPECT_EQ(Calls{}, table.ForHost("shop.com"));
  EXPECT_EQ(Calls{}, table.ForHost("quiet.org"));
}

TEST(Scriptlets, StoredInTheAdIndex) {
  constexpr char kList[] = R"(! list
||ads.example^
news.com##+js(aopr, adblock)
news.com##+js(trusted-set-cookie, a, b)
)";
  std::optional<AdIndex> index = BuildAdIndex(kList, 1);
  ASSERT_TRUE(index);
  EXPECT_EQ(1u, index->scriptlet_rules);
  const std::vector<uint8_t> packed = PackAdIndex(*index);
  std::optional<AdIndexView> view = UnpackAdIndex(packed);
  ASSERT_TRUE(view);
  ScriptletTable table(DeserializeScriptlets(view->scriptlets));
  EXPECT_EQ((Calls{{"abort-on-property-read", "adblock"}}),
            table.ForHost("news.com"));
  // And through the disk cache.
  const std::string_view lists[] = {kList};
  auto back = ParseAdIndexCache(SerializeAdIndexCache(*index, HashAdLists(lists)),
                                HashAdLists(lists));
  ASSERT_TRUE(back);
  EXPECT_EQ(index->scriptlets, back->scriptlets);
}

}  // namespace velocity

namespace velocity {

TEST(Scriptlets, ProceduralRules) {
  std::optional<ScriptletRule> r =
      ParseProceduralRule("a.com,~b.a.com##div:has-text(Ad):upward(1)");
  ASSERT_TRUE(r);
  EXPECT_EQ(kProceduralScriptlet, r->name);
  EXPECT_EQ(std::vector<std::string>{"div:has-text(Ad):upward(1)"}, r->args);
  EXPECT_EQ(std::vector<std::string>{"a.com"}, r->include);
  EXPECT_EQ(std::vector<std::string>{"b.a.com"}, r->exclude);

  EXPECT_FALSE(ParseProceduralRule("a.com##.plain"));       // plain CSS
  EXPECT_FALSE(ParseProceduralRule("##div:has-text(x)"));   // generic
  EXPECT_FALSE(ParseProceduralRule("a.com##+js(aopr, x)"));  // scriptlet
  EXPECT_FALSE(ParseProceduralRule("a.com##.x:others()"));  // unsupported
  for (const char* bad :
       {"a.com##.x:style(background:url(//t.example/p))",
        "a.com##.x:style(color:red} body{display:none)",
        "a.com##.x:style(color:red/*)", "a.com##.x:style(@import x)"}) {
    EXPECT_FALSE(ParseProceduralRule(bad)) << bad;
  }
  EXPECT_TRUE(ParseProceduralRule("a.com##.x:style(height: 0 !important)"));

  // Exceptions cancel the same rule, like scriptlets.
  std::optional<ScriptletRule> ex =
      ParseProceduralRule("sub.a.com#@#div:has-text(Ad):upward(1)");
  ASSERT_TRUE(ex);
  EXPECT_TRUE(ex->exception);
  std::vector<ScriptletRule> rules = {*r, *ex};
  ScriptletTable table(DeserializeScriptlets(SerializeScriptlets(rules)));
  EXPECT_EQ(1u, table.ForHost("www.a.com").size());
  EXPECT_TRUE(table.ForHost("sub.a.com").empty());

  // Lists can't call it as a scriptlet.
  EXPECT_FALSE(ParseScriptletRule("a.com##+js(velocity-procedural, .x)"));
}

}  // namespace velocity
