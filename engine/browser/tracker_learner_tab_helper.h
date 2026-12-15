#ifndef VELOCITY_BROWSER_TRACKER_LEARNER_TAB_HELPER_H_
#define VELOCITY_BROWSER_TRACKER_LEARNER_TAB_HELPER_H_

#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace content {
struct CookieAccessDetails;
}

// Watches one tab's cookie traffic for learned tracker blocking
// (tracker_learning.h): every third-party attempt to set or read an
// identifying cookie, including attempts the third-party cookie setting
// blocked, becomes a sighting. Never in private windows.
namespace velocity {

class TrackerLearnerTabHelper
    : public content::WebContentsObserver,
      public content::WebContentsUserData<TrackerLearnerTabHelper> {
 public:
  ~TrackerLearnerTabHelper() override;

  // content::WebContentsObserver
  void OnCookiesAccessed(content::RenderFrameHost* rfh,
                         const content::CookieAccessDetails& details) override;
  void OnCookiesAccessed(content::NavigationHandle* navigation,
                         const content::CookieAccessDetails& details) override;

 private:
  friend class content::WebContentsUserData<TrackerLearnerTabHelper>;
  explicit TrackerLearnerTabHelper(content::WebContents* contents);
  void Handle(const content::CookieAccessDetails& details);

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TRACKER_LEARNER_TAB_HELPER_H_
