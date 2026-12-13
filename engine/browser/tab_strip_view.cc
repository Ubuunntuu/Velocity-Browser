#include "velocity/browser/tab_strip_view.h"

#include <algorithm>
#include <memory>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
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
  TabView(TabStripView* strip, size_t index) : strip_(strip), index_(index) {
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
    if (active_ != active || first_update_) {
      active_ = active;
      first_update_ = false;
      title_->SetEnabledColor(active ? style::kText : style::kTextMuted);
      UpdateBackground();
    }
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
    SkColor color = active_    ? style::kToolbar
                    : hovered_ ? style::kTabHover
                               : style::kTabIdle;
    // Rounded top, square bottom: the active tab flows into the toolbar.
    SetBackground(views::CreateRoundedRectBackground(
        color, /*top_radius=*/kTabRadius, /*bottom_radius=*/0.0f));
  }

  raw_ptr<TabStripView> strip_;
  size_t index_;
  raw_ptr<views::Throbber> throbber_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::ImageButton> close_ = nullptr;
  bool active_ = false;
  bool hovered_ = false;
  bool first_update_ = true;
};

BEGIN_METADATA(TabView)
END_METADATA

}  // namespace

TabStripView::TabStripView(TabStripDelegate* delegate) : delegate_(delegate) {
  SetBackground(views::CreateSolidBackground(style::kFrame));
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
  SetPreferredSize(gfx::Size(0, kHeight));
}

TabStripView::~TabStripView() = default;

void TabStripView::SetTabs(const std::vector<TabInfo>& tabs, size_t active) {
  // Reuse existing tab views; only add/remove the difference. Title and
  // loading changes then cost a label update, not a view-tree rebuild.
  const size_t old_count = tabs_container_->children().size();
  for (size_t i = old_count; i > tabs.size(); --i)
    tabs_container_->RemoveChildViewT(tabs_container_->children()[i - 1]);
  for (size_t i = tabs_container_->children().size(); i < tabs.size(); ++i)
    tabs_container_->AddChildView(std::make_unique<TabView>(this, i));
  for (size_t i = 0; i < tabs.size(); ++i) {
    static_cast<TabView*>(tabs_container_->children()[i])
        ->Update(i, tabs[i], i == active);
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
  const int per_tab = width() == 0
                          ? kMaxTabWidth
                          : std::clamp(available / static_cast<int>(n),
                                       kMinTabWidth, kMaxTabWidth);
  for (views::View* tab : tabs_container_->children()) {
    tab->SetPreferredSize(gfx::Size(per_tab, kHeight - 6));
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
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<TabStripView> strip, size_t i) {
                       if (strip) strip->delegate_->CloseTab(i);
                     },
                     weak_factory_.GetWeakPtr(), index));
}

BEGIN_METADATA(TabStripView)
END_METADATA

}  // namespace velocity
