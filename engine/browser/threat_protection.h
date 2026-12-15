#ifndef VELOCITY_BROWSER_THREAT_PROTECTION_H_
#define VELOCITY_BROWSER_THREAT_PROTECTION_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/navigation_throttle.h"
#include "url/gurl.h"

namespace content {
class BrowserContext;
class NavigationThrottleRegistry;
class WebContents;
}  // namespace content
namespace network {
class SharedURLLoaderFactory;
}
namespace subresource_filter {
class IndexedRulesetMatcher;
}

// Dangerous-site protection: known phishing pages, malware hosts and
// scam/fake-download sites (public lists, see threat_protection.cc) get a
// full-page warning before they load, and downloads from them are marked
// dangerous. Lists are refreshed every 12 hours (phishing pages are
// short-lived), downloaded without cookies, and matched locally: nothing
// about the pages you visit leaves the browser.
namespace velocity {

class FilterListUpdater;

enum class ThreatKind { kPhishing, kMalware, kScam };

class ThreatProtection {
 public:
  using FactoryGetter =
      base::RepeatingCallback<scoped_refptr<network::SharedURLLoaderFactory>()>;

  ThreatProtection(const base::FilePath& user_data_dir, FactoryGetter factory);
  ~ThreatProtection();
  ThreatProtection(const ThreatProtection&) = delete;
  ThreatProtection& operator=(const ThreatProtection&) = delete;

  static ThreatProtection* Get();

  // What `url` is known for, if anything (http/https only).
  std::optional<ThreatKind> Check(const GURL& url) const;

  // Whether the protection is on for `ctx` (Settings › Privacy & security).
  static bool EnabledFor(content::BrowserContext* ctx);

  size_t rule_count() const;

 private:
  struct List;
  void OnListReady(size_t list);

  std::vector<std::unique_ptr<List>> lists_;
  base::WeakPtrFactory<ThreatProtection> weak_factory_{this};
};

const char* ThreatKindName(ThreatKind kind);  // "phishing", "malware", "scam"

// The warning page for a blocked `url` and the tab state that lets its
// "Continue anyway" button work for exactly that URL.
GURL DangerousSiteWarningURL(const GURL& url, ThreatKind kind);
// The URL this tab's warning was shown for (empty if none).
GURL PendingDangerousURL(content::WebContents* contents);
// "Continue anyway": lets `url`'s host load in this profile until restart.
void AllowDangerousSiteForSession(content::BrowserContext* ctx,
                                  const GURL& url);

// Checks main-frame and subframe navigations (and every redirect).
// Main frames get the warning page; subframes are just blocked.
class DangerousSiteThrottle : public content::NavigationThrottle {
 public:
  static void MaybeAdd(content::NavigationThrottleRegistry& registry);
  explicit DangerousSiteThrottle(content::NavigationThrottleRegistry& registry);
  ~DangerousSiteThrottle() override;

  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  const char* GetNameForLogging() override;

 private:
  ThrottleCheckResult Check();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_THREAT_PROTECTION_H_
