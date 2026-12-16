#include "velocity/browser/omnibox_suggestions.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {

const base::Time kNow = base::Time::FromSecondsSinceUnixEpoch(1'800'000'000);

SuggestionCandidate C(const char* url,
                      const char16_t* title,
                      int visits,
                      int typed = 0,
                      base::TimeDelta age = base::Days(2),
                      bool bookmarked = false) {
  return {GURL(url), title, visits, typed, kNow - age, bookmarked};
}

SuggestionResult Rank(const std::u16string& input,
                      std::vector<SuggestionCandidate> c,
                      bool allow_inline = true) {
  // What OmniboxTextToURL would give: a search for words, https for hosts.
  const bool search = input.find(u'.') == std::u16string::npos;
  GURL typed = search ? GURL("https://duckduckgo.com/?q=x")
                      : GURL("https://" + std::string(input.begin(), input.end()));
  return RankSuggestions(input, std::move(c), typed, search, allow_inline, kNow);
}

}  // namespace

TEST(OmniboxSuggestions, DisplayUrl) {
  EXPECT_EQ(u"github.com", DisplayUrl(GURL("https://www.github.com/")));
  EXPECT_EQ(u"github.com/a/b?x=1", DisplayUrl(GURL("https://github.com/a/b?x=1")));
  EXPECT_EQ(u"localhost:8080/x", DisplayUrl(GURL("http://localhost:8080/x")));
}

TEST(OmniboxSuggestions, InlineCompletesATypedSite) {
  SuggestionResult r = Rank(u"gith", {C("https://github.com/anthropics", u"Anthropic", 5, 2),
                                       C("https://example.com/", u"github mirror", 1)});
  EXPECT_EQ(u"ub.com", r.inline_completion);  // to the site, not the deep page
  ASSERT_GE(r.rows.size(), 2u);
  EXPECT_EQ(Suggestion::Kind::kWhatYouTyped, r.rows[0].kind);
  EXPECT_EQ(GURL("https://github.com/"), r.rows[0].url);
  EXPECT_EQ(u"github.com", r.rows[0].display_url);
  EXPECT_EQ(GURL("https://github.com/anthropics"), r.rows[1].url);
}

TEST(OmniboxSuggestions, NoInlineAfterDeleteOrForOneOffVisits) {
  auto c = std::vector{C("https://github.com/", u"GitHub", 5, 2)};
  EXPECT_TRUE(Rank(u"gith", c, /*allow_inline=*/false).inline_completion.empty());
  // Visited once, never typed or bookmarked: suggested, not completed.
  SuggestionResult once = Rank(u"gith", {C("https://github.com/", u"GitHub", 1)});
  EXPECT_TRUE(once.inline_completion.empty());
  ASSERT_EQ(2u, once.rows.size());
  EXPECT_EQ(Suggestion::Kind::kSearch, once.rows[0].kind);
  EXPECT_EQ(GURL("https://github.com/"), once.rows[1].url);
}

TEST(OmniboxSuggestions, SearchFirstThenMatchesByRelevance) {
  SuggestionResult r = Rank(u"rust book", {
      C("https://doc.rust-lang.org/book/", u"The Rust Programming Language", 8),
      C("https://example.com/rust", u"Rust book review", 1, 0, base::Days(90)),
      C("https://example.com/python", u"Python book", 20),  // not all terms
  });
  EXPECT_TRUE(r.inline_completion.empty());  // never for multi-word input
  ASSERT_EQ(3u, r.rows.size());
  EXPECT_EQ(Suggestion::Kind::kSearch, r.rows[0].kind);
  EXPECT_EQ(u"rust book", r.rows[0].display_url);
  EXPECT_EQ(GURL("https://doc.rust-lang.org/book/"), r.rows[1].url);
  EXPECT_EQ(GURL("https://example.com/rust"), r.rows[2].url);
}

TEST(OmniboxSuggestions, BookmarksMergeAndRankHigher) {
  SuggestionResult r = Rank(u"news", {
      C("https://a.com/news", u"A news", 3),
      C("https://b.com/news", u"B news", 3),
      C("https://b.com/news", u"B news", 0, 0, base::Days(2), /*bookmarked=*/true),
  });
  ASSERT_EQ(3u, r.rows.size());  // b.com merged into one row
  EXPECT_EQ(GURL("https://b.com/news"), r.rows[1].url);
  EXPECT_EQ(Suggestion::Kind::kBookmark, r.rows[1].kind);
}

TEST(OmniboxSuggestions, OnlyWebUrlsAndAtMostSixRows) {
  std::vector<SuggestionCandidate> many;
  for (int i = 0; i < 20; ++i)
    many.push_back(C(("https://site" + std::to_string(i) + ".com/x").c_str(), u"x", i));
  many.push_back(C("javascript:alert(1)", u"x", 99));
  many.push_back(C("file:///etc/x", u"x", 99));
  SuggestionResult r = Rank(u"x", many);
  EXPECT_EQ(kMaxSuggestions, r.rows.size());
  for (const Suggestion& s : r.rows) {
    if (s.kind != Suggestion::Kind::kSearch)
      EXPECT_TRUE(s.url.SchemeIsHTTPOrHTTPS()) << s.url;
  }
  EXPECT_TRUE(Rank(u"   ", many).rows.empty());
}

}  // namespace velocity
