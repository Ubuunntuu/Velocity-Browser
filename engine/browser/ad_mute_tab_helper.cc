#include "velocity/browser/ad_mute_tab_helper.h"

#include <string>

#include "base/strings/string_util.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"

namespace velocity {

bool IsAudioAdTitle(const GURL& url, std::u16string_view title) {
  if (!url.SchemeIs("https") || url.host() != "open.spotify.com") return false;
  // The web player titles the tab with the playing track; during an ad it
  // shows "Advertisement" (or "Spotify – Advertisement").
  const std::u16string lower = base::ToLowerASCII(title);
  return lower.find(u"advertisement") != std::u16string::npos;
}

AdMuteTabHelper::AdMuteTabHelper(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<AdMuteTabHelper>(*contents) {}

AdMuteTabHelper::~AdMuteTabHelper() = default;

void AdMuteTabHelper::TitleWasSet(content::NavigationEntry*) {
  Update();
}

void AdMuteTabHelper::PrimaryPageChanged(content::Page&) {
  Update();
}

void AdMuteTabHelper::Update() {
  content::WebContents* contents = web_contents();
  const GURL url = contents->GetLastCommittedURL();
  auto* ctx = static_cast<VelocityBrowserContext*>(contents->GetBrowserContext());
  TrackerBlocker* blocker = TrackerBlocker::Get();
  const bool ad = ctx->prefs()->GetBoolean(prefs::kBlockAds) && blocker &&
                  !blocker->IsAllowedOn(ctx, TrackerBlocker::SiteFor(url)) &&
                  IsAudioAdTitle(url, contents->GetTitle());
  if (ad && !contents->IsAudioMuted()) {
    contents->SetAudioMuted(true);
    muted_by_us_ = true;
  } else if (!ad && muted_by_us_) {
    muted_by_us_ = false;
    // Still muted = nobody touched it: give the sound back.
    if (contents->IsAudioMuted()) contents->SetAudioMuted(false);
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(AdMuteTabHelper);

}  // namespace velocity
