#ifndef VELOCITY_BROWSER_DOWNLOADS_BUBBLE_H_
#define VELOCITY_BROWSER_DOWNLOADS_BUBBLE_H_

#include "base/functional/callback.h"

namespace content { class DownloadManager; }
namespace views { class View; }

namespace velocity {

// Small drop-down under the toolbar's download button: the most recent
// downloads (name + "8.9 MB • Done" style status), Keep/Discard for file
// types that can run code, and a "Full download history" link.
//
// Returns the bubble's contents view (for BubbleToggle).
views::View* ShowDownloadsBubble(views::View* anchor,
                                 content::DownloadManager* manager,
                                 base::RepeatingClosure open_full_history);

// Re-reads the downloads into an open bubble (throttled; safe to call on
// every download update). No-op if the bubble is closed.
void RefreshDownloadsBubble(views::View* bubble_contents);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_DOWNLOADS_BUBBLE_H_
