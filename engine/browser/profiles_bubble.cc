#include "velocity/browser/profiles_bubble.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/painter.h"
#include "ui/gfx/font.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/ui_style.h"

namespace velocity {

namespace {

constexpr int kWidth = 280;

// Close the bubble and run `action` after the click unwinds (opening a
// window activates it, which would otherwise close us mid-handler).
void CloseThen(views::View* any_view_in_bubble, base::OnceClosure action) {
  if (views::Widget* w = any_view_in_bubble->GetWidget()) w->Close();
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, std::move(action));
}

// One profile: avatar + name (+ "current" marker). Click switches to it.
class ProfileRow : public views::Button {
  METADATA_HEADER(ProfileRow, views::Button)

 public:
  ProfileRow(const ProfileInfo& info, bool current)
      : views::Button(base::BindRepeating(&ProfileRow::OnPressed,
                                          base::Unretained(this))),
        dir_(info.dir) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(8, 16),
        /*between_child_spacing=*/12));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    std::u16string name = base::UTF8ToUTF16(info.name);
    auto* avatar = AddChildView(style::MakeAvatarButton({}, 24));
    style::SetAvatar(avatar, name, ProfileColor(info.color));
    avatar->SetCanProcessEventsWithinSubtree(false);  // clicks go to the row
    auto* label = AddChildView(std::make_unique<views::Label>(name));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetElideBehavior(gfx::ELIDE_TAIL);
    layout->SetFlexForView(label, 1);
    if (current) {
      auto* here = AddChildView(std::make_unique<views::Label>(u"This window"));
      here->SetEnabledColor(style::kTextMuted);
    }
    SetTooltipText(current ? u"" : u"Switch to " + name);
    GetViewAccessibility().SetName(name);
  }

 protected:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    SetBackground(lit ? views::CreateBackgroundFromPainter(
                            views::Painter::CreateSolidRoundRectPainter(
                                SkColorSetARGB(0x18, 0xff, 0xff, 0xff), 8.0f,
                                gfx::Insets::VH(2, 8)))
                      : nullptr);
  }

 private:
  void OnPressed() {
    CloseThen(this, base::BindOnce(
                        [](std::string dir) {
                          if (auto* pm = ProfileManager::Get())
                            pm->OpenProfile(dir);
                        },
                        dir_));
  }
  std::string dir_;
};

BEGIN_METADATA(ProfileRow)
END_METADATA

}  // namespace

views::View* ShowProfilesBubble(views::View* anchor,
                        content::BrowserContext* current,
                        base::RepeatingClosure open_manage_page) {
  ProfileManager* pm = ProfileManager::Get();
  if (!pm) return nullptr;
  const ProfileInfo* current_info = pm->InfoFor(current);

  auto contents = std::make_unique<views::View>();
  contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 0)));
  auto* title = contents->AddChildView(std::make_unique<views::Label>(u"Profiles"));
  title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(4, 16, 6, 16)));
  title->SetFontList(title->font_list().DeriveWithSizeDelta(2).DeriveWithWeight(
      gfx::Font::Weight::SEMIBOLD));
  for (const ProfileInfo& info : pm->profiles()) {
    contents->AddChildView(std::make_unique<ProfileRow>(
        info, current_info && current_info->dir == info.dir));
  }
  contents->AddChildView(std::make_unique<views::Separator>())
      ->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 0)));

  auto* add = contents->AddChildView(style::MakeTextButton({}, u"Add profile"));
  add->SetCallback(base::BindRepeating(
      [](views::View* self) {
        CloseThen(self, base::BindOnce([] {
                    if (auto* pm = ProfileManager::Get())
                      pm->OpenProfile(pm->CreateProfile(""));
                  }));
      },
      add));
  auto* manage =
      contents->AddChildView(style::MakeTextButton({}, u"Manage profiles"));
  manage->SetCallback(base::BindRepeating(
      [](views::View* self, base::RepeatingClosure open) {
        CloseThen(self, open);
      },
      manage, std::move(open_manage_page)));
  for (views::LabelButton* b : {add, manage}) {
    b->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    b->SetProperty(views::kMarginsKey, gfx::Insets::VH(0, 4));
  }

  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_RIGHT);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_margins(gfx::Insets());
  delegate->set_fixed_width(kWidth);
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(u"Profiles");
  views::View* view = delegate->SetContentsView(std::move(contents));
  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(delegate), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
  return view;
}

}  // namespace velocity
