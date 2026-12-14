#include "velocity/browser/split_divider.h"

#include <algorithm>

#include "ui/base/cursor/cursor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "velocity/browser/ui_style.h"

namespace velocity {

float ClampSplitRatio(float ratio) {
  return std::clamp(ratio, 0.2f, 0.8f);
}

SplitDivider::SplitDivider(base::RepeatingCallback<void(int)> on_drag,
                           base::RepeatingClosure on_reset)
    : on_drag_(std::move(on_drag)), on_reset_(std::move(on_reset)) {
  SetPreferredSize(gfx::Size(kWidth, 0));
}

SplitDivider::~SplitDivider() = default;

ui::Cursor SplitDivider::GetCursor(const ui::MouseEvent& event) {
  return ui::Cursor(ui::mojom::CursorType::kColumnResize);
}

bool SplitDivider::OnMousePressed(const ui::MouseEvent& event) {
  if (!event.IsOnlyLeftMouseButton()) return false;
  if (event.GetClickCount() == 2) on_reset_.Run();
  return true;  // capture: we get the drags
}

bool SplitDivider::OnMouseDragged(const ui::MouseEvent& event) {
  on_drag_.Run(x() + event.x());
  return true;
}

void SplitDivider::OnMouseEntered(const ui::MouseEvent& event) {
  hovered_ = true;
  SchedulePaint();
}

void SplitDivider::OnMouseExited(const ui::MouseEvent& event) {
  hovered_ = false;
  SchedulePaint();
}

void SplitDivider::OnPaint(gfx::Canvas* canvas) {
  // A slim grip line; brighter while hovered to show it can be dragged.
  const float line_width = 2.0f;
  gfx::RectF line((width() - line_width) / 2.0f, height() * 0.42f,
                  line_width, height() * 0.16f);
  canvas->FillRect(gfx::ToEnclosingRect(line),
                   hovered_ ? style::kAccent : style::kIconDisabled);
}

BEGIN_METADATA(SplitDivider)
END_METADATA

}  // namespace velocity
