#include "velocity/browser/permissions/capture_indicator.h"

#include "base/memory/weak_ptr.h"
#include "content/public/browser/media_stream_request.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/gfx/native_ui_types.h"

namespace velocity {

namespace {

class CaptureCount : public content::WebContentsUserData<CaptureCount> {
 public:
  int count = 0;

 private:
  friend class content::WebContentsUserData<CaptureCount>;
  explicit CaptureCount(content::WebContents* contents)
      : content::WebContentsUserData<CaptureCount>(*contents) {}
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(CaptureCount);

void Change(content::WebContents* contents, int delta) {
  CaptureCount::CreateForWebContents(contents);
  CaptureCount* c = CaptureCount::FromWebContents(contents);
  c->count = std::max(0, c->count + delta);
  // Routes to VelocityWindow::NavigationStateChanged -> tab strip refresh.
  contents->NotifyNavigationStateChanged(content::INVALIDATE_TYPE_TAB);
}

class CaptureUI : public content::MediaStreamUI {
 public:
  explicit CaptureUI(content::WebContents* contents)
      : contents_(contents->GetWeakPtr()) {}
  ~CaptureUI() override {
    if (started_ && contents_) Change(contents_.get(), -1);
  }

  gfx::NativeViewId OnStarted(base::RepeatingClosure,
                              SourceCallback,
                              const std::string&,
                              std::vector<content::DesktopMediaID>,
                              StateChangeCallback) override {
    if (!started_ && contents_) {
      started_ = true;
      Change(contents_.get(), +1);
    }
    return 0;
  }
  void OnDeviceStoppedForSourceChange(const std::string&,
                                      const content::DesktopMediaID&,
                                      const content::DesktopMediaID&,
                                      bool) override {}
  void OnDeviceStopped(const std::string&,
                       const content::DesktopMediaID&) override {}

 private:
  base::WeakPtr<content::WebContents> contents_;
  bool started_ = false;
};

}  // namespace

std::unique_ptr<content::MediaStreamUI> CreateCaptureUI(
    content::WebContents* contents) {
  return std::make_unique<CaptureUI>(contents);
}

bool IsCapturing(content::WebContents* contents) {
  CaptureCount* c = CaptureCount::FromWebContents(contents);
  return c && c->count > 0;
}

}  // namespace velocity
