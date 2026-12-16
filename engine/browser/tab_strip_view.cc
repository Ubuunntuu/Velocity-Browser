#include "velocity/browser/tab_strip_view.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <utility>

#include "base/logging.h"

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "cc/paint/paint_flags.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/gfx/color_utils.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/throbber.h"
#include "ui/views/controls/image_view.h"
#include "ui/base/models/image_model.h"
#include "ui/views/layout/box_layout.h"
#include "velocity/browser/ui_style.h"

namespace velocity {

namespace {

constexpr float kTabRadius = 8.0f;

// Red dot: this tab is using the camera or microphone right now.
class RecordingDot : public views::View {
  METADATA_HEADER(RecordingDot, views::View)

 public:
  RecordingDot() {
    SetPreferredSize(gfx::Size(10, 10));
    SetTooltipText(u"Using your camera or microphone");
    GetViewAccessibility().SetRole(ax::mojom::Role::kImage);
    GetViewAccessibility().SetName(u"Using your camera or microphone");
  }
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetRGB(0xff, 0x45, 0x45));
    canvas->DrawCircle(GetLocalBounds().CenterPoint(), 4, flags);
  }
};

BEGIN_METADATA(RecordingDot)
END_METADATA

// One tab: title (elided) + close button. Left click selects, middle click
// closes. Updated in place when its title/state changes.
class TabView : public views::View {
  METADATA_HEADER(TabView, views::View)

