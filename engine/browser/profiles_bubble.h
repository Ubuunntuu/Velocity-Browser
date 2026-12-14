#ifndef VELOCITY_BROWSER_PROFILES_BUBBLE_H_
#define VELOCITY_BROWSER_PROFILES_BUBBLE_H_

#include "base/functional/callback.h"

namespace content { class BrowserContext; }
namespace views { class View; }

namespace velocity {

// Drop-down from the toolbar avatar: every profile (click to switch: opens
// or focuses its window), "Add profile" and "Manage profiles".
// Returns the bubble's contents view (for BubbleToggle), or null.
views::View* ShowProfilesBubble(views::View* anchor,
                        content::BrowserContext* current,
                        base::RepeatingClosure open_manage_page);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PROFILES_BUBBLE_H_
