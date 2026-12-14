#ifndef VELOCITY_BROWSER_BUBBLE_TOGGLE_H_
#define VELOCITY_BROWSER_BUBBLE_TOGGLE_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

namespace velocity {

// Makes a toolbar button open/close its drop-down like a toggle.
//
// Clicking the button while its bubble is open first deactivates the bubble
// (which closes it) and then delivers the click, which would reopen it. So a
// click also counts as "close" if the bubble closed a moment before it.
class BubbleToggle : public views::ViewObserver {
 public:
  BubbleToggle();
  ~BubbleToggle() override;

  // Call on each button click: true = open the bubble now; false = the
  // click closed it (or it is already closing because of this click).
  bool ShouldOpenOnClick();

  // Remember the bubble that was just opened (its contents view).
  void Track(views::View* bubble_contents);

  // The open bubble's contents, or null.
  views::View* bubble() const { return bubble_; }

  // views::ViewObserver
  void OnViewIsDeleting(views::View* view) override;

 private:
  raw_ptr<views::View> bubble_ = nullptr;
  base::TimeTicks closed_at_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_BUBBLE_TOGGLE_H_
