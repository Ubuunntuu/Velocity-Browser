#ifndef VELOCITY_BROWSER_AD_MUTE_TAB_HELPER_H_
#define VELOCITY_BROWSER_AD_MUTE_TAB_HELPER_H_

#include <string_view>

#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

class GURL;

// Audio ads that filter lists can't block, because they come from the same
// servers as the music (Spotify's web player). While the player's title
// says an ad is playing, the tab is muted; it is unmuted when the ad ends,
// unless you changed the mute yourself in between. Follows "Block ads" and
// the shield's per-site switch. Best effort: it relies on what the player
// shows, which the site can change.
namespace velocity {

// Whether `title` on `url` means an audio ad is playing.
bool IsAudioAdTitle(const GURL& url, std::u16string_view title);

class AdMuteTabHelper : public content::WebContentsObserver,
                        public content::WebContentsUserData<AdMuteTabHelper> {
 public:
  ~AdMuteTabHelper() override;

  // content::WebContentsObserver
  void TitleWasSet(content::NavigationEntry* entry) override;
  void PrimaryPageChanged(content::Page& page) override;

 private:
  friend class content::WebContentsUserData<AdMuteTabHelper>;
  explicit AdMuteTabHelper(content::WebContents* contents);
  void Update();

  bool muted_by_us_ = false;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_AD_MUTE_TAB_HELPER_H_