 public:
  TabView(TabStripView* strip, size_t index, uintptr_t id)
      : strip_(strip), index_(index), id_(id) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::TLBR(0, 12, 0, 4), /*between_child_spacing=*/6));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    // Spinner shown only while the tab loads (animates only while running).
    throbber_ = AddChildView(std::make_unique<views::Throbber>(/*diameter=*/14));
    throbber_->SetVisible(false);

    // The page's icon; the spinner takes its place while loading.
    favicon_ = AddChildView(std::make_unique<views::ImageView>());
    favicon_->SetImageSize(gfx::Size(16, 16));
    favicon_->SetVisible(false);

    recording_ = AddChildView(std::make_unique<RecordingDot>());
    recording_->SetVisible(false);

    title_ = AddChildView(std::make_unique<views::Label>());
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetElideBehavior(gfx::FADE_TAIL);
    title_->SetAutoColorReadabilityEnabled(false);
    layout->SetFlexForView(title_, 1, /*use_min_size=*/true);

    auto close = style::MakeIconButton(
        base::BindRepeating(&TabView::OnClosePressed, base::Unretained(this)),
        vector_icons::kCloseIcon, u"Close tab (Ctrl+W)",
        /*icon_size=*/16, /*button_size=*/24);
    close_ = AddChildView(std::move(close));
  }

  uintptr_t id() const { return id_; }

  void Update(size_t index, const TabInfo& info, bool active) {
    index_ = index;
    std::u16string title = info.title.empty() ? u"New Tab" : info.title;
    if (info.loading != throbber_->GetVisible()) {
      throbber_->SetVisible(info.loading);
      info.loading ? throbber_->Start() : throbber_->Stop();
    }
    if (!info.favicon.BackedBySameObjectAs(favicon_image_)) {
      favicon_image_ = info.favicon;
      favicon_->SetImage(ui::ImageModel::FromImageSkia(favicon_image_));
    }
    const bool show_icon = !info.loading && !favicon_image_.isNull();
    if (favicon_->GetVisible() != show_icon) favicon_->SetVisible(show_icon);
    if (recording_->GetVisible() != info.capturing)
      recording_->SetVisible(info.capturing);
    if (title_->GetText() != title) {
      title_->SetText(title);
      title_->SetTooltipText(title);
    }
    if (active_ != active || paired_ != info.paired ||
        suspended_ != info.suspended || first_update_) {
      active_ = active;
      paired_ = info.paired;
      suspended_ = info.suspended;
      first_update_ = false;
      // Bright: shown. Muted: in the background. Dim: suspended (memory
      // freed, reloads when clicked).
      title_->SetEnabledColor(active_ || paired_ ? style::kText
                              : suspended_       ? style::kIconDisabled
                                                 : style::kTextMuted);
      const std::u16string text(title_->GetText());
      title_->SetTooltipText(suspended_ ? text + u" (suspended to save memory)"
                                        : text);
      UpdateBackground();
    }
  }

  // Closing: drop the close button and ignore input while the tab shrinks.
  void SetClosing() {
    close_->SetVisible(false);
    SetCanProcessEventsWithinSubtree(false);
  }

  // Drop feedback painted on top of the tab while another tab is dragged.
  enum class Mark { kNone, kSplit, kBefore, kAfter, kDragged };
  void SetMark(Mark mark) {
    if (mark_ == mark) return;
    mark_ = mark;
    SchedulePaint();
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (event.IsOnlyMiddleMouseButton()) {
      strip_->PostClose(index_);
    } else if (event.IsOnlyLeftMouseButton()) {
      press_point_ = event.location();
      strip_->PostSelect(index_);
    }
    return true;  // also captures the mouse, so drags keep coming to us
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!event.IsOnlyLeftMouseButton()) return false;
    constexpr int kDragThreshold = 6;  // px before a click becomes a drag
    if (!dragging_) {
      gfx::Vector2d moved = event.location() - press_point_;
      if (std::abs(moved.x()) < kDragThreshold &&
          std::abs(moved.y()) < kDragThreshold) {
        return true;
      }
      dragging_ = true;
      strip_->BeginDrag(index_, press_point_);
    }
    strip_->UpdateDrag(ToStrip(event.location()));
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (!dragging_) return;
    dragging_ = false;
    strip_->EndDrag(ToStrip(event.location()));
  }

  void OnMouseCaptureLost() override {
    if (!dragging_) return;
    dragging_ = false;
    strip_->CancelDrag();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);  // background
    switch (mark_) {
      case Mark::kNone:
        break;
      case Mark::kDragged: {  // fade the tab being carried
        const SkColor veil = SkColorSetA(strip_->palette().frame, 0x99);
        canvas->FillRect(GetLocalBounds(), veil);
        break;
      }
      case Mark::kSplit: {  // "drop here to split with this tab"
        cc::PaintFlags flags;
        flags.setAntiAlias(true);
        flags.setStyle(cc::PaintFlags::kStroke_Style);
        flags.setStrokeWidth(2);
        flags.setColor(style::kAccent);
        gfx::RectF r(GetLocalBounds());
        r.Inset(1);
        canvas->DrawRoundRect(r, kTabRadius, flags);
        break;
      }
      case Mark::kBefore:
      case Mark::kAfter: {  // insertion bar
        const int x = mark_ == Mark::kBefore ? 0 : width() - 3;
        canvas->FillRect(gfx::Rect(x, 4, 3, height() - 8), style::kAccent);
        break;
      }
    }
  }
  void OnMouseEntered(const ui::MouseEvent&) override {
    hovered_ = true;
    UpdateBackground();
  }
  void OnMouseExited(const ui::MouseEvent&) override {
    hovered_ = false;
    UpdateBackground();
  }

 private:
  void OnClosePressed() { strip_->PostClose(index_); }

  gfx::Point ToStrip(gfx::Point p) const {
    views::View::ConvertPointToTarget(this, strip_, &p);
    return p;
  }

  void UpdateBackground() {
    const style::Palette& p = strip_->palette();
    // The other half of a split reads as "also open" (between idle and
    // active).
    SkColor color = active_                 ? p.toolbar
                    : paired_ || hovered_   ? p.tab_hover
                                            : p.tab_idle;
    // Rounded top, square bottom: the active tab flows into the toolbar.
    SetBackground(views::CreateRoundedRectBackground(
        color, /*top_radius=*/kTabRadius, /*bottom_radius=*/0.0f));
  }

  raw_ptr<TabStripView> strip_;
  size_t index_;
  const uintptr_t id_;  // the tab this view belongs to, for its whole life
  raw_ptr<views::Throbber> throbber_ = nullptr;
  raw_ptr<views::ImageView> favicon_ = nullptr;
  gfx::ImageSkia favicon_image_;
  raw_ptr<views::View> recording_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::ImageButton> close_ = nullptr;
  bool active_ = false;
  bool hovered_ = false;
  bool paired_ = false;
  bool suspended_ = false;
  bool first_update_ = true;
  bool dragging_ = false;
  gfx::Point press_point_;
  Mark mark_ = Mark::kNone;
};

