#include "velocity/browser/tab_strip_view.h"

#include <algorithm>
#include <memory>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"

namespace velocity {

namespace {
constexpr SkColor kStripBg = SkColorSetRGB(0x14, 0x15, 0x1a);
constexpr SkColor kActiveTab = SkColorSetRGB(0x1e, 0x20, 0x28);  // = toolbar
constexpr SkColor kInactiveTab = SkColorSetRGB(0x19, 0x1a, 0x21);
constexpr SkColor kActiveText = SkColorSetRGB(0xe6, 0xe8, 0xef);
constexpr SkColor kInactiveText = SkColorSetRGB(0x8a, 0x8f, 0xa0);

// One tab: title (elided) + close button. Left click selects, middle click
// closes, like every mainstream browser.
class TabView : public views::View {
  METADATA_HEADER(TabView, views::View)

 public:
  TabView(TabStripView* strip, size_t index, const TabInfo& info, bool active)
      : strip_(strip), index_(index) {
    SetBackground(views::CreateRoundedRectBackground(
        active ? kActiveTab : kInactiveTab, 6));
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::TLBR(0, 10, 0, 2), /*between_child_spacing=*/4));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    std::u16string title = info.title.empty() ? u"New Tab" : info.title;
    if (info.loading) title = u"◌ " + title;
    auto* label = AddChildView(std::make_unique<views::Label>(title));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetElideBehavior(gfx::ELIDE_TAIL);
    label->SetAutoColorReadabilityEnabled(false);
    label->SetEnabledColor(active ? kActiveText : kInactiveText);
    label->SetTooltipText(title);
    layout->SetFlexForView(label, 1, /*use_min_size=*/true);

    auto* close = AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(&TabStripView::PostClose,
                            base::Unretained(strip_.get()), index_),
        u"×"));
    close->SetEnabledTextColors(active ? kActiveText : kInactiveText);
    close->SetAccessibleName(u"Close tab");
    close->SetTooltipText(u"Close tab (Ctrl+W)");
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (event.IsOnlyMiddleMouseButton()) {
      strip_->PostClose(index_);
    } else if (event.IsOnlyLeftMouseButton()) {
      strip_->PostSelect(index_);
    }
    return true;
  }

 private:
  raw_ptr<TabStripView> strip_;
  size_t index_;
};

BEGIN_METADATA(TabView)
END_METADATA

}  // namespace

TabStripView::TabStripView(TabStripDelegate* delegate) : delegate_(delegate) {
  SetBackground(views::CreateSolidBackground(kStripBg));
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::TLBR(4, 6, 0, 6),
      /*between_child_spacing=*/4));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  auto container = std::make_unique<views::View>();
  container->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      /*between_child_spacing=*/2));
  tabs_container_ = AddChildView(std::move(container));

  new_tab_button_ = AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(
          [](base::WeakPtr<TabStripView> strip) {
            if (strip) strip->delegate_->NewTab();
          },
          weak_factory_.GetWeakPtr()),
      u"+"));
  new_tab_button_->SetEnabledTextColors(kActiveText);
  new_tab_button_->SetAccessibleName(u"New tab");
  new_tab_button_->SetTooltipText(u"New tab (Ctrl+T)");

  // Spacer soaks up leftover width so tabs stay at their capped size.
  layout->SetFlexForView(AddChildView(std::make_unique<views::View>()), 1);
  SetPreferredSize(gfx::Size(0, kHeight));
}

TabStripView::~TabStripView() = default;

void TabStripView::SetTabs(const std::vector<TabInfo>& tabs, size_t active) {
  tabs_container_->RemoveAllChildViews();
  for (size_t i = 0; i < tabs.size(); ++i) {
    tabs_container_->AddChildView(
        std::make_unique<TabView>(this, i, tabs[i], i == active));
  }
  UpdateTabWidths();
}

void TabStripView::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  UpdateTabWidths();
}

void TabStripView::UpdateTabWidths() {
  const size_t n = tabs_container_->children().size();
  if (n == 0) return;
  const int spacing = 2 * static_cast<int>(n - 1);
  const int available = width() - GetInsets().width() - 12 /*margins*/ -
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
