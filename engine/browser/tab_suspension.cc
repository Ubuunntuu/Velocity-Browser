#include "velocity/browser/tab_suspension.h"

namespace velocity {

bool ShouldSuspend(const TabFacts& tab, base::TimeDelta after) {
  if (after.is_zero()) return false;  // "Never"
  // Anything the user is looking at or listening to, anything that would
  // lose work or interrupt something live, is left alone.
  if (tab.shown || tab.suspended || tab.audible || tab.captured ||
      tab.loading || tab.unsaved_warning || tab.internal_page) {
    return false;
  }
  return tab.idle >= after;
}

}  // namespace velocity
