#include "velocity/browser/https_only_policy.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(HttpsOnlyPolicy, UpgradesPlainHttp) {
  EXPECT_EQ(HttpsOnlyAction::kUpgrade,
            DecideHttpsOnly(GURL("http://example.com/a?b#c")));
  EXPECT_EQ(GURL("https://example.com/a?b#c"),
            HttpsVersion(GURL("http://example.com/a?b#c")));
  EXPECT_EQ(GURL("https://example.com/"),
            HttpsVersion(GURL("http://example.com:80/")));
  EXPECT_EQ(HttpsOnlyAction::kUpgrade,
            DecideHttpsOnly(GURL("http://example.com:80/")));
}

TEST(HttpsOnlyPolicy, LeavesOtherSchemesAlone) {
  for (const char* spec :
       {"https://example.com/", "file:///tmp/x.html", "about:blank",
        "data:text/html,hi", "chrome://settings/", "velocity://history/"}) {
    EXPECT_EQ(HttpsOnlyAction::kAllow, DecideHttpsOnly(GURL(spec))) << spec;
  }
}

TEST(HttpsOnlyPolicy, ExemptsLocalAndDevHosts) {
  for (const char* spec :
       {"http://localhost:3000/", "http://app.localhost/", "http://127.0.0.1/",
        "http://[::1]:8080/", "http://192.168.1.1/", "http://10.0.0.5/",
        "http://169.254.1.1/", "http://router/", "http://printer.local/",
        "http://nas.lan/", "http://box.home.arpa/", "http://svc.internal/",
        "http://site.test/"}) {
    EXPECT_EQ(HttpsOnlyAction::kAllow, DecideHttpsOnly(GURL(spec))) << spec;
  }
}

TEST(HttpsOnlyPolicy, PublicHostsAreNotExempt) {
  for (const char* spec : {"http://8.8.8.8/", "http://example.local.com/",
                           "http://testing.org/", "http://example.com./"}) {
    EXPECT_FALSE(IsHttpsOnlyExempt(GURL(spec))) << spec;
  }
}

TEST(HttpsOnlyPolicy, ContinueAllowsTheWholeSite) {
  EXPECT_EQ("neverssl.com", HttpsOnlyAllowKey(GURL("http://neverssl.com/")));
  EXPECT_EQ("neverssl.com",
            HttpsOnlyAllowKey(GURL("http://abc.neverssl.com/online")));
  EXPECT_EQ("example.co.uk", HttpsOnlyAllowKey(GURL("http://a.example.co.uk/")));
  // Separate github.io users stay separate.
  EXPECT_NE(HttpsOnlyAllowKey(GURL("http://alice.github.io/")),
            HttpsOnlyAllowKey(GURL("http://bob.github.io/")));
  EXPECT_EQ("8.8.8.8", HttpsOnlyAllowKey(GURL("http://8.8.8.8/")));
}

TEST(HttpsOnlyPolicy, CustomPortsWarnInsteadOfGuessing) {
  EXPECT_EQ(HttpsOnlyAction::kWarn,
            DecideHttpsOnly(GURL("http://example.com:8080/")));
  EXPECT_EQ(HttpsOnlyAction::kAllow,  // local dev servers stay untouched
            DecideHttpsOnly(GURL("http://localhost:8080/")));
}

}  // namespace velocity
