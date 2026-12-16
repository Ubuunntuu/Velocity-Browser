#ifndef VELOCITY_BROWSER_DOWNLOAD_LIMITER_H_
#define VELOCITY_BROWSER_DOWNLOAD_LIMITER_H_

#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "url/origin.h"

// Stops a page from dropping file after file on you. A page may start one
// download on its own; another one needs you to have clicked or typed on
// the page since, or else you're asked ("<site> wants to download multiple
// files", Allow / Block). The answer holds for that site in that tab until
// it navigates to another site. Downloads you start yourself (address bar,
// Save link) are never limited.
namespace velocity {

// The pure state machine, unit-tested on its own.
class DownloadLimitState {
 public:
  enum class Verdict { kAllow, kDeny, kAsk };
  enum class Mode {
    kAllowOne,  // next download allowed, then ask
    kAsk,       // one went through: ask before more
    kAllowAll,  // you said Allow
    kDenyAll,   // you said Block
  };

  // A page-started download from `origin`.
  Verdict OnDownload(const url::Origin& origin);
  // You clicked/typed on the page: one more download may start without
  // asking (an earlier Allow/Block still stands).
  void OnUserInteraction();
  // The tab now shows `origin`: a new site starts over.
  void OnPageChanged(const url::Origin& origin);
  // Your answer to the prompt.
  void OnDecision(bool allow);

  Mode mode() const { return mode_; }

 private:
  url::Origin origin_;
  Mode mode_ = Mode::kAllowOne;
};

class DownloadLimiter : public content::WebContentsObserver,
                        public content::WebContentsUserData<DownloadLimiter> {
 public:
  ~DownloadLimiter() override;

  // Decides about a download the page started; `done` gets the answer
  // (possibly after the prompt). Counted per top-level site of the tab, so
  // iframes from other origins can't each get a free download.
  void CanDownload(base::OnceCallback<void(bool)> done);

  // content::WebContentsObserver
  void PrimaryPageChanged(content::Page& page) override;
  void DidGetUserInteraction(const blink::WebInputEvent& event) override;

 private:
  friend class content::WebContentsUserData<DownloadLimiter>;
  explicit DownloadLimiter(content::WebContents* contents);

  void OnDecided(bool allow);
  void Finish(bool allow);

  DownloadLimitState state_;
  // Downloads waiting for the prompt's answer.
  std::vector<base::OnceCallback<void(bool)>> waiting_;
  bool prompting_ = false;

  base::WeakPtrFactory<DownloadLimiter> weak_factory_{this};
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_DOWNLOAD_LIMITER_H_
