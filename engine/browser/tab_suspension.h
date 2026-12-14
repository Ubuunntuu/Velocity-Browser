#ifndef VELOCITY_BROWSER_TAB_SUSPENSION_H_
#define VELOCITY_BROWSER_TAB_SUSPENSION_H_

#include "base/time/time.h"

namespace content {
class WebContents;
}

// Two stages for tabs the user isn't looking at:
//  1. Frozen: the page stays in memory but runs no scripts, timers or
//     animations (saves CPU/battery); it resumes instantly when shown.
//  2. Suspended: the tab is replaced with a lightweight copy that keeps its
//     back/forward history, scroll position and title but has no running
//     page (its renderer memory is freed). It reloads when shown again.
namespace velocity {

struct TabFacts {
  bool shown = false;           // active tab, or a visible split half
  bool suspended = false;       // already suspended / never loaded
  bool audible = false;         // playing sound
  bool captured = false;        // screen/tab capture in progress
  bool loading = false;
  bool unsaved_warning = false; // page has a "leave site?" handler
  bool internal_page = false;   // velocity:// pages
  bool device_or_pip = false;   // USB/Bluetooth/HID/serial/location in use,
                                // or a picture-in-picture window
  bool frozen = false;          // already frozen
  base::TimeDelta idle;         // time since the tab was last shown
};

// When hidden tabs are frozen and suspended; zero = never. Comes from the
// performance profile (performance_profile.h).
struct TabPolicy {
  base::TimeDelta freeze_after;
  base::TimeDelta suspend_after;
};

bool ShouldSuspend(const TabFacts& tab, const TabPolicy& policy);
bool ShouldFreeze(const TabFacts& tab, const TabPolicy& policy);

// Call when `tab` stops being shown. Idle time counts from then: Chromium's
// own "last active" time is stamped when a tab is *shown*, so a tab you sat
// on for 20 minutes would look 20 minutes idle the moment you left it.
void MarkTabHidden(content::WebContents* tab);
// When the tab was last on screen (hidden time, or shown time if later).
base::TimeTicks LastSeen(content::WebContents* tab);

// Freezes a hidden tab. Chromium unfreezes it by itself when it is shown.
void FreezeTab(content::WebContents* tab);
// True while frozen (false again once the tab has been shown since).
bool IsFrozen(content::WebContents* tab);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TAB_SUSPENSION_H_
