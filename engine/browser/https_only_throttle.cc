#include "velocity/browser/https_only_throttle.h"

#include <memory>
#include <set>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "base/task/single_thread_task_runner.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "third_party/blink/public/mojom/loader/referrer.mojom.h"
#include "base/strings/escape.h"
#include "net/base/net_errors.h"
#include "velocity/browser/https_only_policy.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"

namespace velocity {

namespace {

const char kAllowlistKey[] = "velocity_https_only_allowlist";
const char kPendingKey[] = "velocity_https_only_pending";

struct Allowlist : base::SupportsUserData::Data {
  std::set<std::string> sites;
};

// The https URL we substituted for an http one in this tab, so a failure
// of that attempt shows the warning instead of an error page.
struct Pending : base::SupportsUserData::Data {
  GURL https_url;
  GURL http_url;
};

Pending* GetPending(content::WebContents* wc) {
  return static_cast<Pending*>(wc->GetUserData(kPendingKey));
}

// Navigating from inside a throttle isn't allowed: do it right after.
void LoadSoon(content::WebContents* wc,
              const GURL& url,
              ui::PageTransition transition,
              const content::Referrer& referrer) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<content::WebContents> wc, GURL url,
             ui::PageTransition transition, content::Referrer referrer) {
            if (!wc) return;
            content::NavigationController::LoadURLParams params(url);
            params.transition_type = transition;
            params.referrer = referrer;
            wc->GetController().LoadURLWithParams(params);
          },
          wc->GetWeakPtr(), url, transition, referrer));
}

}  // namespace

void AllowHttpForSession(content::BrowserContext* ctx, const GURL& url) {
  auto* list = static_cast<Allowlist*>(ctx->GetUserData(kAllowlistKey));
  if (!list) {
    auto owned = std::make_unique<Allowlist>();
    list = owned.get();
    ctx->SetUserData(kAllowlistKey, std::move(owned));
  }
  list->sites.insert(HttpsOnlyAllowKey(url));
}

bool IsHttpAllowed(content::BrowserContext* ctx, const GURL& url) {
  auto* list = static_cast<Allowlist*>(ctx->GetUserData(kAllowlistKey));
  return list && list->sites.contains(HttpsOnlyAllowKey(url));
}

GURL NotSecureWarningURL(const GURL& http_url, const char* reason) {
  return GURL("chrome://velocity-not-secure/?reason=" + std::string(reason) +
              "&url=" +
              base::EscapeQueryParamValue(http_url.spec(), /*use_plus=*/false));
}

// static
void HttpsOnlyThrottle::MaybeAdd(content::NavigationThrottleRegistry& registry) {
  if (registry.GetNavigationHandle().IsInPrimaryMainFrame())
    registry.AddThrottle(std::make_unique<HttpsOnlyThrottle>(registry));
}

HttpsOnlyThrottle::HttpsOnlyThrottle(
    content::NavigationThrottleRegistry& registry)
    : content::NavigationThrottle(registry) {}

HttpsOnlyThrottle::~HttpsOnlyThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult HttpsOnlyThrottle::Check() {
  content::NavigationHandle* nav = navigation_handle();
  content::WebContents* wc = nav->GetWebContents();
  auto* ctx = static_cast<VelocityBrowserContext*>(wc->GetBrowserContext());
  PrefService* prefs = ctx->prefs();
  if (!prefs || !prefs->GetBoolean(prefs::kHttpsOnly)) return PROCEED;

  const GURL& url = nav->GetURL();
  HttpsOnlyAction action = DecideHttpsOnly(url);
  if (action == HttpsOnlyAction::kAllow) return PROCEED;
  if (IsHttpAllowed(ctx, url)) return PROCEED;

  const char* reason = action == HttpsOnlyAction::kWarn ? "port" : nullptr;
  if (!reason && nav->IsPost()) reason = "post";  // can't resend the form
  if (!reason) {
    // We already tried https for this page and it led back to http (a
    // server redirect downgrade): don't loop.
    Pending* pending = GetPending(wc);
    if (pending && (pending->http_url == url ||
                    pending->https_url == HttpsVersion(url))) {
      reason = "failed";
    }
  }
  if (reason) {
    SecurityLog::Record(ctx, SecurityEvent::kHttpsWarning, url, reason);
    wc->RemoveUserData(kPendingKey);
    LoadSoon(wc, NotSecureWarningURL(url, reason),
             ui::PAGE_TRANSITION_AUTO_TOPLEVEL, content::Referrer());
    return CANCEL_AND_IGNORE;
  }
  auto pending = std::make_unique<Pending>();
  pending->http_url = url;
  pending->https_url = HttpsVersion(url);
  const GURL https = pending->https_url;
  wc->SetUserData(kPendingKey, std::move(pending));
  LoadSoon(wc, https, nav->GetPageTransition(),
           content::Referrer(nav->GetReferrer()));
  return CANCEL_AND_IGNORE;
}