BEGIN_METADATA(TabView)
END_METADATA

}  // namespace

TabStripView::TabStripView(TabStripDelegate* delegate, bool is_private)
    : delegate_(delegate),
      palette_(is_private ? style::kPrivatePalette : style::kNormalPalette) {
  SetBackground(views::CreateSolidBackground(palette_.frame));
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::TLBR(6, 8, 0, 8),
      /*between_child_spacing=*/4));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kEnd);

  auto container = std::make_unique<views::View>();
  container->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      /*between_child_spacing=*/2));
  tabs_container_ = AddChildView(std::move(container));

  auto new_tab = style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<TabStripView> strip) {
            if (strip) strip->delegate_->NewTab();
          },
          weak_factory_.GetWeakPtr()),
      vector_icons::kAdd2Icon, u"New tab (Ctrl+T)", /*icon_size=*/16,
      /*button_size=*/28);
  new_tab_button_ = AddChildView(std::move(new_tab));

  // Spacer soaks up leftover width so tabs stay at their capped size.
  layout->SetFlexForView(AddChildView(std::make_unique<views::View>()), 1);
  if (is_private) {
    auto* badge = AddChildView(std::make_unique<views::Label>(u"Private"));
    badge->SetAutoColorReadabilityEnabled(false);
    badge->SetEnabledColor(SK_ColorWHITE);
    badge->SetBackground(
        views::CreateRoundedRectBackground(style::kPrivateBadge, 10.0f));
    badge->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(3, 10)));
    badge->SetTooltipText(
        u"Private window: history, cookies and site data are not saved");
  }
  SetPreferredSize(gfx::Size(0, kHeight));
  // Pre-target: also sees events aimed at the tabs inside the strip.
  class HoverHandler : public ui::EventHandler {
   public:
    explicit HoverHandler(TabStripView* strip) : strip_(strip) {}
    void OnMouseEvent(ui::MouseEvent* event) override {
      strip_->OnHoverEvent(event);
    }

   private:
    raw_ptr<TabStripView> strip_;
  };
  hover_handler_ = std::make_unique<HoverHandler>(this);
  AddPreTargetHandler(hover_handler_.get());
}

TabStripView::~TabStripView() {
  RemovePreTargetHandler(hover_handler_.get());
}

void TabStripView::SetTabs(const std::vector<TabInfo>& tabs, size_t active) {
  // A single tab that wasn't here before grows in (not the window's first).
  if (!tabs_.empty() && tabs.size() == tabs_.size() + 1) {
    for (const TabInfo& t : tabs) {
      if (IndexOfId(t.id) < 0) {
        opening_id_ = t.id;
        open_animation_.Start();  // restarts if one was already growing
        break;
      }
    }
  }
  tabs_ = tabs;
  // Each tab keeps its own view for its whole life (matched by id, not by
  // position), so per-view state such as "closing" can never leak onto a
  // different tab. Title/loading changes cost a label update, not a rebuild.
  std::vector<TabView*> stale;
  for (views::View* child : tabs_container_->children()) {
    auto* view = static_cast<TabView*>(child);
    if (IndexOfId(view->id()) < 0) stale.push_back(view);
  }
  for (TabView* view : stale) tabs_container_->RemoveChildViewT(view);

  bool added = false;

  for (size_t i = 0; i < tabs.size(); ++i) {
    TabView* view = nullptr;
    const auto& children = tabs_container_->children();
    for (size_t j = 0; j < children.size(); ++j) {
      auto* candidate = static_cast<TabView*>(children[j]);
      if (candidate->id() == tabs[i].id) {
        view = candidate;
        if (j != i) tabs_container_->ReorderChildView(view, i);
        break;
      }
    }
    if (!view) {
      view = tabs_container_->AddChildViewAt(
          std::make_unique<TabView>(this, i, tabs[i].id), i);
      added = true;
    }
    view->Update(i, tabs[i], i == active);
  }
  // New/removed views and split pairing change tab widths. (Same count is
  // not enough: switching workspaces swaps every tab for different ones.)
  size_t paired_now = 0;
  for (const TabInfo& t : tabs) paired_now += t.paired;
  if (added || !stale.empty() || paired_now != last_paired_count_) {
    last_paired_count_ = paired_now;
    UpdateTabWidths();
  }
}

