#ifndef VELOCITY_BROWSER_TAB_STRIP_VIEW_H_
#define VELOCITY_BROWSER_TAB_STRIP_VIEW_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/view.h"
#include "velocity/browser/tab_logic.h"
#include "velocity/browser/ui_style.h"

namespace views {
class ImageButton;
class LabelButton;
}  // namespace views

namespace velocity {

// Receives tab strip clicks. Calls arrive asynchronously (posted), so the
// delegate may freely rebuild the strip from inside them.
class TabStripDelegate {
 public:
  virtual void SelectTab(size_t index) = 0;
  virtual void CloseTab(size_t index) = 0;
  virtual void NewTab() = 0;
  // Tab drag-and-drop results (see ComputeDrop in tab_logic.h).
  virtual void MoveTab(size_t from, size_t to) = 0;
  virtual void SplitTabs(size_t dragged, size_t target) = 0;
  virtual void DetachTab(size_t index) = 0;
  // Live drag (Chrome-style): a tab drag began (lets the window prepare a
  // compositor-driven window drag), and a tab was pulled out of the strip
  // mid-drag: it becomes a window that follows the pointer. `grab_offset`
  // is where the pointer holds the tab, relative to the new window.
  virtual void OnTabDragStarted() = 0;
  virtual void TearOutTab(size_t index, const gfx::Vector2d& grab_offset) = 0;
  // Another window (holding one tab) is being dragged by the pointer and the
  // pointer is over this strip: may we take its tab? And take it, inserting
  // at `index`.
  virtual bool CanAttachDraggedTab() = 0;
  virtual void AttachDraggedTab(size_t index) = 0;

 protected:
  virtual ~TabStripDelegate() = default;
};

struct TabInfo {
  std::u16string title;
  bool loading = false;
  // Stable identity of the tab (its WebContents). Lets an in-flight close
  // animation find its tab even if other tabs open or close meanwhile.
  uintptr_t id = 0;  // identity token only; never dereferenced
  bool paired = false;  // one half of the split screen
  bool suspended = false;  // memory freed; reloads when shown
  bool capturing = false;  // using the camera or microphone right now
  gfx::ImageSkia favicon;  // null: none yet (no icon is drawn)
};

// Horizontal tab strip: one view per tab plus a "+" button. Tabs share the
// width evenly, capped at kMaxTabWidth and floored at kMinTabWidth.
class TabStripView : public views::View, public gfx::AnimationDelegate {
  METADATA_HEADER(TabStripView, views::View)

 public:
  static constexpr int kMaxTabWidth = 220;
  static constexpr int kMinTabWidth = 72;
  static constexpr int kHeight = 38;

  // `is_private`: purple palette plus a "Private" label.
  TabStripView(TabStripDelegate* delegate, bool is_private);

  const style::Palette& palette() const { return palette_; }
  ~TabStripView() override;

  // Rebuilds the strip. Never call from inside a tab view's own event handler
  // (TabStripView itself only calls the delegate via posted tasks).
  void SetTabs(const std::vector<TabInfo>& tabs, size_t active);

  // views::View
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;

  // Close with a short shrink animation, then ask the delegate to close the
  // tab. Used by the close button, middle click and Ctrl+W.
  void AnimateClose(size_t index);

  // Pointer motion anywhere over the strip (including over its tabs), seen
  // by a pre-target handler: a window being dragged in from elsewhere.
  void OnHoverEvent(ui::MouseEvent* event);

  // gfx::AnimationDelegate
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;
  void AnimationCanceled(const gfx::Animation* animation) override;

  // Tab dragging (called by the tab views; points in strip coordinates).
  // `grab` = where the pointer holds the tab, in the tab's coordinates.
  void BeginDrag(size_t index, const gfx::Point& grab);
  void UpdateDrag(const gfx::Point& point);
  void EndDrag(const gfx::Point& point);
  void CancelDrag();

  // Where a tab inserted at strip x would land.
  size_t InsertionIndexAt(int x) const;

  // Used by the tab views.
  void PostSelect(size_t index);
  void PostClose(size_t index);

 private:
  void UpdateTabWidths();
  void ApplyTabWidths();
  DropTarget DropAt(const gfx::Point& point) const;
  void ShowDropFeedback(const DropTarget& target);
  int IndexOfId(uintptr_t id) const;  // -1 if absent
  void FinishClose();

  std::vector<TabInfo> tabs_;
  gfx::LinearAnimation close_animation_{base::Milliseconds(150), 60, this};
  uintptr_t closing_id_ = 0;
  int closing_start_width_ = 0;
  gfx::LinearAnimation open_animation_{base::Milliseconds(150), 60, this};
  uintptr_t opening_id_ = 0;
  int tab_width_ = kMaxTabWidth;
  size_t last_paired_count_ = 0;
  std::unique_ptr<ui::EventHandler> hover_handler_;
  std::optional<size_t> dragging_;  // index of the tab being dragged
  gfx::Point drag_grab_;            // pointer position inside that tab

  raw_ptr<TabStripDelegate> delegate_;
  style::Palette palette_;
  raw_ptr<views::View> tabs_container_ = nullptr;
  raw_ptr<views::ImageButton> new_tab_button_ = nullptr;
  base::WeakPtrFactory<TabStripView> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TAB_STRIP_VIEW_H_
