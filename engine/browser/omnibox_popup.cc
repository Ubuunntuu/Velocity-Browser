#include "velocity/browser/omnibox_popup.h"

#include <utility>

#include "components/vector_icons/vector_icons.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "velocity/browser/ui_style.h"
#include "velocity/browser/velocity_icons.h"

namespace velocity {

namespace {

constexpr int kRowHeight = 36;
constexpr int kPadding = 6;
constexpr SkColor kSelected = SkColorSetRGB(0x2c, 0x30, 0x3c);
constexpr SkColor kHover = SkColorSetRGB(0x26, 0x29, 0x33);

// One suggestion: icon, title (or the typed text), then the address dimmed.
class RowView : public views::Button {
  METADATA_HEADER(RowView, views::Button)

 public:
  RowView(PressedCallback callback,
          const Suggestion& s,
          const std::u16string& engine_name)
      : views::Button(std::move(callback)) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(0, 12), 12));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    SetPreferredSize(gfx::Size(0, kRowHeight));
    SetFocusBehavior(FocusBehavior::NEVER);  // focus stays in the address bar
    const gfx::VectorIcon* icon = &vector_icons::kSearchIcon;
    std::u16string main, secondary;
    switch (s.kind) {
      case Suggestion::Kind::kSearch:
      case Suggestion::Kind::kSearchSuggestion:
        main = s.display_url;
        secondary = u"Search " + engine_name;
        break;
      case Suggestion::Kind::kWhatYouTyped:
        icon = &vector_icons::kGlobeIcon;
        main = s.display_url;
        secondary = s.title;
        break;
      case Suggestion::Kind::kHistory:
        icon = &vector_icons::kHistoryIcon;
        main = s.title.empty() ? s.display_url : s.title;
        secondary = s.title.empty() ? std::u16string() : s.display_url;
        break;
      case Suggestion::Kind::kBookmark:
        icon = &icons::kStarSolid;
        main = s.title.empty() ? s.display_url : s.title;
        secondary = s.title.empty() ? std::u16string() : s.display_url;
        break;
    }
    AddChildView(std::make_unique<views::ImageView>(
        ui::ImageModel::FromVectorIcon(*icon, style::kTextMuted, 16)));
    auto* title = AddChildView(std::make_unique<views::Label>(main));
    title->SetEnabledColor(style::kText);
    title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title->SetElideBehavior(gfx::ELIDE_TAIL);
    // Page-supplied titles are shown as plain text, never markup.
    if (!secondary.empty()) {
      auto* url = AddChildView(std::make_unique<views::Label>(u"— " + secondary));
      url->SetEnabledColor(style::kTextMuted);
      url->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      url->SetElideBehavior(gfx::ELIDE_TAIL);
      layout->SetFlexForView(url, 1);
    } else {
      layout->SetFlexForView(title, 1);
    }
  }

  void SetSelected(bool selected) {
    selected_ = selected;
    UpdateBackground();
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdateBackground();
  }

 private:
  void UpdateBackground() {
    const SkColor color = selected_                      ? kSelected
                          : GetState() == STATE_HOVERED ? kHover
                                                        : SK_ColorTRANSPARENT;
    SetBackground(color == SK_ColorTRANSPARENT
                      ? nullptr
                      : views::CreateRoundedRectBackground(color, 6));
  }

  bool selected_ = false;
};

BEGIN_METADATA(RowView)
END_METADATA

}  // namespace

OmniboxPopup::OmniboxPopup(views::Widget* parent, OpenCallback on_open)
    : parent_(parent), on_open_(std::move(on_open)) {}

OmniboxPopup::~OmniboxPopup() = default;

bool OmniboxPopup::IsOpen() const {
  return widget_ && widget_->IsVisible();
}

void OmniboxPopup::Show(const std::vector<Suggestion>& rows,
                        size_t selected,
                        const gfx::Rect& anchor_in_screen,
                        const std::u16string& search_engine_name) {
  if (rows.empty()) {
    Hide();
    return;
  }
  rows_ = rows;
  selected_ = std::min(selected, rows_.size() - 1);
  if (!widget_) {
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_POPUP);
    params.parent = parent_->GetNativeView();
    params.activatable = views::Widget::InitParams::Activatable::kNo;
    params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
    params.name = "VelocityOmniboxPopup";
    widget_->Init(std::move(params));
    auto contents = std::make_unique<views::View>();
    contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(kPadding), 0));
    contents->SetBackground(
        views::CreateRoundedRectBackground(style::kToolbar, 10));
    list_ = widget_->SetContentsView(std::move(contents));
  }
  Rebuild(search_engine_name);
  const int height =
      static_cast<int>(rows_.size()) * kRowHeight + 2 * kPadding;
  widget_->SetBounds(gfx::Rect(anchor_in_screen.x(), anchor_in_screen.bottom() + 4,
                               anchor_in_screen.width(), height));
  if (!widget_->IsVisible()) widget_->ShowInactive();
}

void OmniboxPopup::Rebuild(const std::u16string& search_engine_name) {
  list_->RemoveAllChildViews();
  for (size_t i = 0; i < rows_.size(); ++i) {
    auto* row = list_->AddChildView(std::make_unique<RowView>(
        base::BindRepeating(
            [](OmniboxPopup* popup, size_t i) { popup->on_open_.Run(i); },
            base::Unretained(this), i),
        rows_[i], search_engine_name));
    row->SetSelected(i == selected_);
  }
}

void OmniboxPopup::SetSelected(size_t selected) {
  if (!list_ || selected >= rows_.size()) return;
  selected_ = selected;
  const auto& children = list_->children();
  for (size_t i = 0; i < children.size(); ++i)
    static_cast<RowView*>(children[i].get())->SetSelected(i == selected_);
}

void OmniboxPopup::Hide() {
  if (widget_) widget_->Hide();
  rows_.clear();
  selected_ = 0;
}

}  // namespace velocity