void TabStripView::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  if (previous_bounds.width() != width()) UpdateTabWidths();
}

void TabStripView::UpdateTabWidths() {
  const size_t n = tabs_container_->children().size();
  if (n == 0) return;
  const int spacing = 2 * static_cast<int>(n - 1);
  const int available = width() - GetInsets().width() - 16 /*margins*/ -
                        new_tab_button_->GetPreferredSize().width() - 8 -
                        spacing;
  // A split pair occupies one tab's width, so it counts as one slot.
  size_t paired = 0;
  for (const TabInfo& t : tabs_) paired += t.paired;
  const int slots = static_cast<int>(n - std::min(paired, n) / 2);
  tab_width_ = width() == 0
                   ? kMaxTabWidth
                   : std::clamp(available / std::max(slots, 1), kMinTabWidth,
                                kMaxTabWidth);
  ApplyTabWidths();
}

// Every tab at tab_width_, except one growing in or shrinking out, which gets
// its animated width (ease-out). Neighbours slide because layout follows.
void TabStripView::ApplyTabWidths() {
  const auto& views = tabs_container_->children();
  for (size_t i = 0; i < views.size(); ++i) {
    const uintptr_t id = i < tabs_.size() ? tabs_[i].id : 0;
    // Each half of a split pair is half a tab wide (minus the 2 px gap).
    int w = i < tabs_.size() && tabs_[i].paired ? (tab_width_ - 2) / 2
                                                : tab_width_;
    if (id && id == closing_id_) {
      double t = gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                            close_animation_.GetCurrentValue());
      w = static_cast<int>(closing_start_width_ * (1.0 - t));
    } else if (id && id == opening_id_ && open_animation_.is_animating()) {
      double t = gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                            open_animation_.GetCurrentValue());
      w = static_cast<int>(tab_width_ * t);
    }
    views[i]->SetPreferredSize(gfx::Size(std::max(w, 0), kHeight - 6));
  }
  InvalidateLayout();
}

size_t TabStripView::InsertionIndexAt(int x) const {
  const auto& tabs = tabs_container_->children();
  for (size_t i = 0; i < tabs.size(); ++i) {
    const int mid = tabs_container_->x() + tabs[i]->x() + tabs[i]->width() / 2;
    if (x < mid) return i;
  }
  return tabs.size();
}

void TabStripView::OnHoverEvent(ui::MouseEvent* event) {
  const ui::EventType type = event->type();
  if (type == ui::EventType::kMouseExited) {
    if (!dragging_) ShowDropFeedback({});
    return;
  }
  if (type != ui::EventType::kMouseMoved &&
      type != ui::EventType::kMouseDragged &&
      type != ui::EventType::kMouseEntered) {
    return;
  }
  // Only for a window carried in from elsewhere, never our own tab drag.
  if (dragging_ || !delegate_->CanAttachDraggedTab()) return;
  gfx::Point p = event->root_location();
  views::View::ConvertPointFromWidget(this, &p);
  if (p.y() < 0 || p.y() > height()) return;
  // Pointer is over this strip: take the tab here (Chrome-style snap in).
  const size_t index = InsertionIndexAt(p.x());
  ShowDropFeedback({});
  delegate_->AttachDraggedTab(index);
}

