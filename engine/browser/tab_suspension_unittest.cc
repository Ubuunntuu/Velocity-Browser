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
        &TabFacts::internal_page}) {
    TabFacts t = IdleTab(base::Hours(5));
    t.*flag = true;
    EXPECT_FALSE(ShouldSuspend(t, after));
  }
}

}  // namespace velocity
