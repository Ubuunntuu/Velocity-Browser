#ifndef VELOCITY_BROWSER_TAB_SUSPENSION_H_
#define VELOCITY_BROWSER_TAB_SUSPENSION_H_

#include "base/time/time.h"

// Suspending a tab = replacing it with a lightweight copy that keeps its
// back/forward history, scroll position and title but has no running page
// (its renderer memory is freed). It reloads when shown again.
namespace velocity {

struct TabFacts {
  bool shown = false;           // active tab, or a visible split half
  bool suspended = false;       // already suspended / never loaded
  bool audible = false;         // playing sound
  bool captured = false;        // screen/tab capture in progress
  bool loading = false;
  bool unsaved_warning = false; // page has a "leave site?" handler
  bool internal_page = false;   // velocity:// pages
  base::TimeDelta idle;         // time since the tab was last shown
};

// `after` = the user's setting; zero means never suspend.
bool ShouldSuspend(const TabFacts& tab, base::TimeDelta after);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TAB_SUSPENSION_H_
