#include "velocity/browser/tab_strip_view.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/throbber.h"
#include "ui/views/layout/box_layout.h"
#include "velocity/browser/ui_style.h"

namespace velocity {

namespace {

constexpr float kTabRadius = 8.0f;

// One tab: title (elided) + close button. Left click selects, middle click
// closes. Updated in place when its title/state changes.
class TabView : public views::View {
  METADATA_HEADER(TabView, views::View)

 public:
  TabView(TabStripView* strip, size_t index, uintptr_t id)
      : strip_(strip), index_(index), id_(id) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::TLBR(0, 12, 0, 4), /*between_child_spacing=*/6));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    // Spinner shown only while the tab loads (animates only while running).
    throbber_ = AddChildView(std::make_unique<views::Throbber>(/*diameter=*/14));
    throbber_->SetVisible(false);

    title_ = AddChildView(std::make_unique<views::Label>());
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetElideBehavior(gfx::FADE_TAIL);
    title_->SetAutoColorReadabilityEnabled(false);
    layout->SetFlexForView(title_, 1, /*use_min_size=*/true);

    auto close = style::MakeIconButton(
        base::BindRepeating(&TabView::OnClosePressed, base::Unretained(this)),
        vector_icons::kCloseIcon, u"Close tab (Ctrl+W)",
        /*icon_size=*/16, /*button_size=*/24);
    close_ = AddChildView(std::move(close));
  }

  uintptr_t id() const { return id_; }

  void Update(size_t index, const TabInfo& info, bool active) {
    index_ = index;
    std::u16string title = info.title.empty() ? u"New Tab" : info.title;
    if (info.loading != throbber_->GetVisible()) {
      throbber_->SetVisible(info.loading);
      info.loading ? throbber_->Start() : throbber_->Stop();
    }
    if (title_->GetText() != title) {
      title_->SetText(title);
      title_->SetTooltipText(title);
    }
    if (active_ != active || paired_ != info.paired || first_update_) {
      active_ = active;
      paired_ = info.paired;
      first_update_ = false;
      title_->SetEnabledColor(active || paired_ ? style::kText
                                                : style::kTextMuted);
      UpdateBackground();
    }
  }

  // Closing: drop the close button and ignore input while the tab shrinks.
  void SetClosing() {
    close_->SetVisible(false);
    SetCanProcessEventsWithinSubtree(false);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (event.IsOnlyMiddleMouseButton()) {
      strip_->PostClose(index_);
    } else if (event.IsOnlyLeftMouseButton()) {
      strip_->PostSelect(index_);
    }
    return true;
  }
  void OnMouseEntered(const ui::MouseEvent&) override {
    hovered_ = true;
    UpdateBackground();
  }
  void OnMouseExited(const ui::MouseEvent&) override {
    hovered_ = false;
    UpdateBackground();
  }

 private:
  void OnClosePressed() { strip_->PostClose(index_); }

  void UpdateBackground() {
    const style::Palette& p = strip_->palette();
    // The other half of a split reads as "also open" (between idle and
    // active).
    SkColor color = active_                 ? p.toolbar
                    : paired_ || hovered_   ? p.tab_hover
                                            : p.tab_idle;
    // Rounded top, square bottom: the active tab flows into the toolbar.
    SetBackground(views::CreateRoundedRectBackground(
        color, /*top_radius=*/kTabRadius, /*bottom_radius=*/0.0f));
  }

  raw_ptr<TabStripView> strip_;
  size_t index_;
  const uintptr_t id_;  // the tab this view belongs to, for its whole life
  raw_ptr<views::Throbber> throbber_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::ImageButton> close_ = nullptr;
  bool active_ = false;
  bool hovered_ = false;
  bool paired_ = false;
  bool first_update_ = true;
};

BEGIN_METADATA(TabView)
END_METADATA

}  // namespace

TabStripView::TabStripView(TabStripDelegate* delegate, bool is_private)
    : delegate_(delegate),
      palette_(is_private ? style::kPrivatePalette : style::kNormalPalette) {
  SetBackground(views::CreateSolidBackground(palette_.frame));
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::TLBR(6, 8, 0, 8),
      /*between_child_spacing=*/4));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kEnd);

  auto container = std::make_unique<views::View>();
  container->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      /*between_child_spacing=*/2));
  tabs_container_ = AddChildView(std::move(container));

  auto new_tab = style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<TabStripView> strip) {
            if (strip) strip->delegate_->NewTab();
          },
          weak_factory_.GetWeakPtr()),
      vector_icons::kAdd2Icon, u"New tab (Ctrl+T)", /*icon_size=*/16,
      /*button_size=*/28);
  new_tab_button_ = AddChildView(std::move(new_tab));

  // Spacer soaks up leftover width so tabs stay at their capped size.
  layout->SetFlexForView(AddChildView(std::make_unique<views::View>()), 1);
  if (is_private) {
    auto* badge = AddChildView(std::make_unique<views::Label>(u"Private"));
    badge->SetAutoColorReadabilityEnabled(false);
    badge->SetEnabledColor(SK_ColorWHITE);
    badge->SetBackground(
        views::CreateRoundedRectBackground(style::kPrivateBadge, 10.0f));
    badge->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(3, 10)));
    badge->SetTooltipText(
        u"Private window: history, cookies and site data are not saved");
  }
  SetPreferredSize(gfx::Size(0, kHeight));
}

TabStripView::~TabStripView() = default;

