#include "velocity/browser/new_tab_page.h"

#include <set>
#include <string>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "velocity/browser/webui/new_tab_resources.h"

namespace velocity {

TEST(NewTabPage, RecognisesItsUrls) {
  EXPECT_TRUE(IsNewTabPageURL(GURL("velocity://newtab/")));
  EXPECT_TRUE(IsNewTabPageURL(GURL("chrome://newtab/#customize")));
  EXPECT_FALSE(IsNewTabPageURL(GURL("https://newtab/")));
  EXPECT_FALSE(IsNewTabPageURL(GURL("velocity://settings/")));
  EXPECT_FALSE(IsNewTabPageURL(GURL()));
}

TEST(NewTabPage, BackgroundIdsAreAllowListed) {
  for (const char* ok : {"default", "image", "color:0", "color:7",
                         "gradient:0", "gradient:5"}) {
    EXPECT_TRUE(IsValidNtpBackground(ok)) << ok;
  }
  for (const char* bad : {"", "color:8", "color:-1", "color:01", "color:+1",
                          "color: 1", "gradient:6", "gradient:", "url(x)",
                          "image ", "color:99999999999"}) {
    EXPECT_FALSE(IsValidNtpBackground(bad)) << bad;
  }
}

TEST(NewTabPage, SniffsImagesFromTheirBytes) {
  const std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A,
                                    0x0A, 0, 0};
  const std::vector<uint8_t> jpg = {0xFF, 0xD8, 0xFF, 0xE0};
  const std::vector<uint8_t> webp = {'R', 'I', 'F', 'F', 1,   2,  3,
                                     4,   'W', 'E', 'B', 'P', 'V'};
  const std::vector<uint8_t> gif = {'G', 'I', 'F', '8', '9', 'a', 1};
  EXPECT_EQ("png", SniffImageType(png));
  EXPECT_EQ("jpg", SniffImageType(jpg));
  EXPECT_EQ("webp", SniffImageType(webp));
  EXPECT_EQ("gif", SniffImageType(gif));
  // SVG (script-capable), HTML, truncated and empty input are refused.
  const std::string svg = "<svg xmlns='http://www.w3.org/2000/svg'/>";
  const std::string html = "<!doctype html><script>alert(1)</script>";
  EXPECT_EQ("", SniffImageType(base::as_byte_span(svg)));
  EXPECT_EQ("", SniffImageType(base::as_byte_span(html)));
  EXPECT_EQ("", SniffImageType(base::span(png).first(4u)));
  EXPECT_EQ("", SniffImageType({}));
  const std::vector<uint8_t> riff_not_webp = {'R', 'I', 'F', 'F', 0, 0, 0,
                                              0,   'A', 'V', 'I', ' '};
  EXPECT_EQ("", SniffImageType(riff_not_webp));
}

TEST(NewTabPage, ShortcutsAreWebAddressesOnly) {
  auto s = MakeShortcut("", "example.com/docs");
  ASSERT_TRUE(s);
  EXPECT_EQ(GURL("https://example.com/docs"), s->url);
  EXPECT_EQ("example.com", s->title);
  s = MakeShortcut("  News  ", "http://www.bbc.co.uk/");
  ASSERT_TRUE(s);
  EXPECT_EQ("News", s->title);
  EXPECT_EQ("bbc.co.uk", MakeShortcut("", "https://www.bbc.co.uk")->title);
  EXPECT_EQ(GURL("https://localhost:3000/"),
            MakeShortcut("", "localhost:3000")->url);
  EXPECT_EQ(GURL("https://example.com:8080/x"),
            MakeShortcut("", "example.com:8080/x")->url);
  for (const char* bad :
       {"", "   ", "javascript:alert(1)", "file:///etc/passwd",
        "chrome://settings", "velocity://settings", "data:text/html,x",
        "https://user:pass@example.com/", "two words", "https://",
        "mailto:a@b.c", "javascript://x", "about:blank"}) {
    EXPECT_FALSE(MakeShortcut("x", bad)) << bad;
  }
}

