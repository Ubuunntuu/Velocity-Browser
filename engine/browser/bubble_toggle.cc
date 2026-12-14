#include "velocity/browser/bubble_toggle.h"

#include "ui/views/widget/widget.h"

namespace velocity {

namespace {
// A bubble closed this recently was closed by the same click (the press
// deactivates it; the click itself arrives on release).
constexpr base::TimeDelta kSameClick = base::Milliseconds(400);
}  // namespace

BubbleToggle::BubbleToggle() = default;
BubbleToggle::~BubbleToggle() = default;

bool BubbleToggle::ShouldOpenOnClick() {
  if (bubble_) {
    if (views::Widget* widget = bubble_->GetWidget()) widget->Close();
    return false;
  }
  return base::TimeTicks::Now() - closed_at_ > kSameClick;
}

void BubbleToggle::Track(views::View* bubble_contents) {
  observation_.Reset();
  bubble_ = bubble_contents;
  if (bubble_) observation_.Observe(bubble_);
}

void BubbleToggle::OnViewIsDeleting(views::View* view) {
  closed_at_ = base::TimeTicks::Now();
  observation_.Reset();
  bubble_ = nullptr;
}

}  // namespace velocity
