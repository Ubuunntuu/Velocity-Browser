#include "velocity/browser/downloads_bubble.h"

#include <algorithm>
#include <memory>
#include <string>

#include "base/byte_size.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/timer/timer.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/download_manager.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/text/bytes_formatting.h"
#include "ui/gfx/font.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/painter.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/widget.h"
#include "velocity/browser/ui_style.h"
#include "velocity/browser/velocity_download_manager_delegate.h"

namespace velocity {

namespace {

using download::DownloadItem;

constexpr int kWidth = 340;
constexpr size_t kMaxRows = 5;
constexpr base::TimeDelta kRefreshDelay = base::Milliseconds(250);

std::u16string Bytes(int64_t n) {
  return ui::FormatBytes(base::ByteSize(static_cast<uint64_t>(std::max<int64_t>(n, 0))));
}

std::u16string StatusText(DownloadItem& item) {
  if (item.IsDangerous() && item.GetState() == DownloadItem::IN_PROGRESS)
    return u"This file type can run programs. Keep it?";
  switch (item.GetState()) {
    case DownloadItem::IN_PROGRESS: {
      std::u16string s = Bytes(item.GetReceivedBytes());
      if (item.GetTotalBytes() > 0) s += u" of " + Bytes(item.GetTotalBytes());
      if (item.IsPaused()) return s + u" • Paused";
      if (item.CurrentSpeed() > 0) {
        s += u" • " +
             ui::FormatSpeed(base::ByteSize(static_cast<uint64_t>(
                 std::max<int64_t>(item.CurrentSpeed(), 0))));
      }
      return s;
    }
    case DownloadItem::COMPLETE:
      return Bytes(item.GetReceivedBytes()) + u" • Done";
    case DownloadItem::CANCELLED:
      return u"Cancelled";
    default:
      return u"Failed";
  }
}

// Runs `action` after the current event unwinds, so a row that is rebuilt as
// a result is never destroyed while its own click handler is on the stack.
void Post(base::OnceClosure action) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, std::move(action));
}

// One download: name + status. Clicking opens a finished file (or shows it
// in the file manager when it is a type VELOCITY won't open).
class RowView : public views::Button {
  METADATA_HEADER(RowView, views::Button)

 public:
  RowView(content::DownloadManager* manager, DownloadItem* item,
          base::OnceClosure close_bubble)
      : views::Button(base::BindRepeating(&RowView::OnPressed,
                                          base::Unretained(this))),
        manager_(manager),
        guid_(item->GetGuid()),
        close_bubble_(std::move(close_bubble)) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 16),
        /*between_child_spacing=*/2));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    const bool done = item->GetState() == DownloadItem::COMPLETE;
    const bool gone = item->GetState() == DownloadItem::CANCELLED ||
                      item->GetState() == DownloadItem::INTERRUPTED;

    auto* name = AddChildView(std::make_unique<views::Label>(
        item->GetFileNameToReportUser().LossyDisplayName()));
    name->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    name->SetElideBehavior(gfx::ELIDE_MIDDLE);  // keep the extension visible
    name->SetFontList(name->font_list().DeriveWithWeight(
        gfx::Font::Weight::MEDIUM));
    if (gone) name->SetEnabledColor(style::kTextMuted);

    auto* status = AddChildView(std::make_unique<views::Label>(StatusText(*item)));
    status->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    status->SetEnabledColor(item->IsDangerous() &&
                                    item->GetState() == DownloadItem::IN_PROGRESS
                                ? SkColorSetRGB(0xff, 0x9a, 0xa6)
                                : style::kTextMuted);

    if (item->IsDangerous() && item->GetState() == DownloadItem::IN_PROGRESS) {
      auto* buttons = AddChildView(std::make_unique<views::View>());
      buttons->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets::TLBR(4, 0, 0, 0),
          /*between_child_spacing=*/8));
      buttons->AddChildView(style::MakeTextButton(
          base::BindRepeating(&RowView::Act, base::Unretained(this), false),
          u"Discard"));
      buttons->AddChildView(style::MakeTextButton(
          base::BindRepeating(&RowView::Act, base::Unretained(this), true),
          u"Keep anyway"));
      // The row itself does nothing until decided (see OnPressed). Note:
      // disabling the row would also disable these child buttons.
    }
    can_open_ = done && !IsDangerousDownloadType(item->GetTargetFilePath());
    can_show_ = done;
    SetTooltipText(can_open_ ? u"Open" : can_show_ ? u"Show in folder" : u"");
    GetViewAccessibility().SetName(std::u16string(name->GetText()) + u", " +
                                   std::u16string(status->GetText()));
  }

 protected:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    // Highlight only rows that do something when clicked (finished
    // downloads). A row waiting for Keep/Discard, or still downloading,
    // stays flat so it doesn't promise an action that isn't there.
    const bool clickable = can_open_ || can_show_;
    const bool lit = clickable &&
                     (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED);
    if (!lit) {
      SetBackground(nullptr);
      return;
    }
    SetBackground(views::CreateBackgroundFromPainter(
        views::Painter::CreateSolidRoundRectPainter(
            GetState() == STATE_PRESSED ? SkColorSetARGB(0x2a, 0xff, 0xff, 0xff)
                                        : SkColorSetARGB(0x18, 0xff, 0xff, 0xff),
            /*radius=*/8.0f, /*insets=*/gfx::Insets::VH(2, 8))));
  }

 private:
  DownloadItem* Item() { return manager_->GetDownloadByGuid(guid_); }

  void OnPressed() {
    Post(base::BindOnce(
        [](base::WeakPtr<RowView> self) {
          if (!self) return;
          DownloadItem* item = self->Item();
          if (!item) return;
          if (self->can_open_) {
            item->OpenDownload();
          } else if (self->can_show_) {
            item->ShowDownloadInShell();
          } else {
            return;
          }
          if (self->close_bubble_) std::move(self->close_bubble_).Run();
        },
        weak_factory_.GetWeakPtr()));
  }

  void Act(bool keep) {
    Post(base::BindOnce(
        [](content::DownloadManager* manager, std::string guid, bool keep) {
          DownloadItem* item = manager->GetDownloadByGuid(guid);
          if (!item || !item->IsDangerous()) return;
          keep ? item->ValidateDangerousDownload() : item->Remove();
        },
        manager_, guid_, keep));
  }

  raw_ptr<content::DownloadManager> manager_;
  std::string guid_;
  base::OnceClosure close_bubble_;
  bool can_open_ = false;
  bool can_show_ = false;
  base::WeakPtrFactory<RowView> weak_factory_{this};
};