content::NavigationThrottle::ThrottleCheckResult
HttpsOnlyThrottle::WillStartRequest() {
  ThrottleCheckResult result = Check();
  // Our https attempt: give it kHttpsFallbackDelay to answer.
  Pending* pending = GetPending(navigation_handle()->GetWebContents());
  if (result.action() == PROCEED && pending &&
      navigation_handle()->GetURL() == pending->https_url) {
    fallback_timer_.Start(FROM_HERE, kHttpsFallbackDelay, this,
                          &HttpsOnlyThrottle::OnFallbackTimeout);
  }
  return result;
}

void HttpsOnlyThrottle::OnFallbackTimeout() {
  content::WebContents* wc = navigation_handle()->GetWebContents();
  Pending* pending = GetPending(wc);
  if (!pending) return;
  const GURL http_url = pending->http_url;
  wc->RemoveUserData(kPendingKey);
  SecurityLog::Record(wc->GetBrowserContext(), SecurityEvent::kHttpsWarning,
                      http_url, "timeout");
  // Starting the warning page's navigation cancels the hanging one.
  LoadSoon(wc, NotSecureWarningURL(http_url, "failed"),
           ui::PAGE_TRANSITION_AUTO_TOPLEVEL, content::Referrer());
}

content::NavigationThrottle::ThrottleCheckResult
HttpsOnlyThrottle::WillRedirectRequest() {
  return Check();
}

content::NavigationThrottle::ThrottleCheckResult
HttpsOnlyThrottle::WillFailRequest() {
  fallback_timer_.Stop();
  content::NavigationHandle* nav = navigation_handle();
  content::WebContents* wc = nav->GetWebContents();
  Pending* pending = GetPending(wc);
  if (!pending || nav->GetRedirectChain().empty() ||
      nav->GetRedirectChain().front() != pending->https_url) {
    return PROCEED;  // not our upgrade: the normal error page
  }
  const GURL http_url = pending->http_url;
  wc->RemoveUserData(kPendingKey);
  SecurityLog::Record(wc->GetBrowserContext(), SecurityEvent::kHttpsWarning,
                      http_url, "failed");
  LoadSoon(wc, NotSecureWarningURL(http_url, "failed"),
           ui::PAGE_TRANSITION_AUTO_TOPLEVEL, content::Referrer());
  return CANCEL_AND_IGNORE;
}

content::NavigationThrottle::ThrottleCheckResult
HttpsOnlyThrottle::WillProcessResponse() {
  // The upgraded page answered over https: done with it.
  fallback_timer_.Stop();
  content::WebContents* wc = navigation_handle()->GetWebContents();
  if (Pending* pending = GetPending(wc);
      pending && !navigation_handle()->GetRedirectChain().empty() &&
      navigation_handle()->GetRedirectChain().front() == pending->https_url) {
    wc->RemoveUserData(kPendingKey);
  }
  return PROCEED;
}

const char* HttpsOnlyThrottle::GetNameForLogging() {
  return "VelocityHttpsOnlyThrottle";
}

}  // namespace velocity