TEST(NewTabPage, ShortcutTitlesAreCappedAndSingleLine) {
  auto s = MakeShortcut(std::string(200, 'a') + "\nb", "example.com");
  ASSERT_TRUE(s);
  EXPECT_EQ(std::string(kMaxNtpTitleChars, 'a'), s->title);
  s = MakeShortcut("a\tb\nc", "example.com");
  EXPECT_EQ("a b c", s->title);
  // A cut inside a surrogate pair drops the half character.
  std::string emoji;
  for (size_t i = 0; i < kMaxNtpTitleChars; ++i) emoji += "\xF0\x9F\x98\x80";
  s = MakeShortcut(emoji, "example.com");
  ASSERT_TRUE(s);
  EXPECT_EQ(kMaxNtpTitleChars / 2 * 4, s->title.size());
}

TEST(NewTabPage, MostVisitedSkipsHiddenDuplicatesAndOtherSchemes) {
  std::vector<NtpShortcut> c = {
      {"A", GURL("https://a.com/")},   {"", GURL("https://www.b.com/")},
      {"A again", GURL("https://a.com/")},
      {"File", GURL("file:///home/x")}, {"Hidden", GURL("https://h.com/")},
      {"C", GURL("http://c.com/")},    {"D", GURL("https://d.com/")}};
  std::vector<NtpShortcut> out =
      PickMostVisited(c, {"https://h.com/"}, /*max=*/3);
  ASSERT_EQ(3u, out.size());
  EXPECT_EQ("A", out[0].title);
  EXPECT_EQ("b.com", out[1].title);  // untitled: host without www.
  EXPECT_EQ("C", out[2].title);
}

}  // namespace velocity

namespace velocity {

TEST(NewTabPage, BuiltInBackgroundsMatchThePageScript) {
  // The first-frame stylesheet must draw exactly what the script will.
  for (int i = 0; i < kNtpColorCount; ++i) {
    const std::string id = "color:" + base::NumberToString(i);
    const std::string_view css = NtpBackgroundCss(id);
    ASSERT_FALSE(css.empty()) << id;
    EXPECT_NE(std::string_view(kNewTabJs).find("'" + std::string(css) + "'"),
              std::string_view::npos)
        << id;
  }
  for (int i = 0; i < kNtpGradientCount; ++i) {
    const std::string id = "gradient:" + base::NumberToString(i);
    const std::string_view css = NtpBackgroundCss(id);
    ASSERT_FALSE(css.empty()) << id;
    EXPECT_NE(std::string_view(kNewTabJs).find("'" + std::string(css) + "'"),
              std::string_view::npos)
        << id;
  }
  EXPECT_TRUE(NtpBackgroundCss("default").empty());
  EXPECT_TRUE(NtpBackgroundCss("gradient:6").empty());
  EXPECT_TRUE(NtpBackgroundCss("color:-1").empty());
}

TEST(NewTabPage, InitialCssHasTheSavedBackground) {
  EXPECT_EQ("#bg{background:linear-gradient(135deg, #1c1e22, #3d4148)}",
            NtpInitialCss("gradient:5", false, 0, 0));
  EXPECT_EQ("", NtpInitialCss("default", false, 0, 0));
  EXPECT_EQ("", NtpInitialCss("image", /*has_image=*/false, 3, 40));
  const std::string img = NtpInitialCss("image", true, 3, 40);
  EXPECT_NE(img.find("background.png?v=3"), std::string::npos);
  EXPECT_NE(img.find("#dim-overlay{opacity:0.4}"), std::string::npos);
  // Nothing from outside the allow-list reaches the stylesheet.
  EXPECT_EQ("", NtpInitialCss("gradient:5}body{x", false, 0, 0));
}

}  // namespace velocity

namespace velocity {

TEST(NewTabPage, BaseColorIsTheBackgroundsAverage) {
  // Steel: #1c1e22 and #3d4148.
  EXPECT_EQ(SkColorSetRGB(0x2c, 0x2f, 0x35), NtpBaseColor("gradient:5"));
  EXPECT_EQ(SkColorSetRGB(0x0d, 0x26, 0x30), NtpBaseColor("color:5"));
  const SkColor base = NtpBaseColor("default");
  EXPECT_EQ(base, NtpBaseColor("image"));
  EXPECT_EQ(base, NtpBaseColor("gradient:9"));
  EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(base));
}

}  // namespace velocity
