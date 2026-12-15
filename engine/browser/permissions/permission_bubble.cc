#include "velocity/browser/permissions/permission_bubble.h"

#include <memory>
#include <string>
#include <utility>
#include <variant>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_uma_constants.h"
#include "components/permissions/resolvers/permission_prompt_options.h"
#include "components/url_formatter/elide_url.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/font.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "url/origin.h"
#include "velocity/browser/ui_style.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

namespace {

constexpr int kWidth = 340;

PromptOptions NoOptions() {
  return PromptOptions(std::monostate());
}

views::LabelButton* AddButton(views::View* row,
                              const std::u16string& text,
                              bool primary,
                              base::RepeatingClosure pressed) {
  auto* b = row->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating([](base::RepeatingClosure p) { p.Run(); },
                          std::move(pressed)),
      text));
  b->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 14)));
  b->SetBackground(views::CreateRoundedRectBackground(
      primary ? style::kAccent : SkColorSetRGB(0x2a, 0x2d, 0x38), 8));
  b->SetEnabledTextColors(primary ? SK_ColorWHITE : style::kText);
  b->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  return b;
}

}  // namespace

PermissionBubble::PermissionBubble(content::WebContents* contents,
                                   Delegate* delegate)
    : delegate_(delegate) {
  VelocityWindow* window = VelocityWindow::ForContents(contents);
  views::View* anchor = window ? window->permission_anchor() : nullptr;
  if (!anchor) return;  // not in a window (yet): the manager retries later

  // The origin, not the page title: titles are chosen by the page.
  const std::u16string who = url_formatter::FormatOriginForSecurityDisplay(
      url::Origin::Create(delegate->GetRequestingOrigin()),
      url_formatter::SchemeDisplay::OMIT_HTTP_AND_HTTPS);

  auto contents_view = std::make_unique<views::View>();
  contents_view->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(14, 16), 6));
  auto* title = contents_view->AddChildView(
      std::make_unique<views::Label>(who + u" wants to"));
  title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title->SetElideBehavior(gfx::ELIDE_HEAD);
  title->SetFontList(title->font_list().DeriveWithSizeDelta(2).DeriveWithWeight(
      gfx::Font::Weight::SEMIBOLD));
  for (const auto& request : delegate->Requests()) {
    auto* line = contents_view->AddChildView(std::make_unique<views::Label>(
        u"•  " + request->GetMessageTextFragment()));
    line->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    line->SetMultiLine(true);
    line->SizeToFit(kWidth - 32);
  }
  auto* row = contents_view->AddChildView(std::make_unique<views::View>());
  auto* row_layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::TLBR(8, 0, 0, 0),
      8));
  row_layout->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kEnd);
  auto weak = weak_factory_.GetWeakPtr();
  auto choose = [](base::WeakPtr<PermissionBubble> b, Choice c) {
    if (b) b->Decide(c);
  };
  AddButton(row, u"Block", false, base::BindRepeating(choose, weak, Choice::kBlock));
  AddButton(row, u"Allow this time", false,
            base::BindRepeating(choose, weak, Choice::kAllowOnce));
  AddButton(row, u"Allow", true, base::BindRepeating(choose, weak, Choice::kAllow));

  auto bubble = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_LEFT);
  bubble->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  bubble->set_margins(gfx::Insets());
  bubble->set_fixed_width(kWidth);
  bubble->SetShowCloseButton(false);
  bubble->SetShowTitle(false);
  bubble->SetAccessibleTitle(who + u" wants permission");
  bubble->SetContentsView(std::move(contents_view));
  widget_ = views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(bubble), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
  widget_->AddObserver(this);
  widget_->Show();
}

PermissionBubble::~PermissionBubble() {
  if (widget_) {
    widget_->RemoveObserver(this);
    widget_->Close();  // the manager is done with us: no Dismiss
    widget_ = nullptr;
  }
}

void PermissionBubble::Decide(Choice choice) {
  if (decided_) return;
  decided_ = true;
  switch (choice) {
    case Choice::kAllow:
      delegate_->Accept(NoOptions());
      break;
    case Choice::kAllowOnce:
      delegate_->AcceptThisTime(NoOptions());
      break;
    case Choice::kBlock:
      delegate_->Deny(NoOptions());
      break;
  }
  // The manager destroys this prompt (and so the bubble) in response.
}

void PermissionBubble::OnWidgetDestroying(views::Widget* widget) {
  widget->RemoveObserver(this);
  widget_ = nullptr;
  if (!decided_) {
    decided_ = true;
    delegate_->Dismiss(NoOptions());  // closed without choosing (Esc, click away)
  }
}

bool PermissionBubble::UpdateAnchor() {
  return widget_ != nullptr;
}

permissions::PermissionPrompt::TabSwitchingBehavior
PermissionBubble::GetTabSwitchingBehavior() {
  return kDestroyPromptButKeepRequestPending;  // shown again on return
}

permissions::PermissionPromptDisposition
PermissionBubble::GetPromptDisposition() const {
  return permissions::PermissionPromptDisposition::ANCHORED_BUBBLE;
}

bool PermissionBubble::IsAskPrompt() const {
  return true;
}

std::optional<gfx::Rect> PermissionBubble::GetViewBoundsInScreen() const {
  if (!widget_) return std::nullopt;
  return widget_->GetWindowBoundsInScreen();
}

std::vector<permissions::ElementAnchoredBubbleVariant>
PermissionBubble::GetPromptVariants() const {
  return {};
}

std::optional<permissions::feature_params::PermissionElementPromptPosition>
PermissionBubble::GetPromptPosition() const {
  return std::nullopt;
}

}  // namespace velocity
