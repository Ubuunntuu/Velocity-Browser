#ifndef VELOCITY_BROWSER_UI_STYLE_H_
#define VELOCITY_BROWSER_UI_STYLE_H_

#include <memory>
#include <string>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/views/controls/button/button.h"

namespace gfx { struct VectorIcon; }
namespace views {
class ImageButton;
class LabelButton;
}  // namespace views

// One place for VELOCITY's window chrome colors and sizes.
namespace velocity::style {

inline constexpr SkColor kFrame = SkColorSetRGB(0x14, 0x15, 0x1a);     // tab strip
inline constexpr SkColor kToolbar = SkColorSetRGB(0x1f, 0x21, 0x29);   // = active tab
inline constexpr SkColor kTabIdle = SkColorSetRGB(0x14, 0x15, 0x1a);
inline constexpr SkColor kTabHover = SkColorSetRGB(0x1a, 0x1c, 0x23);
inline constexpr SkColor kText = SkColorSetRGB(0xe6, 0xe8, 0xef);
inline constexpr SkColor kTextMuted = SkColorSetRGB(0x9a, 0x9f, 0xb0);
inline constexpr SkColor kIcon = SkColorSetRGB(0xc8, 0xcb, 0xd6);
inline constexpr SkColor kIconDisabled = SkColorSetRGB(0x4a, 0x4e, 0x5c);
inline constexpr SkColor kAccent = SkColorSetRGB(0x3d, 0x8b, 0xff);

// Window chrome colors; private windows get a purple tint so they are
// unmistakable at a glance.
struct Palette {
  SkColor frame;      // tab strip / window background
  SkColor toolbar;    // toolbar, bookmarks bar, active tab
  SkColor tab_idle;
  SkColor tab_hover;
};
inline constexpr Palette kNormalPalette = {kFrame, kToolbar, kTabIdle,
                                           kTabHover};
inline constexpr Palette kPrivatePalette = {
    SkColorSetRGB(0x1a, 0x14, 0x29), SkColorSetRGB(0x2b, 0x21, 0x45),
    SkColorSetRGB(0x1a, 0x14, 0x29), SkColorSetRGB(0x22, 0x1a, 0x36)};
inline constexpr SkColor kPrivateBadge = SkColorSetRGB(0x7b, 0x5c, 0xd6);

inline constexpr int kIconSize = 18;
inline constexpr int kButtonSize = 32;

// Round, icon-only button with a hover/press highlight.
std::unique_ptr<views::ImageButton> MakeIconButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    const std::u16string& tooltip,
    int icon_size = kIconSize,
    int button_size = kButtonSize);

// Text button with the same feedback as icon buttons: a gray pill behind
// the label on hover (brighter while pressed), no ink-drop animation, and no
// focus steal on click.
std::unique_ptr<views::LabelButton> MakeTextButton(
    views::Button::PressedCallback callback,
    const std::u16string& text);

// Round avatar: the profile's initial on its color.
std::unique_ptr<views::LabelButton> MakeAvatarButton(
    views::Button::PressedCallback callback,
    int size = 26);
void SetAvatar(views::LabelButton* avatar,
               const std::u16string& name,
               SkColor color);

// Swaps the icon (e.g. outline star -> filled star).
void SetButtonIcon(views::ImageButton* button,
                   const gfx::VectorIcon& icon,
                   SkColor color = kIcon,
                   int icon_size = kIconSize);

// SetEnabled() that also clears the hover highlight. A button disabled while
// hovered (e.g. Back after going back to the first page) never gets the
// mouse-exit event, so its highlight would otherwise stay stuck.
void SetButtonEnabled(views::Button* button, bool enabled);

// Returns every button under `root` that is still drawn as hovered to the
// normal state. Used when the mouse moves into the web page: the page is a
// separate native child window, so the toolbar does not always get the
// mouse-exit event and a hover circle would otherwise stay stuck.
void ClearHover(views::View* root);

}  // namespace velocity::style

#endif  // VELOCITY_BROWSER_UI_STYLE_H_
