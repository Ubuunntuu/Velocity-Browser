#include "velocity/browser/tab_logic.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(TabLogic, CloseActiveTakesRightNeighbour) {
  EXPECT_EQ(1u, ActiveIndexAfterClose(/*closed=*/1, /*active=*/1, /*count=*/4));
}

TEST(TabLogic, CloseActiveLastTakesLeftNeighbour) {
  EXPECT_EQ(2u, ActiveIndexAfterClose(3, 3, 4));
}

TEST(TabLogic, CloseOtherTabKeepsActiveTab) {
  EXPECT_EQ(1u, ActiveIndexAfterClose(0, 2, 4));  // left of active: shifts
  EXPECT_EQ(2u, ActiveIndexAfterClose(3, 2, 4));  // right of active: same
}

TEST(TabLogic, CycleWraps) {
  EXPECT_EQ(0u, CycleTabIndex(2, 3, +1));
  EXPECT_EQ(2u, CycleTabIndex(0, 3, -1));
  EXPECT_EQ(1u, CycleTabIndex(0, 3, +1));
}

TEST(TabLogic, NumberKeys) {
  EXPECT_EQ(0u, TabIndexForNumberKey(1, 3));
  EXPECT_EQ(std::nullopt, TabIndexForNumberKey(5, 3));
  EXPECT_EQ(2u, TabIndexForNumberKey(9, 3));  // Ctrl+9 = last tab
  EXPECT_EQ(std::nullopt, TabIndexForNumberKey(1, 0));
}

}  // namespace velocity
