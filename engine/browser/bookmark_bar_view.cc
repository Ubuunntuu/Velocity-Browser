#include "velocity/browser/bookmark_bar_view.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/window_open_disposition_utils.h"
#include "ui/events/event.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/layout/box_layout.h"
#include "velocity/browser/ui_style.h"

namespace velocity {

namespace {
constexpr int kMaxButtonWidth = 180;
}  // namespace

BookmarkBarView::BookmarkBarView(bookmarks::BookmarkModel* model,
                                 OpenCallback open,
                                 SkColor background)
    : model_(model), open_(std::move(open)) {
  SetBackground(views::CreateSolidBackground(background));
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::TLBR(0, 6, 4, 6),
      /*between_child_spacing=*/2));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  SetPreferredSize(gfx::Size(0, 28));
  Rebuild();
}

BookmarkBarView::~BookmarkBarView() = default;

void BookmarkBarView::Rebuild() {
  RemoveAllChildViews();
  has_items_ = false;
  if (!model_ || !model_->loaded()) {
    UpdateVisibility();
    return;
  }
  for (const auto& child : model_->bookmark_bar_node()->children()) {
    if (!child->is_url()) continue;
    const GURL url = child->url();
    auto* button = AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(
            [](OpenCallback open, GURL url, const ui::Event& event) {
              open.Run(url, ui::DispositionFromEventFlags(event.flags()));
            },
            open_, url),
        child->GetTitle().empty() ? base::UTF8ToUTF16(url.host())
                                  : child->GetTitle()));
    button->SetTriggerableEventFlags(ui::EF_LEFT_MOUSE_BUTTON |
                                     ui::EF_MIDDLE_MOUSE_BUTTON);
    button->SetEnabledTextColors(style::kTextMuted);
    button->SetElideBehavior(gfx::ELIDE_TAIL);
    button->SetMaxSize(gfx::Size(kMaxButtonWidth, 0));
    button->SetTooltipText(base::UTF8ToUTF16(url.spec()));
    has_items_ = true;
  }
  UpdateVisibility();
  InvalidateLayout();
  SchedulePaint();
}

void BookmarkBarView::SetUserVisible(bool visible) {
  user_visible_ = visible;
  UpdateVisibility();
}

void BookmarkBarView::UpdateVisibility() {
  SetVisible(user_visible_ && has_items_);
}

BEGIN_METADATA(BookmarkBarView)
END_METADATA

}  // namespace velocity
