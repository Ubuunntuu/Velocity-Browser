#include "velocity/browser/privacy_bubble.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "components/prefs/pref_service.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/font.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"

namespace velocity {

namespace {
constexpr int kWidth = 300;
}  // namespace

views::View* ShowPrivacyBubble(views::View* anchor,
                               content::BrowserContext* context,
                               const GURL& page,
                               base::RepeatingClosure changed) {
  TrackerBlocker* blocker = TrackerBlocker::Get();
  if (!blocker) return nullptr;
  PrefService* prefs = static_cast<VelocityBrowserContext*>(context)->prefs();
  const bool web_page = page.SchemeIsHTTPOrHTTPS();
  const std::string site = web_page ? TrackerBlocker::SiteFor(page) : "";
  const bool globally_on = prefs->GetBoolean(prefs::kBlockTrackers) ||
                           prefs->GetBoolean(prefs::kBlockAds);

  auto contents = std::make_unique<views::View>();
  contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(14, 16),
      /*between_child_spacing=*/8));

  auto* title = contents->AddChildView(std::make_unique<views::Label>(
      web_page ? base::UTF8ToUTF16(site) : u"Tracker and ad blocking"));
  title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title->SetElideBehavior(gfx::ELIDE_HEAD);
  title->SetFontList(title->font_list().DeriveWithSizeDelta(2).DeriveWithWeight(
      gfx::Font::Weight::SEMIBOLD));

  std::u16string status;
  if (!globally_on) {
    status = u"Tracker and ad blocking are off in Settings › Privacy.";
  } else if (!web_page) {
    status = u"Nothing to block on this page.";
  } else if (blocker->rule_count() == 0) {
    status = u"Getting the tracker list… blocking starts in a moment.";
  }

  if (globally_on && web_page) {
    auto row = std::make_unique<views::View>();
    auto* row_layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 12));
    row_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* label =
        row->AddChildView(std::make_unique<views::Label>(u"Block trackers and ads"));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    row_layout->SetFlexForView(label, 1);
    auto* toggle = row->AddChildView(std::make_unique<views::ToggleButton>());
    toggle->SetIsOn(!blocker->IsAllowedOn(context, site));
    toggle->GetViewAccessibility().SetName(u"Block trackers and ads on " +
                                           base::UTF8ToUTF16(site));
    toggle->SetCallback(base::BindRepeating(
        [](views::ToggleButton* toggle, content::BrowserContext* context,
           std::string site, base::RepeatingClosure changed) {
          if (TrackerBlocker* b = TrackerBlocker::Get())
            b->SetAllowedOn(context, site, /*allowed=*/!toggle->GetIsOn());
          changed.Run();
        },
        toggle, context, site, changed));
    contents->AddChildView(std::move(row));
    if (status.empty()) {
      status =
          u"Stops other companies' scripts and pixels from following you "
          u"across sites. Turn off here if this site doesn't work right.";
    }
  }
  auto* text = contents->AddChildView(std::make_unique<views::Label>(status));
  text->SetMultiLine(true);
  text->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  text->SetEnabledColor(SkColorSetRGB(0x8a, 0x8f, 0xa0));
  text->SizeToFit(kWidth - 32);

  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_RIGHT);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_margins(gfx::Insets());
  delegate->set_fixed_width(kWidth);
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(u"Tracker blocking");
  views::View* view = delegate->SetContentsView(std::move(contents));
  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(delegate), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
  return view;
}

}  // namespace velocity
