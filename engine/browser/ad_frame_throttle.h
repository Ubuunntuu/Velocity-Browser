#ifndef VELOCITY_BROWSER_AD_FRAME_THROTTLE_H_
#define VELOCITY_BROWSER_AD_FRAME_THROTTLE_H_

#include "content/public/browser/navigation_throttle.h"

namespace content {
class NavigationThrottleRegistry;
}

namespace velocity {

// Ad iframes: a subframe navigation that matches EasyList is blocked and
// its frame collapsed, so the page doesn't keep an empty ad-sized hole.
// (Subresources are blocked in the page process, tracker_filter_agent.h;
// frame navigations go through the browser, so they are checked here.)
class AdFrameThrottle : public content::NavigationThrottle {
 public:
  static void MaybeAdd(content::NavigationThrottleRegistry& registry);

  explicit AdFrameThrottle(content::NavigationThrottleRegistry& registry);
  ~AdFrameThrottle() override;

  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  const char* GetNameForLogging() override;

 private:
  ThrottleCheckResult Check();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_AD_FRAME_THROTTLE_H_
