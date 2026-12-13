#ifndef VELOCITY_BROWSER_HISTORY_TAB_HELPER_H_
#define VELOCITY_BROWSER_HISTORY_TAB_HELPER_H_

#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "url/gurl.h"

namespace history { class HistoryService; }

namespace velocity {

// The URL to store for a visit, or an empty GURL if it must not be stored.
// Only http(s) is recorded (no internal pages, data:, blob:, file:), and any
// embedded username/password is stripped so credentials never reach disk.
GURL UrlForHistory(const GURL& url);

// Records a tab's committed main-frame navigations and page titles into the
// profile's HistoryService. Writes are posted to the history backend
// sequence; nothing here blocks the UI thread.
class HistoryTabHelper : public content::WebContentsObserver,
                         public content::WebContentsUserData<HistoryTabHelper> {
 public:
  ~HistoryTabHelper() override;

  // content::WebContentsObserver
  void DidFinishNavigation(content::NavigationHandle* handle) override;
  void TitleWasSet(content::NavigationEntry* entry) override;
  void WebContentsDestroyed() override;

 private:
  friend class content::WebContentsUserData<HistoryTabHelper>;
  explicit HistoryTabHelper(content::WebContents* contents);

  history::HistoryService* service();

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_HISTORY_TAB_HELPER_H_
