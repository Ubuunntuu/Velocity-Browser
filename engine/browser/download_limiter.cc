#include "velocity/browser/download_limiter.h"

#include <memory>

#include "base/logging.h"
#include <utility>

#include "components/permissions/permission_decision.h"
#include "components/permissions/permission_prompt_decision.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_request_data.h"
#include "components/permissions/permission_request_manager.h"
#include "components/permissions/request_type.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/input/web_input_event.h"

namespace velocity {

// ---- DownloadLimitState ----------------------------------------------------

DownloadLimitState::Verdict DownloadLimitState::OnDownload(
    const url::Origin& origin) {
  if (!origin_.IsSameOriginWith(origin)) OnPageChanged(origin);
  switch (mode_) {
    case Mode::kAllowOne:
      mode_ = Mode::kAsk;
      return Verdict::kAllow;
    case Mode::kAsk:
      return Verdict::kAsk;
    case Mode::kAllowAll:
      return Verdict::kAllow;
    case Mode::kDenyAll:
      return Verdict::kDeny;
  }
}

void DownloadLimitState::OnUserInteraction() {
  if (mode_ == Mode::kAsk) mode_ = Mode::kAllowOne;
}

void DownloadLimitState::OnPageChanged(const url::Origin& origin) {
  if (origin_.IsSameOriginWith(origin)) return;
  origin_ = origin;
  mode_ = Mode::kAllowOne;
}

void DownloadLimitState::OnDecision(bool allow) {
  mode_ = allow ? Mode::kAllowAll : Mode::kDenyAll;
}

// ---- The prompt ------------------------------------------------------------

namespace {

// "<site> wants to: Download multiple files", shown by the same bubble as
// every other permission prompt.
class MultipleDownloadsRequest : public permissions::PermissionRequest {
 public:
  MultipleDownloadsRequest(const url::Origin& origin,
                           base::OnceCallback<void(std::optional<bool>)> done)
      : PermissionRequest(
            std::make_unique<permissions::PermissionRequestData>(
                permissions::RequestType::kMultipleDownloads,
                /*user_gesture=*/false, origin.GetURL()),
            base::BindRepeating(&MultipleDownloadsRequest::Decided,
                                base::Unretained(this)),
            // Closed without an answer (tab closed, navigated): treated as
            // "not now", which blocks this download only.
            base::BindOnce(&MultipleDownloadsRequest::Finished,
                           base::Unretained(this))),
        done_(std::move(done)) {}

 private:
  void Decided(const permissions::PermissionPromptDecision& decision,
               const permissions::PermissionRequestData&) {
    if (!done_) return;
    std::optional<bool> answer;
    if (decision.overall_decision == PermissionDecision::kAllow ||
        decision.overall_decision == PermissionDecision::kAllowThisTime) {
      answer = true;
    } else if (decision.overall_decision == PermissionDecision::kDeny) {
      answer = false;
    }
    std::move(done_).Run(answer);
  }
  void Finished() {
    if (done_) std::move(done_).Run(std::nullopt);
  }

  base::OnceCallback<void(std::optional<bool>)> done_;
};

}  // namespace

// ---- DownloadLimiter -------------------------------------------------------

DownloadLimiter::DownloadLimiter(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<DownloadLimiter>(*contents) {}

DownloadLimiter::~DownloadLimiter() {
  Finish(false);  // tab closing: nothing waits forever
}

void DownloadLimiter::CanDownload(base::OnceCallback<void(bool)> done) {
  const url::Origin origin =
      web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  const DownloadLimitState::Verdict verdict = state_.OnDownload(origin);
  VLOG(1) << "automatic download from " << origin << ": "
          << (verdict == DownloadLimitState::Verdict::kAllow  ? "allowed"
              : verdict == DownloadLimitState::Verdict::kDeny ? "blocked"
                                                              : "asking");
  switch (verdict) {
    case DownloadLimitState::Verdict::kAllow:
      std::move(done).Run(true);
      return;
    case DownloadLimitState::Verdict::kDeny:
      std::move(done).Run(false);
      return;
    case DownloadLimitState::Verdict::kAsk:
      break;
  }
  waiting_.push_back(std::move(done));
  if (prompting_) return;
  auto* manager =
      permissions::PermissionRequestManager::FromWebContents(web_contents());
  if (!manager) {  // no prompt UI on this tab: deny, never silently allow
    Finish(false);
    return;
  }
  prompting_ = true;
  manager->AddRequest(
      web_contents()->GetPrimaryMainFrame(),
      std::make_unique<MultipleDownloadsRequest>(
          origin, base::BindOnce(
                      [](base::WeakPtr<DownloadLimiter> self,
                         std::optional<bool> answer) {
                        if (!self) return;
                        if (answer) self->state_.OnDecision(*answer);
                        self->Finish(answer.value_or(false));
                      },
                      weak_factory_.GetWeakPtr())));
}

void DownloadLimiter::Finish(bool allow) {
  prompting_ = false;
  auto waiting = std::move(waiting_);
  waiting_.clear();
  for (auto& done : waiting) std::move(done).Run(allow);
}

void DownloadLimiter::PrimaryPageChanged(content::Page& page) {
  state_.OnPageChanged(page.GetMainDocument().GetLastCommittedOrigin());
}

void DownloadLimiter::DidGetUserInteraction(const blink::WebInputEvent& event) {
  // Clicks, taps and key presses count; scrolling and mouse moves don't.
  switch (event.GetType()) {
    case blink::WebInputEvent::Type::kMouseDown:
    case blink::WebInputEvent::Type::kRawKeyDown:
    case blink::WebInputEvent::Type::kGestureTapDown:
    case blink::WebInputEvent::Type::kTouchStart:
      state_.OnUserInteraction();
      break;
    default:
      break;
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(DownloadLimiter);

}  // namespace velocity