void TabStripView::SetTabs(const std::vector<TabInfo>& tabs, size_t active) {
  // A single tab that wasn't here before grows in (not the window's first).
  if (!tabs_.empty() && tabs.size() == tabs_.size() + 1) {
    for (const TabInfo& t : tabs) {
      if (IndexOfId(t.id) < 0) {
        opening_id_ = t.id;
        open_animation_.Start();  // restarts if one was already growing
        break;
      }
    }
  }
  tabs_ = tabs;
  // Each tab keeps its own view for its whole life (matched by id, not by
  // position), so per-view state such as "closing" can never leak onto a
  // different tab. Title/loading changes cost a label update, not a rebuild.
  const size_t old_count = tabs_container_->children().size();
  std::vector<TabView*> stale;
  for (views::View* child : tabs_container_->children()) {
    auto* view = static_cast<TabView*>(child);
    if (IndexOfId(view->id()) < 0) stale.push_back(view);
  }
  for (TabView* view : stale) tabs_container_->RemoveChildViewT(view);

  for (size_t i = 0; i < tabs.size(); ++i) {
    TabView* view = nullptr;
    const auto& children = tabs_container_->children();
    for (size_t j = 0; j < children.size(); ++j) {
      auto* candidate = static_cast<TabView*>(children[j]);
      if (candidate->id() == tabs[i].id) {
        view = candidate;
        if (j != i) tabs_container_->ReorderChildView(view, i);
        break;
      }
    }
    if (!view) {
      view = tabs_container_->AddChildViewAt(
          std::make_unique<TabView>(this, i, tabs[i].id), i);
    }
    view->Update(i, tabs[i], i == active);
  }
  if (old_count != tabs.size()) UpdateTabWidths();
}

void TabStripView::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  if (previous_bounds.width() != width()) UpdateTabWidths();
}

void TabStripView::UpdateTabWidths() {
  const size_t n = tabs_container_->children().size();
  if (n == 0) return;
  const int spacing = 2 * static_cast<int>(n - 1);
  const int available = width() - GetInsets().width() - 16 /*margins*/ -
                        new_tab_button_->GetPreferredSize().width() - 8 -
                        spacing;
  tab_width_ = width() == 0
                   ? kMaxTabWidth
                   : std::clamp(available / static_cast<int>(n), kMinTabWidth,
                                kMaxTabWidth);
  ApplyTabWidths();
}

// Every tab at tab_width_, except one growing in or shrinking out, which gets
// its animated width (ease-out). Neighbours slide because layout follows.
void TabStripView::ApplyTabWidths() {
  const auto& views = tabs_container_->children();
  for (size_t i = 0; i < views.size(); ++i) {
    int w = tab_width_;
    const uintptr_t id = i < tabs_.size() ? tabs_[i].id : 0;
    if (id && id == closing_id_) {
      double t = gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                            close_animation_.GetCurrentValue());
      w = static_cast<int>(closing_start_width_ * (1.0 - t));
    } else if (id && id == opening_id_ && open_animation_.is_animating()) {
      double t = gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                            open_animation_.GetCurrentValue());
      w = static_cast<int>(tab_width_ * t);
    }
    views[i]->SetPreferredSize(gfx::Size(std::max(w, 0), kHeight - 6));
  }
  InvalidateLayout();
}

void TabStripView::PostSelect(size_t index) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<TabStripView> strip, size_t i) {
                       if (strip) strip->delegate_->SelectTab(i);
                     },
                     weak_factory_.GetWeakPtr(), index));
}

void TabStripView::PostClose(size_t index) {
  // Nothing is destroyed until the animation ends, so this is safe to call
  // from inside a tab view's own event handler.
  AnimateClose(index);
}

void TabStripView::AnimateClose(size_t index) {
  if (index >= tabs_.size()) return;
  uintptr_t id = tabs_[index].id;
  if (id == closing_id_) return;  // already closing this one
  if (tabs_.size() == 1 && !close_animation_.is_animating()) {
    // Last tab: the whole window closes, so don't make it wait for a tab
    // animation. (No views are destroyed synchronously by this.)
    delegate_->CloseTab(index);
    return;
  }
  if (close_animation_.is_animating()) {
    // Another close is in flight. Finishing it removes a tab view, so do it
    // from a fresh task, never from inside a tab's own click handler.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<TabStripView> strip, uintptr_t id) {
                         if (!strip) return;
                         strip->close_animation_.Stop();  // -> FinishClose()
                         int i = strip->IndexOfId(id);
                         if (i >= 0) strip->AnimateClose(static_cast<size_t>(i));
                       },
                       weak_factory_.GetWeakPtr(), id));
    return;
  }
  views::View* tab = tabs_container_->children()[index];
  closing_id_ = id;
  closing_start_width_ = tab->width() > 0 ? tab->width()
                                          : tab->GetPreferredSize().width();
  static_cast<TabView*>(tab)->SetClosing();
  close_animation_.Start();
}

int TabStripView::IndexOfId(uintptr_t id) const {
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i].id == id) return static_cast<int>(i);
  }
  return -1;
}

void TabStripView::AnimationProgressed(const gfx::Animation* animation) {
  ApplyTabWidths();
}

void TabStripView::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &close_animation_) {
    FinishClose();
  } else {
    opening_id_ = 0;
    ApplyTabWidths();  // settle at full width
  }
}

void TabStripView::AnimationCanceled(const gfx::Animation* animation) {
  AnimationEnded(animation);
}

void TabStripView::FinishClose() {
  uintptr_t id = std::exchange(closing_id_, 0);
  int i = IndexOfId(id);
  if (i >= 0) delegate_->CloseTab(static_cast<size_t>(i));
}

BEGIN_METADATA(TabStripView)
END_METADATA

}  // namespace velocity
