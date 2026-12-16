#ifndef VELOCITY_BROWSER_HTTPS_ONLY_THROTTLE_H_
#define VELOCITY_BROWSER_HTTPS_ONLY_THROTTLE_H_

#include "base/time/time.h"
#include "base/timer/timer.h"
#include "content/public/browser/navigation_throttle.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {
class BrowserContext;
class NavigationThrottleRegistry;
}  // namespace content

namespace velocity {

// HTTPS-only mode (Settings › Privacy, on by default). For top-level
// navigations to plain http:
//  - upgradable sites load as https:// instead;
//  - if the https version fails (no https, bad certificate, redirect back
//    to http), or the URL can't be upgraded (custom port, form POST), the
//    velocity://not-secure warning is shown and nothing is sent over http
//    until the user chooses "Continue to site".
// That choice covers the whole site and lasts for the profile's session
// (forgotten on restart). Like Chrome, an upgraded attempt that hasn't
// answered within kHttpsFallbackDelay counts as failed (sites that silently
// drop https connections would otherwise hang until the network timeout).
class HttpsOnlyThrottle : public content::NavigationThrottle {
 public:
  static void MaybeAdd(content::NavigationThrottleRegistry& registry);

  explicit HttpsOnlyThrottle(content::NavigationThrottleRegistry& registry);
  ~HttpsOnlyThrottle() override;

  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  ThrottleCheckResult WillFailRequest() override;
  ThrottleCheckResult WillProcessResponse() override;
  const char* GetNameForLogging() override;

 private:
  ThrottleCheckResult Check();
  void OnFallbackTimeout();

  base::OneShotTimer fallback_timer_;  // stops with the navigation
};

inline constexpr base::TimeDelta kHttpsFallbackDelay = base::Seconds(3);

// "Continue to site" on the warning page: allow plain http for `url`'s
// site (HttpsOnlyAllowKey) in `ctx` until the browser restarts.
void AllowHttpForSession(content::BrowserContext* ctx, const GURL& url);
bool IsHttpAllowed(content::BrowserContext* ctx, const GURL& url);

// velocity://not-secure/?url=<http url>&reason=failed|port|post
GURL NotSecureWarningURL(const GURL& http_url, const char* reason);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_HTTPS_ONLY_THROTTLE_H_
