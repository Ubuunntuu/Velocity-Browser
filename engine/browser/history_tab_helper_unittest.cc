#include "velocity/browser/history_tab_helper.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity {

TEST(HistoryUrl, HttpAndHttpsRecorded) {
  EXPECT_EQ(GURL("https://example.org/a?b#c"),
            UrlForHistory(GURL("https://example.org/a?b#c")));
  EXPECT_EQ(GURL("http://example.org/"),
            UrlForHistory(GURL("http://example.org/")));
}

TEST(HistoryUrl, NonWebSchemesNeverRecorded) {
  for (const char* url :
       {"chrome://history/", "about:blank", "file:///etc/passwd",
        "data:text/html,hi", "javascript:alert(1)",
        "blob:https://example.org/uuid", "not a url"}) {
    EXPECT_TRUE(UrlForHistory(GURL(url)).is_empty()) << url;
  }
}

TEST(HistoryUrl, CredentialsStripped) {
  EXPECT_EQ(GURL("https://example.org/private"),
            UrlForHistory(GURL("https://user:hunter2@example.org/private")));
}

}  // namespace velocity
