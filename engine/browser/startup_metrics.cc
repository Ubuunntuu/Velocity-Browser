#include "velocity/browser/startup_metrics.h"

#include "base/logging.h"
#include "base/time/time.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"

namespace velocity {

namespace {

class FirstPaintObserver : public content::WebContentsObserver {
 public:
  explicit FirstPaintObserver(content::WebContents* contents)
      : content::WebContentsObserver(contents) {}

  void DidFirstVisuallyNonEmptyPaint() override {
    // Wall-clock stamp; scripts/bench.sh subtracts its own launch stamp.
    // (Process::CreationTime() on Linux is too coarse to measure startup.)
    LOG(WARNING) << "VELOCITY startup: first paint at unix_ms="
                 << base::Time::Now().InMillisecondsSinceUnixEpoch();
    delete this;
  }
  void WebContentsDestroyed() override { delete this; }
};

}  // namespace

void RecordFirstPaint(content::WebContents* first_tab) {
  new FirstPaintObserver(first_tab);  // deletes itself
}

}  // namespace velocity
