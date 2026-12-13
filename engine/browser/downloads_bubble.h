#ifndef VELOCITY_BROWSER_DOWNLOADS_BUBBLE_H_
#define VELOCITY_BROWSER_DOWNLOADS_BUBBLE_H_

#include "base/functional/callback.h"

namespace content { class DownloadManager; }
namespace views {
class View;
class ViewTracker;
}  // namespace views

namespace velocity {

// Small drop-down under the toolbar's download button: the most recent
// downloads (name + "8.9 MB • Done" style status), Keep/Discard for file
// types that can run code, and a "Full download history" link.
//
// `tracker` follows the bubble's contents view; it resets itself when the
// bubble closes, so it doubles as "is the bubble open?".
void ShowDownloadsBubble(views::View* anchor,
                         content::DownloadManager* manager,
                         base::RepeatingClosure open_full_history,
                         views::ViewTracker* tracker);

// Re-reads the downloads into an open bubble (throttled; safe to call on
// every download update). No-op if the bubble is closed.
void RefreshDownloadsBubble(views::ViewTracker* tracker);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_DOWNLOADS_BUBBLE_H_
