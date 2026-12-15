#include "velocity/browser/ad_frame_throttle.h"

#include <memory>

#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "velocity/browser/tracker_blocker.h"

namespace velocity {

// static
void AdFrameThrottle::MaybeAdd(content::NavigationThrottleRegistry& registry) {
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  if (!handle.IsInMainFrame() && TrackerBlocker::Get())
    registry.AddThrottle(std::make_unique<AdFrameThrottle>(registry));
}

AdFrameThrottle::AdFrameThrottle(content::NavigationThrottleRegistry& registry)
    : content::NavigationThrottle(registry) {}

AdFrameThrottle::~AdFrameThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
AdFrameThrottle::WillStartRequest() {
  return Check();
}

content::NavigationThrottle::ThrottleCheckResult
AdFrameThrottle::WillRedirectRequest() {
  return Check();
}

const char* AdFrameThrottle::GetNameForLogging() {
  return "VelocityAdFrameThrottle";
}

content::NavigationThrottle::ThrottleCheckResult AdFrameThrottle::Check() {
  content::NavigationHandle* handle = navigation_handle();
  content::RenderFrameHost* parent = handle->GetParentFrameOrOuterDocument();
  TrackerBlocker* blocker = TrackerBlocker::Get();
  if (!parent || !blocker) return PROCEED;
  const GURL top = parent->GetOutermostMainFrame()->GetLastCommittedURL();
  if (blocker->ShouldBlockAdFrame(handle->GetWebContents()->GetBrowserContext(),
                                  handle->GetURL(),
                                  parent->GetLastCommittedOrigin(), top)) {
    return BLOCK_REQUEST_AND_COLLAPSE;
  }
  return PROCEED;
}

}  // namespace velocity