DropTarget TabStripView::DropAt(const gfx::Point& point) const {
  if (!dragging_) return {};
  std::vector<TabSpan> spans;
  for (views::View* tab : tabs_container_->children()) {
    spans.push_back({tabs_container_->x() + tab->x(), tab->width()});
  }
  return ComputeDrop(point.x(), point.y(), height(), spans, *dragging_);
}

void TabStripView::ShowDropFeedback(const DropTarget& target) {
  const auto& tabs = tabs_container_->children();
  for (size_t i = 0; i < tabs.size(); ++i) {
    auto mark = TabView::Mark::kNone;
    if (dragging_ && i == *dragging_) {
      mark = TabView::Mark::kNone;  // it floats with the pointer instead
    } else if (target.action == DropAction::kSplit && i == target.index) {
      mark = TabView::Mark::kSplit;
    } else if (target.action == DropAction::kMove && dragging_) {
      // Bar where the tab would land, relative to the tabs as shown now.
      const size_t d = *dragging_;
      const size_t to = target.index;
      if (to < d && i == to) mark = TabView::Mark::kBefore;
      if (to > d && i == to) mark = TabView::Mark::kAfter;
    }
    static_cast<TabView*>(tabs[i])->SetMark(mark);
  }
}

void TabStripView::BeginDrag(size_t index, const gfx::Point& grab) {
  delegate_->OnTabDragStarted();
  if (tabs_container_->children().size() == 1) {
    // Only tab: dragging it moves the whole window (like Chrome), right away.
    const gfx::Vector2d offset(GetInsets().left() + 8 + grab.x(),
                               GetInsets().top() + 6 + grab.y());
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<TabStripView> strip, size_t index,
                          gfx::Vector2d offset) {
                         if (strip) strip->delegate_->TearOutTab(index, offset);
                       },
                       weak_factory_.GetWeakPtr(), index, offset));
    return;  // no in-strip drag
  }
  dragging_ = index;
  drag_grab_ = grab;
  // The carried tab floats above the others on its own layer (so it isn't
  // clipped by the strip) and follows the pointer; its slot stays empty.
  views::View* tab = tabs_container_->children()[index];
  tab->SetPaintToLayer();
  tab->layer()->SetFillsBoundsOpaquely(false);
  tab->layer()->SetOpacity(0.92f);
  new_tab_button_->SetPaintToLayer();  // so it can slide ahead of the tab
  new_tab_button_->layer()->SetFillsBoundsOpaquely(false);
  ShowDropFeedback({});
}

void TabStripView::UpdateDrag(const gfx::Point& point) {
  if (!dragging_) return;
  const DropTarget target = DropAt(point);
  if (target.action == DropAction::kDetach) {
    // Pulled out of the strip: hand over to a real window that follows the
    // pointer (Wayland: compositor-driven via xdg_toplevel_drag).
    const size_t index = *dragging_;
    const gfx::Vector2d offset(GetInsets().left() + 8 + drag_grab_.x(),
                               GetInsets().top() + 6 + drag_grab_.y());
    CancelDrag();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<TabStripView> strip, size_t index,
                          gfx::Vector2d offset) {
                         if (strip) strip->delegate_->TearOutTab(index, offset);
                       },
                       weak_factory_.GetWeakPtr(), index, offset));
    return;
  }
  // Follow the pointer horizontally, staying in the strip.
  views::View* tab = tabs_container_->children()[*dragging_];
  const int slot_x = tabs_container_->x() + tab->x();
  // The tab may travel from the first slot into the free space on the right;
  // the + button slides along ahead of it so it never ends up past +.
  const int plus_w = new_tab_button_->width();
  const int min_x = tabs_container_->x();
  const int max_x = std::max(
      min_x, width() - GetInsets().right() - 8 - plus_w - 4 - tab->width());
  const int dx = std::clamp(point.x() - drag_grab_.x(), min_x, max_x) - slot_x;
  gfx::Transform shift;
  shift.Translate(dx, 0);
  if (tab->layer()) tab->layer()->SetTransform(shift);
  const int tabs_right = tabs_container_->x() + tabs_container_->width();
  const int plus_dx = std::max(0, slot_x + dx + tab->width() - tabs_right);
  gfx::Transform plus_shift;
  plus_shift.Translate(plus_dx, 0);
  if (new_tab_button_->layer()) new_tab_button_->layer()->SetTransform(plus_shift);
  ShowDropFeedback(target);
}

