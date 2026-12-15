#include "velocity/renderer/fingerprint_agent.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace velocity {

TEST(FingerprintAgent, NoiseIsKeyedOnTheTopLevelSite) {
  auto site = [](const char* url) {
    return FingerprintSiteFor(url::Origin::Create(GURL(url)));
  };
  // Subdomains of a site share its noise; other sites don't.
  EXPECT_EQ("example.com", site("https://www.example.com/a"));
  EXPECT_EQ("example.com", site("https://shop.example.com/"));
  EXPECT_EQ("example.co.uk", site("https://a.example.co.uk/"));
  // Separate github.io users are separate sites.
  EXPECT_NE(site("https://alice.github.io/"), site("https://bob.github.io/"));
  EXPECT_EQ("localhost", site("http://localhost:8080/"));
  EXPECT_EQ("127.0.0.1", site("http://127.0.0.1/"));
  EXPECT_EQ("", FingerprintSiteFor(url::Origin()));  // opaque
}

}  // namespace velocity
