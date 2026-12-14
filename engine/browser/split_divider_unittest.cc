#include "velocity/browser/split_divider.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(SplitScreen, RatioStaysUsable) {
  EXPECT_FLOAT_EQ(0.5f, ClampSplitRatio(0.5f));
  EXPECT_FLOAT_EQ(0.2f, ClampSplitRatio(0.01f));   // dragged to the edge
  EXPECT_FLOAT_EQ(0.8f, ClampSplitRatio(0.99f));
  EXPECT_FLOAT_EQ(0.2f, ClampSplitRatio(-3.0f));   // dragged off-window
}

}  // namespace velocity
