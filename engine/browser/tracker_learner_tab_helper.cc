#include "velocity/browser/tracker_learner_tab_helper.h"

#include "content/public/browser/browser_context.h"
#include "content/public/browser/cookie_access_details.h"
#include "content/public/browser/web_contents.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_access_result.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/tracker_learning.h"

namespace velocity {

TrackerLearnerTabHelper::TrackerLearnerTabHelper(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<TrackerLearnerTabHelper>(*contents) {}

TrackerLearnerTabHelper::~TrackerLearnerTabHelper() = default;

void TrackerLearnerTabHelper::OnCookiesAccessed(
    content::RenderFrameHost*,
    const content::CookieAccessDetails& details) {
  Handle(details);
}

void TrackerLearnerTabHelper::OnCookiesAccessed(
    content::NavigationHandle*,
    const content::CookieAccessDetails& details) {
  Handle(details);
}

void TrackerLearnerTabHelper::Handle(
    const content::CookieAccessDetails& details) {
  content::BrowserContext* ctx = web_contents()->GetBrowserContext();
  TrackerBlocker* blocker = TrackerBlocker::Get();
  if (!blocker || ctx->IsOffTheRecord()) return;
  const std::string tracker = TrackerBlocker::SiteFor(details.url);
  const std::string first_party = TrackerBlocker::SiteFor(
      details.site_for_cookies.IsNull()
          ? details.first_party_url
          : details.site_for_cookies.RepresentativeUrl());
  if (tracker.empty() || first_party.empty() || tracker == first_party)
    return;  // first-party cookies are the site's own business
  for (const net::CookieWithAccessResult& c :
       details.cookie_access_result_list) {
    if (LooksLikeIdentifier(c.cookie.Value())) {
      blocker->RecordSighting(ctx, tracker, first_party);
      return;  // one sighting per access is enough
    }
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(TrackerLearnerTabHelper);

}  // namespace velocity
