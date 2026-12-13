#include "velocity/browser/ui_style.h"

#include "base/i18n/case_conversion.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/font.h"
#include "ui/views/controls/label.h"
#include "ui/views/style/typography.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/animation/ink_drop_host.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/highlight_path_generator.h"

namespace velocity::style {

void SetButtonIcon(views::ImageButton* button,
                   const gfx::VectorIcon& icon,
                   SkColor color,
                   int icon_size) {
  button->SetImageModel(views::Button::STATE_NORMAL,
                        ui::ImageModel::FromVectorIcon(icon, color, icon_size));
  button->SetImageModel(
      views::Button::STATE_DISABLED,
      ui::ImageModel::FromVectorIcon(icon, kIconDisabled, icon_size));
}

namespace {

// Icon button whose hover/pressed feedback is a plain circle background set
// directly from the button state: no ink-drop layer, no animation, so it can
// never be left half-faded on screen.
class IconButton : public views::ImageButton {
  METADATA_HEADER(IconButton, views::ImageButton)

 public:
  IconButton(PressedCallback callback, int size)
      : views::ImageButton(std::move(callback)), radius_(size / 2.0f) {}

 protected:
  void StateChanged(ButtonState old_state) override {
    views::ImageButton::StateChanged(old_state);
    switch (GetState()) {
      case STATE_HOVERED:
        SetBackground(views::CreateRoundedRectBackground(kHover, radius_));
        break;
      case STATE_PRESSED:
        SetBackground(views::CreateRoundedRectBackground(kPressed, radius_));
        break;
      default:
        SetBackground(nullptr);
    }
  }

 private:
  static constexpr SkColor kHover = SkColorSetARGB(0x1f, 0xff, 0xff, 0xff);
  static constexpr SkColor kPressed = SkColorSetARGB(0x33, 0xff, 0xff, 0xff);
  float radius_;
};

BEGIN_METADATA(IconButton)
END_METADATA

constexpr SkColor kHoverFill = SkColorSetARGB(0x1f, 0xff, 0xff, 0xff);
constexpr SkColor kPressedFill = SkColorSetARGB(0x33, 0xff, 0xff, 0xff);

// Label button whose hover/pressed feedback is a pill background set from the
// button state, exactly like IconButton.
class TextButton : public views::LabelButton {
  METADATA_HEADER(TextButton, views::LabelButton)

 public:
  TextButton(PressedCallback callback, const std::u16string& text)
      : views::LabelButton(std::move(callback), text) {}

 protected:
  void StateChanged(ButtonState old_state) override {
    views::LabelButton::StateChanged(old_state);
    // Pill: corner radius = half the height (recomputed on each change so it
    // stays a pill at any size).
    const float radius = height() / 2.0f;
    switch (GetState()) {
      case STATE_HOVERED:
        SetBackground(views::CreateRoundedRectBackground(kHoverFill, radius));
        break;
      case STATE_PRESSED:
        SetBackground(views::CreateRoundedRectBackground(kPressedFill, radius));
        break;
      default:
        SetBackground(nullptr);
    }
  }
};

BEGIN_METADATA(TextButton)
END_METADATA

}  // namespace

std::unique_ptr<views::ImageButton> MakeIconButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    const std::u16string& tooltip,
    int icon_size,
    int button_size) {
  auto button = std::make_unique<IconButton>(std::move(callback), button_size);
  SetButtonIcon(button.get(), icon, kIcon, icon_size);
  button->SetImageHorizontalAlignment(views::ImageButton::ALIGN_CENTER);
  button->SetImageVerticalAlignment(views::ImageButton::ALIGN_MIDDLE);
  button->SetPreferredSize(gfx::Size(button_size, button_size));
  button->SetTooltipText(tooltip);
  button->GetViewAccessibility().SetName(tooltip);
  views::InkDrop::Get(button.get())
      ->SetMode(views::InkDropHost::InkDropMode::OFF);
  // Keyboard-focus ring follows the same circle.
  views::InstallCircleHighlightPathGenerator(button.get());
  // Like Chrome's toolbar buttons: a mouse click must not move keyboard focus
  // onto the button (clicking Reload should not pull focus out of the page).
  // Every action also has a keyboard shortcut; screen readers can still
  // focus the buttons.
  button->SetFocusBehavior(views::View::FocusBehavior::ACCESSIBLE_ONLY);
  return button;
}

std::unique_ptr<views::LabelButton> MakeTextButton(
    views::Button::PressedCallback callback,
    const std::u16string& text) {
  auto button = std::make_unique<TextButton>(std::move(callback), text);
  button->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(5, 12)));
  button->SetEnabledTextColors(kText);
  views::InkDrop::Get(button.get())
      ->SetMode(views::InkDropHost::InkDropMode::OFF);
  button->SetFocusBehavior(views::View::FocusBehavior::ACCESSIBLE_ONLY);
  return button;
}

std::unique_ptr<views::LabelButton> MakeAvatarButton(
    views::Button::PressedCallback callback,
    int size) {
  auto button = std::make_unique<views::LabelButton>(std::move(callback));
  button->SetPreferredSize(gfx::Size(size, size));
  button->SetMinSize(gfx::Size(size, size));
  button->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  button->SetBorder(nullptr);
  button->SetEnabledTextColors(SK_ColorWHITE);
  button->SetTextColor(views::Button::STATE_HOVERED, SK_ColorWHITE);
  button->SetTextColor(views::Button::STATE_PRESSED, SK_ColorWHITE);
  button->SetLabelStyle(views::style::STYLE_EMPHASIZED);  // bold initial
  views::InkDrop::Get(button.get())
      ->SetMode(views::InkDropHost::InkDropMode::OFF);
  button->SetFocusBehavior(views::View::FocusBehavior::ACCESSIBLE_ONLY);
  return button;
}

void SetAvatar(views::LabelButton* avatar,
               const std::u16string& name,
               SkColor color) {
  std::u16string initial = name.empty() ? u"?" : name.substr(0, 1);
  avatar->SetText(base::i18n::ToUpper(initial));
  const int size = avatar->GetPreferredSize().width();
  avatar->SetBackground(
      views::CreateRoundedRectBackground(color, size / 2.0f));
}

void SetButtonEnabled(views::Button* button, bool enabled) {
  // Disabling also leaves STATE_HOVERED/PRESSED, which clears the circle.
  if (button->GetEnabled() != enabled) button->SetEnabled(enabled);
}

void ClearHover(views::View* root) {
  if (!root || !root->GetVisible()) return;
  if (auto* button = views::Button::AsButton(root)) {
    if (button->GetState() == views::Button::STATE_HOVERED)
      button->SetState(views::Button::STATE_NORMAL);
    // Buttons that still use ink drops (e.g. bookmark bar LabelButtons)
    // track hover separately from button state.
    views::InkDropHost* host = views::InkDrop::Get(button);
    if (host && host->HasInkDrop()) host->GetInkDrop()->SetHovered(false);
  }
  for (views::View* child : root->children()) ClearHover(child);
}

}  // namespace velocity::style
