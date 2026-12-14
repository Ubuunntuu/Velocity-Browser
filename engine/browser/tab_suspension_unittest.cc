#include "velocity/browser/tab_suspension.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {
TabFacts IdleTab(base::TimeDelta idle) {
  TabFacts t;
  t.idle = idle;
  return t;
}
}  // namespace

TEST(TabSuspension, IdleBackgroundTabIsSuspended) {
  EXPECT_TRUE(ShouldSuspend(IdleTab(base::Minutes(31)), base::Minutes(30)));
  EXPECT_FALSE(ShouldSuspend(IdleTab(base::Minutes(29)), base::Minutes(30)));
}

TEST(TabSuspension, NeverMeansNever) {
  EXPECT_FALSE(ShouldSuspend(IdleTab(base::Days(3)), base::TimeDelta()));
}

TEST(TabSuspension, ProtectedTabsStay) {
  const base::TimeDelta after = base::Minutes(10);
  for (bool TabFacts::*flag :
       {&TabFacts::shown, &TabFacts::suspended, &TabFacts::audible,
        &TabFacts::captured, &TabFacts::loading, &TabFacts::unsaved_warning,
        &TabFacts::internal_page, &TabFacts::device_or_pip}) {
    TabFacts t = IdleTab(base::Hours(5));
    t.*flag = true;
    EXPECT_FALSE(ShouldSuspend(t, after));
    EXPECT_FALSE(ShouldFreeze(t, after));
  }
}

TEST(TabSuspension, FreezesBeforeSuspending) {
  const base::TimeDelta after = base::Minutes(30);
  EXPECT_EQ(base::Minutes(5), FreezeAfter(after));
  EXPECT_EQ(base::Seconds(5), FreezeAfter(base::Seconds(15)));  // test mode
  EXPECT_FALSE(ShouldFreeze(IdleTab(base::Minutes(4)), after));
  EXPECT_TRUE(ShouldFreeze(IdleTab(base::Minutes(6)), after));
  EXPECT_FALSE(ShouldSuspend(IdleTab(base::Minutes(6)), after));
}

TEST(TabSuspension, FreezeOnceAndNeverWhenDisabled) {
  TabFacts t = IdleTab(base::Hours(1));
  EXPECT_FALSE(ShouldFreeze(t, base::TimeDelta()));  // "Never"
  t.frozen = true;
  EXPECT_FALSE(ShouldFreeze(t, base::Minutes(30)));
  EXPECT_TRUE(ShouldSuspend(t, base::Minutes(30)));  // frozen can still go
}

}  // namespace velocity