void TabStripView::EndDrag(const gfx::Point& point) {
  const DropTarget target = DropAt(point);
  const size_t dragged = dragging_.value_or(0);
  CancelDrag();  // clears feedback
  if (target.action == DropAction::kNone) return;
  // Act after the mouse handler unwinds: these rebuild or move tab views.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<TabStripView> strip, DropTarget target,
             size_t dragged) {
            if (!strip) return;
            switch (target.action) {
              case DropAction::kMove:
                strip->delegate_->MoveTab(dragged, target.index);
                break;
              case DropAction::kSplit:
                strip->delegate_->SplitTabs(dragged, target.index);
                break;
              case DropAction::kDetach:
                strip->delegate_->DetachTab(dragged);
                break;
              case DropAction::kNone:
                break;
            }
          },
          weak_factory_.GetWeakPtr(), target, dragged));
}

void TabStripView::CancelDrag() {
  if (dragging_ && *dragging_ < tabs_container_->children().size()) {
    views::View* tab = tabs_container_->children()[*dragging_];
    if (tab->layer()) tab->DestroyLayer();  // back into its slot
  }
  if (new_tab_button_->layer()) new_tab_button_->DestroyLayer();
  dragging_.reset();
  ShowDropFeedback({});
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
  // Nothing is destroyed until the animation ends, so this is safe to call
  // from inside a tab view's own event handler.
  AnimateClose(index);
}

void TabStripView::AnimateClose(size_t index) {
  if (index >= tabs_.size()) return;
  uintptr_t id = tabs_[index].id;
  if (id == closing_id_) return;  // already closing this one
  if (tabs_.size() == 1 && !close_animation_.is_animating()) {
    // Last tab: the whole window closes, so don't make it wait for a tab
    // animation. (No views are destroyed synchronously by this.)
    delegate_->CloseTab(index);
    return;
  }
  if (close_animation_.is_animating()) {
    // Another close is in flight. Finishing it removes a tab view, so do it
    // from a fresh task, never from inside a tab's own click handler.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<TabStripView> strip, uintptr_t id) {
                         if (!strip) return;
                         strip->close_animation_.Stop();  // -> FinishClose()
                         int i = strip->IndexOfId(id);
                         if (i >= 0) strip->AnimateClose(static_cast<size_t>(i));
                       },
                       weak_factory_.GetWeakPtr(), id));
    return;
  }
  views::View* tab = tabs_container_->children()[index];
  closing_id_ = id;
  closing_start_width_ = tab->width() > 0 ? tab->width()
                                          : tab->GetPreferredSize().width();
  static_cast<TabView*>(tab)->SetClosing();
  close_animation_.Start();
}

int TabStripView::IndexOfId(uintptr_t id) const {
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i].id == id) return static_cast<int>(i);
  }
  return -1;
}

void TabStripView::AnimationProgressed(const gfx::Animation* animation) {
  ApplyTabWidths();
}

void TabStripView::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &close_animation_) {
    FinishClose();
  } else {
    opening_id_ = 0;
    ApplyTabWidths();  // settle at full width
  }
}

void TabStripView::AnimationCanceled(const gfx::Animation* animation) {
  AnimationEnded(animation);
}

void TabStripView::FinishClose() {
  uintptr_t id = std::exchange(closing_id_, 0);
  int i = IndexOfId(id);
  if (i >= 0) delegate_->CloseTab(static_cast<size_t>(i));
}

BEGIN_METADATA(TabStripView)
END_METADATA

}  // namespace velocity
