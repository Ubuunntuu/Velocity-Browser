#ifndef VELOCITY_BROWSER_CRASHED_PAGE_H_
#define VELOCITY_BROWSER_CRASHED_PAGE_H_

#include <memory>
#include <string>

#include "base/functional/callback_forward.h"
#include "base/process/kill.h"

namespace views {
class View;
}

// What a tab shows after its page process died (crash, out of memory,
// killed): a message and a Reload button, instead of the last picture of
// the page that no longer responds. Installed into the views::WebView as
// its crashed overlay (VelocityWindow::UpdateCrashedOverlays).
namespace velocity {

// The one-line explanation for `status` (pure, unit-tested).
std::u16string CrashedPageReason(base::TerminationStatus status);

std::unique_ptr<views::View> MakeCrashedPage(base::TerminationStatus status,
                                             base::RepeatingClosure reload);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_CRASHED_PAGE_H_
