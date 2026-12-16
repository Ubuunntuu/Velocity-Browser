#include "velocity/browser/history_tab_helper.h"

#include <cstdint>

#include "base/time/time.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "net/http/http_response_headers.h"
#include "third_party/blink/public/mojom/loader/referrer.mojom.h"
#include "velocity/browser/velocity_browser_context.h"

namespace velocity {

GURL UrlForHistory(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) return GURL();
  if (!url.has_username() && !url.has_password()) return url;
  GURL::Replacements strip;
  strip.ClearUsername();
  strip.ClearPassword();
  return url.ReplaceComponents(strip);
}

HistoryTabHelper::HistoryTabHelper(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<HistoryTabHelper>(*contents) {}

HistoryTabHelper::~HistoryTabHelper() = default;

history::HistoryService* HistoryTabHelper::service() {
  // Every BrowserContext in VELOCITY is a VelocityBrowserContext.
  return static_cast<VelocityBrowserContext*>(
             web_contents()->GetBrowserContext())
      ->history_service();
}

void HistoryTabHelper::DidFinishNavigation(content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted() ||
      handle->IsErrorPage()) {
    return;
  }
  history::HistoryService* svc = service();
  if (!svc) return;  // off the record
  GURL url = UrlForHistory(handle->GetURL());
  if (url.is_empty()) return;

  content::NavigationEntry* entry =
      web_contents()->GetController().GetLastCommittedEntry();
  const net::HttpResponseHeaders* headers = handle->GetResponseHeaders();
  const int status = headers ? headers->response_code() : 0;
  const bool is_404 = status == 404;
  // Error pages (4xx/5xx) are recorded hidden, so the address bar never
  // suggests a URL that has never loaded successfully (the history
  // database requires this for 404s).
  const bool hidden = status >= 400 && status < 600;

  history::RedirectList redirects;
  for (const GURL& hop : handle->GetRedirectChain()) {
    GURL clean = UrlForHistory(hop);
    if (!clean.is_empty()) redirects.push_back(clean);
  }

  const GURL referrer = UrlForHistory(handle->GetReferrer().url);
  const ui::PageTransition transition = handle->GetPageTransition();

  // Visited-link partition key (link, top-level site, frame origin): the
  // page the link was clicked on, and the origin of the frame that started
  // the navigation. Without these the visit can't color a link, because
  // a link is only shown as visited on the site it was visited from.
  std::optional<GURL> top_level_url;
  if (GURL prev = UrlForHistory(handle->GetPreviousPrimaryMainFrameURL());
      prev.is_valid()) {
    top_level_url = prev;
  } else if (ui::PageTransitionCoreTypeIs(transition,
                                          ui::PAGE_TRANSITION_LINK) &&
             web_contents()->HasLiveOriginalOpenerChain()) {
    // A link that opened a new tab: the page it was clicked on.
    GURL root = UrlForHistory(web_contents()
                                  ->GetFirstWebContentsInLiveOriginalOpenerChain()
                                  ->GetLastCommittedURL());
    if (root.is_valid()) top_level_url = root;
  }
  std::optional<GURL> frame_url;
  if (handle->GetInitiatorOrigin()) {
    GURL origin = handle->GetInitiatorOrigin()->GetURL();
    if (origin.is_valid()) frame_url = origin;
  }
  if (!frame_url && referrer.is_valid()) frame_url = referrer;

  history::HistoryAddPageArgs args(
      url, base::Time::Now(),
      reinterpret_cast<history::ContextID>(web_contents()),
      entry ? entry->GetUniqueID() : 0, handle->GetNavigationId(), referrer,
      redirects, transition, hidden, history::SOURCE_BROWSED,
      is_404 ? history::VisitResponseCodeCategory::k404
             : history::VisitResponseCodeCategory::kNot404,
      handle->DidReplaceEntry(), /*consider_for_ntp_most_visited=*/true,
      history::VisitContextEphemerality::kNotEphemeral,
      /*title=*/std::nullopt, top_level_url, frame_url);
  svc->AddPage(std::move(args));
  if (entry && !entry->GetTitle().empty())
    svc->SetPageTitle(url, entry->GetTitle());
}

void HistoryTabHelper::TitleWasSet(content::NavigationEntry* entry) {
  history::HistoryService* svc = service();
  if (!svc || !entry) return;
  GURL url = UrlForHistory(entry->GetURL());
  if (!url.is_empty()) svc->SetPageTitle(url, entry->GetTitle());
}

void HistoryTabHelper::WebContentsDestroyed() {
  if (history::HistoryService* svc = service()) {
    svc->ClearCachedDataForContextID(
        reinterpret_cast<history::ContextID>(web_contents()));
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(HistoryTabHelper);

}  // namespace velocity
