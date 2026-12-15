#ifndef VELOCITY_BROWSER_PERMISSIONS_CAPTURE_INDICATOR_H_
#define VELOCITY_BROWSER_PERMISSIONS_CAPTURE_INDICATOR_H_

#include <memory>

namespace content {
class MediaStreamUI;
class WebContents;
}  // namespace content

// Camera/microphone in use: every granted capture gets a MediaStreamUI that
// counts it on its tab; the tab strip shows a red dot while the count is
// above zero (VelocityWindow::UpdateTabStrip asks IsCapturing).
namespace velocity {

std::unique_ptr<content::MediaStreamUI> CreateCaptureUI(
    content::WebContents* contents);
bool IsCapturing(content::WebContents* contents);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERMISSIONS_CAPTURE_INDICATOR_H_
