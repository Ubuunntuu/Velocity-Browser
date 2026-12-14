#ifndef VELOCITY_BROWSER_SPLIT_DIVIDER_H_
#define VELOCITY_BROWSER_SPLIT_DIVIDER_H_

#include "base/functional/callback.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace velocity {

// Clamps a split ratio to a usable range (neither side smaller than 20%).
float ClampSplitRatio(float ratio);

// The bar between the two pages of a split. Drag to resize; double-click
// resets to 50/50. Reports the pointer x in the parent's coordinates.
class SplitDivider : public views::View {
  METADATA_HEADER(SplitDivider, views::View)

 public:
  static constexpr int kWidth = 6;

  SplitDivider(base::RepeatingCallback<void(int parent_x)> on_drag,
               base::RepeatingClosure on_reset);
  ~SplitDivider() override;

  // views::View
  ui::Cursor GetCursor(const ui::MouseEvent& event) override;
  bool OnMousePressed(const ui::MouseEvent& event) override;
  bool OnMouseDragged(const ui::MouseEvent& event) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  base::RepeatingCallback<void(int)> on_drag_;
  base::RepeatingClosure on_reset_;
  bool hovered_ = false;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_SPLIT_DIVIDER_H_
