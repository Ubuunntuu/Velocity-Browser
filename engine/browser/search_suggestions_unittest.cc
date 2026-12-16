#include "velocity/browser/search_suggestions.h"

#include "base/json/json_reader.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {
std::vector<std::u16string> Parse(const char* json, const char16_t* q) {
  std::optional<base::Value> v = base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  return v ? ParseSearchSuggestions(*v, q) : std::vector<std::u16string>();
}
}  // namespace

TEST(SearchSuggestions, ParsesOpenSearchReply) {
  auto s = Parse(R"(["velo",["velo","velocity formula","  velocity unit ",)"
                 R"("velocity formula",5,"a\nb",""]])",
                 u"velo");
  ASSERT_EQ(2u, s.size());  // repeat of the query, duplicate, non-text,
  EXPECT_EQ(u"velocity formula", s[0]);  // multi-line and empty dropped
  EXPECT_EQ(u"velocity unit", s[1]);
}

TEST(SearchSuggestions, AtMostFourAndRejectsOtherShapes) {
  EXPECT_EQ(kMaxSearchSuggestions,
            Parse(R"(["a",["b","c","d","e","f","g"]])", u"a").size());
  EXPECT_TRUE(Parse(R"({"q":"a"})", u"a").empty());
  EXPECT_TRUE(Parse(R"(["a"])", u"a").empty());
  EXPECT_TRUE(Parse(R"(["a","b"])", u"a").empty());
  std::string long_one = R"(["a",[")" + std::string(300, 'x') + R"("]])";
  EXPECT_TRUE(Parse(long_one.c_str(), u"a").empty());
}

TEST(SearchSuggestions, OnlySearchesAreSent) {
  EXPECT_TRUE(MaySendForSuggestions(u"rust book", /*is_search=*/true));
  EXPECT_FALSE(MaySendForSuggestions(u"github.com/me", /*is_search=*/false));
  EXPECT_FALSE(MaySendForSuggestions(u"   ", true));
  EXPECT_FALSE(MaySendForSuggestions(std::u16string(200, u'x'), true));
}

}  // namespace velocity
