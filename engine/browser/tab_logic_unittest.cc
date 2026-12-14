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

// Three 100 px tabs at x = 0, 100, 200 in a 34 px tall strip.
std::vector<TabSpan> Tabs() {
  return {{0, 100}, {100, 100}, {200, 100}};
}

TEST(TabDrop, MiddleOfAnotherTabSplits) {
  DropTarget t = ComputeDrop(250, 10, 34, Tabs(), /*dragged=*/0);
  EXPECT_EQ(DropAction::kSplit, t.action);
  EXPECT_EQ(2u, t.index);
  EXPECT_EQ(DropAction::kNone, ComputeDrop(50, 10, 34, Tabs(), 0).action);
}

TEST(TabDrop, EdgesAndEmptySpaceMove) {
  DropTarget right_edge = ComputeDrop(290, 10, 34, Tabs(), 0);  // after tab 2
  EXPECT_EQ(DropAction::kMove, right_edge.action);
  EXPECT_EQ(2u, right_edge.index);
  DropTarget left_edge = ComputeDrop(105, 10, 34, Tabs(), 2);  // before tab 1
  EXPECT_EQ(DropAction::kMove, left_edge.action);
  EXPECT_EQ(1u, left_edge.index);
  DropTarget past_end = ComputeDrop(400, 10, 34, Tabs(), 0);
  EXPECT_EQ(DropAction::kMove, past_end.action);
  EXPECT_EQ(2u, past_end.index);
  // Dropping right next to itself changes nothing.
  EXPECT_EQ(DropAction::kNone, ComputeDrop(105, 10, 34, Tabs(), 0).action);
}

TEST(TabDrop, FarFromStripDetaches) {
  EXPECT_EQ(DropAction::kDetach, ComputeDrop(150, 200, 34, Tabs(), 1).action);
  EXPECT_EQ(DropAction::kDetach, ComputeDrop(150, -60, 34, Tabs(), 1).action);
  EXPECT_NE(DropAction::kDetach, ComputeDrop(150, 60, 34, Tabs(), 1).action);
}

}  // namespace velocity
