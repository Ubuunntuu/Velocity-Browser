#include "velocity/browser/crashed_page.h"

#include <utility>

#include "base/functional/callback.h"
#include "ui/gfx/font.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "velocity/browser/ui_style.h"

namespace velocity {

std::u16string CrashedPageReason(base::TerminationStatus status) {
  switch (status) {
    case base::TERMINATION_STATUS_OOM:
    case base::TERMINATION_STATUS_EVICTED_FOR_MEMORY:
      return u"The computer ran low on memory, so this page was closed.";
    case base::TERMINATION_STATUS_PROCESS_WAS_KILLED:
      return u"This page's process was stopped from outside VELOCITY.";
    case base::TERMINATION_STATUS_LAUNCH_FAILED:
      return u"VELOCITY couldn't start a process for this page.";
    default:
      return u"Something went wrong while showing this page.";
  }
}

std::unique_ptr<views::View> MakeCrashedPage(base::TerminationStatus status,
                                             base::RepeatingClosure reload) {
  auto page = std::make_unique<views::View>();
  page->SetBackground(views::CreateSolidBackground(style::kFrame));
  auto* layout = page->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(24), 10));
  layout->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kCenter);
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  auto* title = page->AddChildView(
      std::make_unique<views::Label>(u"This page crashed"));
  title->SetFontList(title->font_list().DeriveWithSizeDelta(6).DeriveWithWeight(
      gfx::Font::Weight::SEMIBOLD));
  title->SetEnabledColor(style::kText);
  title->SetBackgroundColor(style::kFrame);

  for (const std::u16string& line :
       {CrashedPageReason(status),
        std::u16string(u"Your other tabs are fine.")}) {
    auto* label = page->AddChildView(std::make_unique<views::Label>(line));
    label->SetEnabledColor(style::kTextMuted);
    label->SetBackgroundColor(style::kFrame);
  }

  auto* button = page->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating([](base::RepeatingClosure r) { r.Run(); },
                          std::move(reload)),
      u"Reload"));
  button->SetBackground(views::CreateRoundedRectBackground(style::kAccent, 8));
  button->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(8, 22)));
  button->SetEnabledTextColors(SK_ColorWHITE);
  button->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(10, 0, 0, 0));
  return page;
}

}  // namespace velocity
