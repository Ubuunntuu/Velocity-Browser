#include "velocity/renderer/cosmetic_filter_agent.h"

#include <array>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/logging.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "third_party/blink/public/platform/task_type.h"
#include "third_party/blink/public/platform/web_security_origin.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_css_origin.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_element.h"
#include "third_party/blink/public/web/web_element_collection.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "velocity/common/cosmetic_filter.h"
#include "velocity/renderer/tracker_filter_agent.h"

namespace velocity {

namespace {

// Rescans after the page has loaded, for ads inserted late by scripts.
constexpr auto kRescans = std::to_array<base::TimeDelta>(
    {base::Seconds(1), base::Seconds(3), base::Seconds(8), base::Seconds(20)});
// A scan looks at no more than this many elements (huge pages), in slices
// of about this long.
constexpr size_t kMaxElementsPerScan = 50000;
constexpr base::TimeDelta kSliceBudget = base::Milliseconds(4);

class CosmeticFilterAgent : public content::RenderFrameObserver {
 public:
  explicit CosmeticFilterAgent(content::RenderFrame* frame)
      : content::RenderFrameObserver(frame) {}

  void DidCreateDocumentElement() override {
    filter_.reset();
    list_.reset();
    timer_.Stop();
    next_rescan_ = 0;
    seen_.clear();
    scanning_ = false;
    rescan_after_ = false;
    scan_.Reset();
    scan_element_.Reset();
    weak_factory_.InvalidateWeakPtrs();
    blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
    const GURL url = frame->GetDocument().Url();
    if (!url.SchemeIsHTTPOrHTTPS()) return;
    const url::Origin top = frame->Top()->GetSecurityOrigin();
    list_ = AdListForPage(top.GetURL());
    if (!list_) return;
    const url::Origin parent =
        frame->Parent() ? url::Origin(frame->Parent()->GetSecurityOrigin())
                        : url::Origin::Create(url);
    filter_ = std::make_unique<CosmeticFilter>(list_->view, url, parent);
    if (!filter_->enabled()) {
      filter_.reset();
      return;
    }
    Insert(filter_->SiteCss());
  }

  void DidDispatchDOMContentLoadedEvent() override { Scan(); }

  void DidFinishLoad() override {
    Scan();
    next_rescan_ = 0;
    ScheduleRescan();
  }

  void OnDestruct() override { delete this; }

 private:
  void ScheduleRescan() {
    if (!filter_ || next_rescan_ >= kRescans.size()) return;
    timer_.Start(FROM_HERE, kRescans[next_rescan_++],
                 base::BindOnce(&CosmeticFilterAgent::Rescan,
                                base::Unretained(this)));  // owns the timer
  }

  void Rescan() {
    Scan();
    ScheduleRescan();
  }

  // Starts a scan of the whole document, done in slices of about
  // kSliceBudget so a huge page never blocks the page for long.
  void Scan() {
    if (!filter_ || !filter_->generic_enabled()) return;
    if (scanning_) {
      rescan_after_ = true;  // the DOM changed since this scan started
      return;
    }
    scanning_ = true;
    scan_ = render_frame()->GetWebFrame()->GetDocument().All();
    scan_element_ = scan_.FirstItem();
    scan_count_ = 0;
    scan_time_ = base::TimeDelta();
    ScanSlice();
  }

  void ScanSlice() {
    if (!filter_) return;
    const base::TimeTicks start = base::TimeTicks::Now();
    std::vector<std::string> classes;
    std::vector<std::string> ids;
    const blink::WebString class_attr = blink::WebString::FromLatin1("class");
    size_t n = 0;
    for (; !scan_element_.IsNull() && scan_count_ < kMaxElementsPerScan;
         scan_element_ = scan_.NextItem(), ++scan_count_) {
      // Check the clock every 256 elements.
      if ((++n & 255) == 0 && base::TimeTicks::Now() - start > kSliceBudget)
        break;
      const blink::WebString id = scan_element_.GetIdAttribute();
      if (!id.IsEmpty()) {
        std::string key = "#" + id.Utf8();
        if (seen_.insert(key).second) ids.push_back(key.substr(1));
      }
      const blink::WebString cls = scan_element_.GetAttribute(class_attr);
      if (cls.IsEmpty()) continue;
      // Many elements share one class string: split each only once.
      std::string value = cls.Utf8();
      if (!seen_.insert("=" + value).second) continue;
      for (std::string& name :
           base::SplitString(value, base::kWhitespaceASCII,
                             base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
        if (seen_.insert("." + name).second) classes.push_back(std::move(name));
      }
    }
    if (!classes.empty() || !ids.empty()) {
      Insert(filter_->CssForNames(classes, ids));
    }
    scan_time_ += base::TimeTicks::Now() - start;
    const bool done = scan_element_.IsNull() || scan_count_ >= kMaxElementsPerScan;
    if (!done) {
      render_frame()
          ->GetTaskRunner(blink::TaskType::kInternalDefault)
          ->PostTask(FROM_HERE, base::BindOnce(&CosmeticFilterAgent::ScanSlice,
                                               weak_factory_.GetWeakPtr()));
      return;
    }
    VLOG(1) << "cosmetic scan: " << scan_count_ << " elements, "
            << seen_.size() << " names seen, " << scan_time_.InMicroseconds()
            << " us";
    scanning_ = false;
    scan_.Reset();
    scan_element_.Reset();
    if (rescan_after_) {
      rescan_after_ = false;
      Scan();
    }
  }

  void Insert(const std::string& css) {
    if (css.empty()) return;
    render_frame()->GetWebFrame()->GetDocument().InsertStyleSheet(
        blink::WebString::FromUtf8(css), /*key=*/nullptr,
        blink::WebCssOrigin::kUser);
  }

  scoped_refptr<const AdList> list_;  // keeps the index `filter_` reads
  std::unique_ptr<CosmeticFilter> filter_;
  base::OneShotTimer timer_;
  size_t next_rescan_ = 0;
  // Attribute values and names this document has shown ("#id", ".class",
  // "=whole class attribute"), so rescans only look at what's new.
  std::unordered_set<std::string> seen_;
  // The scan in progress.
  bool scanning_ = false;
  bool rescan_after_ = false;
  blink::WebElementCollection scan_;
  blink::WebElement scan_element_;
  size_t scan_count_ = 0;
  base::TimeDelta scan_time_;
  base::WeakPtrFactory<CosmeticFilterAgent> weak_factory_{this};
};

}  // namespace

void AttachCosmeticFilterAgent(content::RenderFrame* frame) {
  new CosmeticFilterAgent(frame);  // deletes itself in OnDestruct()
}

}  // namespace velocity
