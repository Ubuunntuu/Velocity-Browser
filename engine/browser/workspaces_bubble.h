#ifndef VELOCITY_BROWSER_WORKSPACES_BUBBLE_H_
#define VELOCITY_BROWSER_WORKSPACES_BUBBLE_H_

#include "base/memory/weak_ptr.h"

namespace views { class View; }

namespace velocity {

class VelocityWindow;

// Drop-down from the workspace pill: every workspace of the window (click to
// switch, ✎ to rename in place, × to delete with a confirming second click)
// and "New workspace".
// Returns the bubble's contents view (for BubbleToggle), or null.
views::View* ShowWorkspacesBubble(views::View* anchor,
                          base::WeakPtr<VelocityWindow> window);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WORKSPACES_BUBBLE_H_