BEGIN_METADATA(RowView)
END_METADATA

class DownloadsBubbleView : public views::View {
  METADATA_HEADER(DownloadsBubbleView, views::View)

 public:
  DownloadsBubbleView(content::DownloadManager* manager,
                      base::RepeatingClosure open_full_history)
      : manager_(manager), open_full_history_(std::move(open_full_history)) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 0)));
    Rebuild();
  }

  void ScheduleRefresh() {
    if (!timer_.IsRunning()) {
      timer_.Start(FROM_HERE, kRefreshDelay,
                   base::BindOnce(&DownloadsBubbleView::Rebuild,
                                  base::Unretained(this)));
    }
  }

 private:
  void CloseBubble() {
    Post(base::BindOnce(
        [](base::WeakPtr<DownloadsBubbleView> self) {
          if (self && self->GetWidget()) self->GetWidget()->Close();
        },
        weak_factory_.GetWeakPtr()));
  }

  void Rebuild() {
    RemoveAllChildViews();
    auto* title = AddChildView(std::make_unique<views::Label>(u"Downloads"));
    title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(4, 16, 8, 16)));
    title->SetFontList(title->font_list().DeriveWithSizeDelta(2).DeriveWithWeight(
        gfx::Font::Weight::SEMIBOLD));

    content::DownloadManager::DownloadVector all;
    manager_->GetAllDownloads(&all);
    std::erase_if(all, [](DownloadItem* d) {
      return d->IsTemporary() || d->IsTransient();
    });
    std::sort(all.begin(), all.end(), [](DownloadItem* a, DownloadItem* b) {
      return a->GetStartTime() > b->GetStartTime();
    });
    if (all.empty()) {
      auto* none = AddChildView(std::make_unique<views::Label>(u"No downloads yet"));
      none->SetEnabledColor(style::kTextMuted);
      none->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(8, 16)));
    }
    for (size_t i = 0; i < all.size() && i < kMaxRows; ++i) {
      AddChildView(std::make_unique<RowView>(
          manager_, all[i],
          base::BindOnce(&DownloadsBubbleView::CloseBubble,
                         weak_factory_.GetWeakPtr())));
    }

    AddChildView(std::make_unique<views::Separator>())
        ->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 0)));
    auto* full = AddChildView(style::MakeTextButton(
        base::BindRepeating(
            [](base::WeakPtr<DownloadsBubbleView> self) {
              if (!self) return;
              Post(self->open_full_history_);
              self->CloseBubble();
            },
            weak_factory_.GetWeakPtr()),
        u"Full download history"));
    full->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    // Inset so its pill lines up with the rows' text.
    full->SetProperty(views::kMarginsKey, gfx::Insets::VH(0, 4));

    if (GetWidget()) {
      // Grow/shrink the bubble to the new row count.
      PreferredSizeChanged();
      if (auto* delegate = GetWidget()->widget_delegate()->AsBubbleDialogDelegate())
        delegate->SizeToContents();
    }
  }

  raw_ptr<content::DownloadManager> manager_;
  base::RepeatingClosure open_full_history_;
  base::OneShotTimer timer_;
  base::WeakPtrFactory<DownloadsBubbleView> weak_factory_{this};
};

BEGIN_METADATA(DownloadsBubbleView)
END_METADATA

}  // namespace

void ShowDownloadsBubble(views::View* anchor,
                         content::DownloadManager* manager,
                         base::RepeatingClosure open_full_history,
                         views::ViewTracker* tracker) {
  if (tracker->view()) {  // already open: just refresh
    RefreshDownloadsBubble(tracker);
    return;
  }
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_RIGHT);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_margins(gfx::Insets());
  delegate->set_fixed_width(kWidth);
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(u"Downloads");
  auto* contents = delegate->SetContentsView(
      std::make_unique<DownloadsBubbleView>(manager, std::move(open_full_history)));
  tracker->SetView(contents);
  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(delegate), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
}

void RefreshDownloadsBubble(views::ViewTracker* tracker) {
  if (auto* view = static_cast<DownloadsBubbleView*>(tracker->view()))
    view->ScheduleRefresh();
}

}  // namespace velocity
