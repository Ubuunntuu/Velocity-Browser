#ifndef VELOCITY_BROWSER_PRIVACY_BUBBLE_H_
#define VELOCITY_BROWSER_PRIVACY_BUBBLE_H_

#include "base/functional/callback.h"
#include "url/gurl.h"

namespace content {
class BrowserContext;
}
namespace views {
class View;
}

namespace velocity {

// Drop-down from the shield button: whether trackers are blocked on the
// current site, with a switch to allow them there. `changed` runs after the
// switch flips (the window updates its icon and reloads the page).
// Returns the bubble's contents view (for BubbleToggle), or null.
views::View* ShowPrivacyBubble(views::View* anchor,
                               content::BrowserContext* context,
                               const GURL& page,
                               base::RepeatingClosure changed);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PRIVACY_BUBBLE_H_
