#include "velocity/browser/fingerprinting.h"

#include "components/embedder_support/user_agent_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(Fingerprinting, ClientHintsMatchChromiumExceptOsBuild) {
  blink::UserAgentMetadata stock = embedder_support::GetUserAgentMetadata();
  blink::UserAgentMetadata ours = ReduceUserAgentMetadata(stock);
  EXPECT_TRUE(ours.platform_version.empty());
  EXPECT_TRUE(ours.model.empty());
  // Everything else is what stock Chromium sends, so we blend in.
  EXPECT_FALSE(ours.brand_version_list.empty());
  EXPECT_EQ(stock.brand_version_list, ours.brand_version_list);
  EXPECT_EQ(stock.brand_full_version_list, ours.brand_full_version_list);
  EXPECT_EQ(stock.full_version, ours.full_version);
  EXPECT_EQ("Linux", ours.platform);
  EXPECT_EQ(stock.architecture, ours.architecture);
  EXPECT_EQ(stock.bitness, ours.bitness);
  EXPECT_FALSE(ours.mobile);
}

TEST(Fingerprinting, WebRtcPolicy) {
  EXPECT_EQ(blink::mojom::WebRtcIpHandlingPolicy::kDefaultPublicInterfaceOnly,
            WebRtcPolicyFor(true));
  EXPECT_EQ(blink::mojom::WebRtcIpHandlingPolicy::kDefault,
            WebRtcPolicyFor(false));
}

}  // namespace velocity
