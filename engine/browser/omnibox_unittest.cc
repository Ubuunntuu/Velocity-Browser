#include "testing/gtest/include/gtest/gtest.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

TEST(Omnibox, HostGetsHttps) {
  EXPECT_EQ(OmniboxTextToURL("example.org").spec(), "https://example.org/");
}
TEST(Omnibox, ExplicitHttpKept) {
  EXPECT_EQ(OmniboxTextToURL("http://neverssl.com").spec(),
            "http://neverssl.com/");
}
TEST(Omnibox, WordsSearch) {
  EXPECT_EQ(OmniboxTextToURL("rust lang").host(), "duckduckgo.com");
}
TEST(Omnibox, FileSchemeNotDirect) {
  // Typed file:// must not be opened directly from milestone-1 omnibox.
  EXPECT_NE(OmniboxTextToURL("file:///etc/passwd").scheme(), "file");
}
TEST(Omnibox, JavascriptSchemeNotExecuted) {
  EXPECT_NE(OmniboxTextToURL("javascript:alert(1)").scheme(), "javascript");
}

}  // namespace velocity
