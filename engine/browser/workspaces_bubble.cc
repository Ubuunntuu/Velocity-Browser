#include "velocity/browser/workspaces_bubble.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/font.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/painter.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "velocity/browser/ui_style.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

namespace {

constexpr int kWidth = 300;

// Close the bubble, then act once the click has unwound (switching
// workspaces rebuilds the tab strip the bubble is anchored to).
void CloseThen(views::View* in_bubble, base::OnceClosure action) {
  if (views::Widget* w = in_bubble->GetWidget()) w->Close();
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, std::move(action));
}

class WorkspaceRow : public views::Button, public views::TextfieldController {
  METADATA_HEADER(WorkspaceRow, views::Button)

 public:
  WorkspaceRow(base::WeakPtr<VelocityWindow> window,
               size_t index,
               const VelocityWindow::WorkspaceInfo& info,
               bool can_delete)
      : views::Button(base::BindRepeating(&WorkspaceRow::OnPressed,
                                          base::Unretained(this))),
        window_(window),
        index_(index),
        name_(base::UTF8ToUTF16(info.name)) {
    layout_ = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(6, 16),
        /*between_child_spacing=*/10));
    layout_->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    auto* dot = AddChildView(std::make_unique<views::View>());
    dot->SetPreferredSize(gfx::Size(10, 10));
    dot->SetBackground(views::CreateRoundedRectBackground(info.color, 5.0f));

    label_ = AddChildView(std::make_unique<views::Label>(name_));
    label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label_->SetElideBehavior(gfx::ELIDE_TAIL);
    if (info.current) {
      label_->SetFontList(
          label_->font_list().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
    }
    layout_->SetFlexForView(label_, 1);

    std::u16string count = base::NumberToString16(info.tab_count) +
                           (info.tab_count == 1 ? u" tab" : u" tabs");
    AddChildView(std::make_unique<views::Label>(count))
        ->SetEnabledColor(style::kTextMuted);

    auto* rename = AddChildView(style::MakeTextButton(
        base::BindRepeating(&WorkspaceRow::StartRename,
                            base::Unretained(this)),
        u"✎"));
    rename->SetTooltipText(u"Rename");
    rename->GetViewAccessibility().SetName(u"Rename " + name_);

    if (can_delete) {
      delete_ = AddChildView(style::MakeTextButton(
          base::BindRepeating(&WorkspaceRow::OnDelete, base::Unretained(this)),
          u"×"));
      delete_->SetTooltipText(u"Delete workspace (its tabs can be reopened "
                              u"with Ctrl+Shift+T)");
      delete_->GetViewAccessibility().SetName(u"Delete " + name_);
    }
    SetTooltipText(info.current ? u"" : u"Switch to " + name_);
    GetViewAccessibility().SetName(name_ + u", " + count);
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

  // views::TextfieldController: Enter saves, Escape cancels.
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() != ui::EventType::kKeyPressed) return false;
    if (event.key_code() == ui::VKEY_RETURN) {
      std::string name = base::UTF16ToUTF8(sender->GetText());
      CloseThen(this, base::BindOnce(
                          [](base::WeakPtr<VelocityWindow> w, size_t i,
                             std::string name) {
                            if (w) w->RenameWorkspace(i, name);
                          },
                          window_, index_, name));
      return true;
    }
    if (event.key_code() == ui::VKEY_ESCAPE) {
      if (GetWidget()) GetWidget()->Close();
      return true;
    }
    return false;
  }

 private:
  void OnPressed() {
    if (editor_) return;  // typing a new name
    CloseThen(this, base::BindOnce(
                        [](base::WeakPtr<VelocityWindow> w, size_t i) {
                          if (w) w->SwitchWorkspace(i);
                        },
                        window_, index_));
  }

  void StartRename() {
    if (editor_) return;
    label_->SetVisible(false);
    editor_ = AddChildViewAt(std::make_unique<views::Textfield>(),
                             GetIndexOf(label_).value());
    editor_->SetText(name_);
    editor_->SelectAll(false);
    editor_->set_controller(this);
    editor_->GetViewAccessibility().SetName(u"Workspace name");
    layout_->SetFlexForView(editor_, 1);
    InvalidateLayout();
    editor_->RequestFocus();
  }

  // Deleting closes its tabs: first click arms, second click deletes.
  void OnDelete() {
    if (!delete_armed_) {
      delete_armed_ = true;
      delete_->SetText(u"Delete?");
      PreferredSizeChanged();
      return;
    }
    CloseThen(this, base::BindOnce(
                        [](base::WeakPtr<VelocityWindow> w, size_t i) {
                          if (w) w->DeleteWorkspace(i);
                        },
                        window_, index_));
  }

  base::WeakPtr<VelocityWindow> window_;
  size_t index_;
  std::u16string name_;
  raw_ptr<views::BoxLayout> layout_ = nullptr;
  raw_ptr<views::Label> label_ = nullptr;
  raw_ptr<views::Textfield> editor_ = nullptr;
  raw_ptr<views::LabelButton> delete_ = nullptr;
  bool delete_armed_ = false;
};

BEGIN_METADATA(WorkspaceRow)
END_METADATA

}  // namespace

views::View* ShowWorkspacesBubble(views::View* anchor,
                          base::WeakPtr<VelocityWindow> window) {
  if (!window) return nullptr;
  const auto workspaces = window->GetWorkspaces();

  auto contents = std::make_unique<views::View>();
  contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 0)));
  auto* title =
      contents->AddChildView(std::make_unique<views::Label>(u"Workspaces"));
  title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(4, 16, 6, 16)));
  title->SetFontList(title->font_list().DeriveWithSizeDelta(2).DeriveWithWeight(
      gfx::Font::Weight::SEMIBOLD));
  for (size_t i = 0; i < workspaces.size(); ++i) {
    contents->AddChildView(std::make_unique<WorkspaceRow>(
        window, i, workspaces[i], /*can_delete=*/workspaces.size() > 1));
  }
  contents->AddChildView(std::make_unique<views::Separator>())
      ->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 0)));
  auto* add = contents->AddChildView(
      style::MakeTextButton({}, u"New workspace   Ctrl+Alt+N"));
  add->SetCallback(base::BindRepeating(
      [](views::View* self, base::WeakPtr<VelocityWindow> w) {
        CloseThen(self, base::BindOnce(
                            [](base::WeakPtr<VelocityWindow> w) {
                              if (w) w->NewWorkspace();
                            },
                            w));
      },
      add, window));
  add->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  add->SetProperty(views::kMarginsKey, gfx::Insets::VH(0, 4));

  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_RIGHT);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_margins(gfx::Insets());
  delegate->set_fixed_width(kWidth);
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(u"Workspaces");
  views::View* view = delegate->SetContentsView(std::move(contents));
  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(delegate), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
  return view;
}

}  // namespace velocity
