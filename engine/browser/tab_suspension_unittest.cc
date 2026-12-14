#include "velocity/browser/tab_suspension.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {
TabFacts IdleTab(base::TimeDelta idle) {
  TabFacts t;
  t.idle = idle;
  return t;
}
constexpr TabPolicy kBalanced{base::Minutes(5), base::Minutes(30)};
}  // namespace

TEST(TabSuspension, IdleBackgroundTabIsSuspended) {
  EXPECT_TRUE(ShouldSuspend(IdleTab(base::Minutes(31)), kBalanced));
  EXPECT_FALSE(ShouldSuspend(IdleTab(base::Minutes(29)), kBalanced));
}

TEST(TabSuspension, ZeroMeansNever) {
  const TabPolicy never{};
  EXPECT_FALSE(ShouldSuspend(IdleTab(base::Days(3)), never));
  EXPECT_FALSE(ShouldFreeze(IdleTab(base::Days(3)), never));
}

TEST(TabSuspension, ProtectedTabsStay) {
  for (bool TabFacts::*flag :
       {&TabFacts::shown, &TabFacts::suspended, &TabFacts::audible,
        &TabFacts::captured, &TabFacts::loading, &TabFacts::unsaved_warning,
        &TabFacts::internal_page, &TabFacts::device_or_pip}) {
    TabFacts t = IdleTab(base::Hours(5));
    t.*flag = true;
    EXPECT_FALSE(ShouldSuspend(t, kBalanced));
    EXPECT_FALSE(ShouldFreeze(t, kBalanced));
  }
}

TEST(TabSuspension, FreezesBeforeSuspending) {
  EXPECT_FALSE(ShouldFreeze(IdleTab(base::Minutes(4)), kBalanced));
  EXPECT_TRUE(ShouldFreeze(IdleTab(base::Minutes(6)), kBalanced));
  EXPECT_FALSE(ShouldSuspend(IdleTab(base::Minutes(6)), kBalanced));
}

TEST(TabSuspension, FreezesOnceAndFrozenTabsCanStillBeSuspended) {
  TabFacts t = IdleTab(base::Hours(1));
  t.frozen = true;
  EXPECT_FALSE(ShouldFreeze(t, kBalanced));
  EXPECT_TRUE(ShouldSuspend(t, kBalanced));
}

}  // namespace velocity
