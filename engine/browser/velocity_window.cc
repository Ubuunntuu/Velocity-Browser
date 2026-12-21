#include "velocity/browser/velocity_window.h"

#include "velocity/extensions/browser/extension_content_hooks.h"
#include "velocity/extensions/browser/page_context_menu.h"

#include <array>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/timer/timer.h"
#include "ui/display/screen.h"
#include "base/strings/string_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "components/input/native_web_keyboard_event.h"
#include "content/public/browser/keyboard_event_processing_result.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "ui/content_accelerators/accelerator_util.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/widget/widget_delegate.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_solid_color.h"
#include "content/public/common/url_constants.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents_capability_type.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/view_class_properties.h"
#include "content/public/browser/page_navigator.h"
#include "velocity/browser/crashed_page.h"
#include "velocity/browser/fingerprinting.h"
#include "base/no_destructor.h"
#include "components/permissions/permission_request_manager.h"
#include "components/webrtc/media_stream_devices_controller.h"
#include "base/task/sequenced_task_runner.h"
#include "content/public/browser/media_capture_devices.h"
#include "content/public/browser/media_stream_request.h"
#include "third_party/blink/public/mojom/mediastream/media_stream.mojom.h"
#include "content/public/browser/permission_controller.h"
#include "content/public/browser/permission_descriptor_util.h"
#include "content/public/browser/render_frame_host.h"
#include "third_party/blink/public/common/permissions/permission_utils.h"
#include "velocity/browser/new_tab_page.h"
#include "velocity/browser/permissions/capture_indicator.h"
#include "velocity/browser/permissions/media_devices.h"
#include "velocity/browser/ad_mute_tab_helper.h"
#include "velocity/browser/tracker_learner_tab_helper.h"
#include "velocity/browser/bookmark_bar_view.h"
#include "velocity/browser/bubble_toggle.h"
#include "velocity/browser/downloads_bubble.h"
#include "velocity/browser/workspaces_bubble.h"
#include "velocity/browser/history_tab_helper.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/profiles_bubble.h"
#include "velocity/browser/privacy_bubble.h"
#include "velocity/browser/tracker_blocker.h"
#include "content/public/browser/reload_type.h"
#include "velocity/browser/webui/profiles_ui.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "velocity/browser/velocity_bookmark_client.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/webui/bookmarks_ui.h"
#include "velocity/browser/webui/downloads_ui.h"
#include "velocity/browser/webui/performance_ui.h"
#include "velocity/browser/webui/settings_ui.h"
#include "velocity/browser/split_divider.h"
#include "velocity/browser/startup_metrics.h"
#include "velocity/browser/tab_logic.h"
#include "velocity/browser/favicon_tab_helper.h"
#include "content/public/browser/storage_partition.h"
#include "velocity/browser/download_limiter.h"
#include "content/public/browser/download_item_utils.h"
#include "base/process/process.h"
#include "velocity/browser/omnibox_popup.h"
#include "components/bookmarks/browser/titled_url_match.h"
#include "components/bookmarks/browser/titled_url_node.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/query_parser/query_parser.h"
#include "ui/gfx/range/range.h"
#include "velocity/browser/performance_controller.h"
#include "velocity/browser/tab_suspension.h"
#include "velocity/browser/ui_style.h"
#include "velocity/browser/velocity_icons.h"
#include "velocity/common/velocity_urls.h"
#include "velocity/browser/webui/history_ui.h"

namespace velocity {

namespace {

enum class Command {
  kNewTab, kCloseTab, kNextTab, kPrevTab, kSelectTab, kFocusOmnibox,
  kShowHistory, kShowBookmarks, kToggleBookmark, kToggleBookmarkBar,
  kShowDownloads, kReopenClosedTab, kNewWindow, kNewPrivateWindow,
  kToggleSplit, kNextWorkspace, kPrevWorkspace, kNewWorkspace,
  kReload, kBack, kForward, kShowPerformance,
};

struct Shortcut {
  ui::KeyboardCode key;
  int modifiers;
  Command command;
  int arg = 0;  // tab number for kSelectTab
};

// Browser-reserved shortcuts: handled before the page sees the key, so a page
// cannot block Ctrl+W or Ctrl+T (same policy as Chrome).
constexpr int kCtrl = ui::EF_CONTROL_DOWN;
constexpr int kCtrlShift = ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN;
constexpr int kCtrlAlt = ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN;
constexpr Shortcut kShortcuts[] = {
    {ui::VKEY_T, kCtrl, Command::kNewTab},
    {ui::VKEY_W, kCtrl, Command::kCloseTab},
    {ui::VKEY_F4, kCtrl, Command::kCloseTab},
    {ui::VKEY_TAB, kCtrl, Command::kNextTab},
    {ui::VKEY_NEXT, kCtrl, Command::kNextTab},
    {ui::VKEY_TAB, kCtrlShift, Command::kPrevTab},
    {ui::VKEY_PRIOR, kCtrl, Command::kPrevTab},
    {ui::VKEY_1, kCtrl, Command::kSelectTab, 1},
    {ui::VKEY_2, kCtrl, Command::kSelectTab, 2},
    {ui::VKEY_3, kCtrl, Command::kSelectTab, 3},
    {ui::VKEY_4, kCtrl, Command::kSelectTab, 4},
    {ui::VKEY_5, kCtrl, Command::kSelectTab, 5},
    {ui::VKEY_6, kCtrl, Command::kSelectTab, 6},
    {ui::VKEY_7, kCtrl, Command::kSelectTab, 7},
    {ui::VKEY_8, kCtrl, Command::kSelectTab, 8},
    {ui::VKEY_9, kCtrl, Command::kSelectTab, 9},
    {ui::VKEY_L, kCtrl, Command::kFocusOmnibox},
    {ui::VKEY_F6, 0, Command::kFocusOmnibox},
    {ui::VKEY_H, kCtrl, Command::kShowHistory},
    {ui::VKEY_O, kCtrlShift, Command::kShowBookmarks},
    {ui::VKEY_D, kCtrl, Command::kToggleBookmark},
    {ui::VKEY_B, kCtrlShift, Command::kToggleBookmarkBar},
    {ui::VKEY_J, kCtrl, Command::kShowDownloads},
    {ui::VKEY_ESCAPE, ui::EF_SHIFT_DOWN, Command::kShowPerformance},
    {ui::VKEY_T, kCtrlShift, Command::kReopenClosedTab},
    {ui::VKEY_N, kCtrl, Command::kNewWindow},
    {ui::VKEY_N, kCtrlShift, Command::kNewPrivateWindow},
    {ui::VKEY_OEM_5, kCtrl, Command::kToggleSplit},  // Ctrl+Backslash
    // Workspaces: Ctrl+Alt (KDE's desktop switching uses Meta+Ctrl).
    {ui::VKEY_RIGHT, kCtrlAlt, Command::kNextWorkspace},
    {ui::VKEY_LEFT, kCtrlAlt, Command::kPrevWorkspace},
    {ui::VKEY_N, kCtrlAlt, Command::kNewWorkspace},
    {ui::VKEY_R, kCtrl, Command::kReload},
    {ui::VKEY_F5, 0, Command::kReload},
    {ui::VKEY_LEFT, ui::EF_ALT_DOWN, Command::kBack},
    {ui::VKEY_RIGHT, ui::EF_ALT_DOWN, Command::kForward},
};

// Holds the page view(s). Alone: the main WebView fills it. Split: left
// page | divider | right page, the left taking `ratio` of the width.
class PageArea : public views::View {
  METADATA_HEADER(PageArea, views::View)

 public:
  void SetViews(views::View* left, views::View* divider, views::View* right) {
    left_ = left;
    divider_ = divider;
    right_ = right;
  }
  float ratio() const { return ratio_; }
  void SetRatio(float ratio) {
    ratio_ = ratio;
    InvalidateLayout();
  }

  void Layout(PassKey) override {
    const gfx::Rect area = GetContentsBounds();
    if (!right_->GetVisible()) {
      left_->SetBoundsRect(area);
      return;
    }
    const int div = divider_->GetPreferredSize().width();
    const int left_w = static_cast<int>((area.width() - div) * ratio_);
    left_->SetBounds(area.x(), area.y(), left_w, area.height());
    divider_->SetBounds(area.x() + left_w, area.y(), div, area.height());
    right_->SetBounds(area.x() + left_w + div, area.y(),
                      area.width() - left_w - div, area.height());
  }

 private:
  raw_ptr<views::View> left_ = nullptr;
  raw_ptr<views::View> divider_ = nullptr;
  raw_ptr<views::View> right_ = nullptr;
  float ratio_ = 0.5f;
};

BEGIN_METADATA(PageArea)
END_METADATA

// Shows a tab's page. Until a page draws its first frame, Chromium shows
// the view's default color, white: every new tab (and every page in a new
// renderer process) flashed white. This sets it to the window's own color,
// the way Chrome does with its theme color. Pages paint over it as soon as
// they draw, so websites still get their own (or the usual white)
// background.
class PageWebView : public views::WebView {
  METADATA_HEADER(PageWebView, views::WebView)

 public:
  PageWebView(content::BrowserContext* context, SkColor background)
      : views::WebView(context), background_(background) {
    // A solid layer of the window's color under the page, so nothing
    // shows through (black) while a page has no frame yet, e.g. between
    // a new tab's blank document and its first real one. Same as Chrome.
    SetPaintToLayer(ui::LAYER_SOLID_COLOR);
    layer()->AsSolidColor()->SetColor(SkColor4f::FromColor(background_));
  }

  void SetWebContents(content::WebContents* contents) override {
    // The page this view showed last (the tab switched away from): until
    // the new page draws, it shows that page's last frame instead of an
    // empty view, so switching or opening a tab never flashes a plain
    // color. The same thing content does within a tab when one page
    // replaces another.
    if (web_contents() && web_contents() != contents)
      fallback_from_ = web_contents()->GetWeakPtr();
    views::WebView::SetWebContents(contents);
    if (contents && fallback_from_.get() == contents) fallback_from_ = nullptr;
    TakeFallback();
    ApplyBackground();
  }

  void RenderViewReady() override {
    TakeFallback();
    ApplyBackground();
    views::WebView::RenderViewReady();
  }

  // The page has drawn: later page changes in this tab use content's own
  // fallback (the tab's previous page), not the other tab's.
  void DidFirstVisuallyNonEmptyPaint() override { fallback_from_ = nullptr; }

 protected:
  // A navigation to another site (or from the new tab's first blank
  // document to velocity://newtab) gets a new page view: color it too.
  void RenderFrameCreated(content::RenderFrameHost* frame) override {
    views::WebView::RenderFrameCreated(frame);
    TakeFallback();
    ApplyBackground();
  }
  void RenderFrameHostChanged(content::RenderFrameHost* old_host,
                              content::RenderFrameHost* new_host) override {
    views::WebView::RenderFrameHostChanged(old_host, new_host);
    // A new tab's blank first document replaced by velocity://newtab: the
    // new page view needs the placeholder too (taken before content's own
    // fallback, which would be the never-drawn blank document).
    TakeFallback();
    ApplyBackground();
  }

 private:
  void ApplyBackground() {
    // A new tab page's own color (else the window's): what shows before
    // the page's first frame should look like the page.
    const SkColor color =
        (web_contents() ? NewTabBackgroundColor(web_contents())
                        : std::nullopt)
            .value_or(background_);
    layer()->AsSolidColor()->SetColor(SkColor4f::FromColor(color));
    if (!web_contents()) return;
    if (auto* view = web_contents()->GetRenderWidgetHostView())
      view->SetBackgroundColor(color);  // must be opaque
  }

  void TakeFallback() {
    content::WebContents* from = fallback_from_.get();
    if (!from || !web_contents() || from == web_contents()) return;
    content::RenderWidgetHostView* view =
        web_contents()->GetRenderWidgetHostView();
    content::RenderWidgetHostView* old = from->GetRenderWidgetHostView();
    // No-op if the view already has something to show, or the old page
    // has no frame left.
    if (view && old && view != old) view->TakeFallbackContentFrom(old);
  }

  const SkColor background_;
  base::WeakPtr<content::WebContents> fallback_from_;
};

BEGIN_METADATA(PageWebView)
END_METADATA

const Shortcut* FindShortcut(const ui::Accelerator& accelerator) {
  for (const Shortcut& s : kShortcuts) {
    if (ui::Accelerator(s.key, s.modifiers) == accelerator) return &s;
  }
  return nullptr;
}

std::vector<VelocityWindow*>& Windows() {
  static base::NoDestructor<std::vector<VelocityWindow*>> w;
  return *w;
}
// Tab dragging across windows: the window currently following the pointer
// (always holding one tab), and the window that claimed it mid-drag.
base::WeakPtr<VelocityWindow>& MovingWindow() {
  static base::NoDestructor<base::WeakPtr<VelocityWindow>> w;
  return *w;
}
struct MergeTarget {
  base::WeakPtr<VelocityWindow> window;
  size_t index = 0;
};
MergeTarget& PendingMerge() {
  static base::NoDestructor<MergeTarget> m;
  return *m;
}

base::OnceClosure& QuitClosure() {
  static base::NoDestructor<base::OnceClosure> q;
  return *q;
}
}  // namespace



namespace {

// New tabs (blank or velocity://newtab) show an empty, focused address bar.
bool IsBlankPage(const GURL& url) {
  return url.is_empty() || url.IsAboutBlank() || IsNewTabPageURL(url);
}

// Not worth keeping for Ctrl+Shift+T.
bool IsUntouchedNewTab(const TabState& tab) {
  return tab.navigations.empty() ||
         (tab.navigations.size() == 1 &&
          IsNewTabPageURL(tab.navigations[0].virtual_url()));
}

// The address bar: closes the suggestion list when it loses focus. The
// hide is posted so a click on a row (the list never takes focus, but some
// platforms blur first) still lands.
class OmniboxField : public views::Textfield {
  METADATA_HEADER(OmniboxField, views::Textfield)

 public:
  explicit OmniboxField(base::RepeatingClosure on_blur)
      : on_blur_(std::move(on_blur)) {}

  void OnBlur() override {
    views::Textfield::OnBlur();
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<OmniboxField> self) {
              if (self && !self->HasFocus()) self->on_blur_.Run();
            },
            weak_factory_.GetWeakPtr()),
        base::Milliseconds(200));
  }

 private:
  base::RepeatingClosure on_blur_;
  base::WeakPtrFactory<OmniboxField> weak_factory_{this};
};

BEGIN_METADATA(OmniboxField)
END_METADATA

}  // namespace

GURL OmniboxTextToURL(const std::string& raw,
                      const prefs::SearchEngine& engine) {
  std::string text(base::TrimWhitespaceASCII(raw, base::TRIM_ALL));
  if (text.empty()) return GURL();
  GURL direct(text);
  if (direct.is_valid() && direct.has_scheme() &&
      (direct.SchemeIsHTTPOrHTTPS() || direct.SchemeIs("about") ||
       direct.SchemeIs(content::kChromeUIScheme) ||
       direct.SchemeIs(kVelocityScheme))) {
    return direct;
  }
  bool has_space = text.find(' ') != std::string::npos;
  bool looks_like_host = !has_space && (text.find('.') != std::string::npos ||
                                        base::StartsWith(text, "localhost"));
  if (looks_like_host) {
    GURL https("https://" + text);
    if (https.is_valid()) return https;
  }
  return prefs::SearchURL(engine, text);
}

// static
void VelocityWindow::SetQuitClosure(base::OnceClosure quit) {
  QuitClosure() = std::move(quit);
}

// static
VelocityWindow* VelocityWindow::Create(
    content::BrowserContext* ctx,
    const GURL& url,
    const WindowState* restore,
    std::unique_ptr<content::WebContents> adopted) {
  auto* self = new VelocityWindow(ctx);  // deletes itself

  self->widget_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW);
  params.delegate = self->delegate_.get();
  params.bounds = gfx::Rect(0, 0, 1280, 800);
  if (restore && restore->width > 0 && restore->height > 0)
    params.bounds.set_size(gfx::Size(restore->width, restore->height));
  if (restore && restore->maximized)
    params.show_state = ui::mojom::WindowShowState::kMaximized;
  params.wm_class_name = "velocity";
  params.wm_class_class = "Velocity";
  self->widget_->Init(std::move(params));
  self->RegisterAccelerators();

  // A new normal window after the last one closed (e.g. Ctrl+N from a
  // private window): resume saving the session.
  if (SessionStore* store = self->session_store()) store->Unfreeze();
  if (restore && !restore->workspaces.empty()) {
    // Rebuild every workspace (tabs restored lazily: nothing loads until
    // shown), then bring the saved current one forward.
    self->restoring_ = true;
    self->workspaces_.clear();
    for (const WorkspaceState& saved : restore->workspaces) {
      for (const TabState& tab : saved.tabs) {
        auto contents = self->NewContents();
        RestoreTab(contents.get(), tab);
        self->AddTab(std::move(contents), self->tabs_.size(),
                     /*foreground=*/false);
      }
      Workspace ws;
      ws.name = SanitizeProfileName(saved.name);
      if (ws.name.empty()) ws.name = self->NextWorkspaceName();
      ws.color = std::clamp(saved.color, 0, kProfileColorCount - 1);
      ws.tabs = std::move(self->tabs_);
      self->tabs_.clear();
      ws.active = static_cast<size_t>(std::max(saved.active, 0));
      // Indices were validated by ParseSession (two distinct existing tabs).
      if (saved.split_left >= 0 &&
          static_cast<size_t>(saved.split_right) < ws.tabs.size()) {
        ws.split = {
            reinterpret_cast<uintptr_t>(ws.tabs[saved.split_left].get()),
            reinterpret_cast<uintptr_t>(ws.tabs[saved.split_right].get())};
      }
      self->workspaces_.push_back(std::move(ws));
    }
    self->restoring_ = false;
    self->current_ws_ = static_cast<size_t>(std::clamp(
        restore->current, 0, static_cast<int>(self->workspaces_.size()) - 1));
    Workspace& current = self->workspaces_[self->current_ws_];
    self->tabs_ = std::move(current.tabs);
    current.tabs.clear();
    self->split_ = current.split;
    static_cast<PageArea*>(self->page_area_.get())
        ->SetRatio(restore->split_ratio_permille / 1000.0f);
    for (const ClosedTabState& closed : restore->closed) {
      self->closed_tabs_.push_back(
          {closed.tab, static_cast<size_t>(std::max(closed.index, 0))});
    }
  }
  if (adopted) {  // a tab dragged out of another window: moved, not reloaded
    self->AddTab(std::move(adopted), self->tabs_.size(), /*foreground=*/true);
  } else if (url.is_valid() || self->tabs_.empty()) {
    auto* contents =
        self->AddTab(self->NewContents(), self->tabs_.size(), /*foreground=*/true);
    if (url.is_valid()) {
      contents->GetController().LoadURLWithParams(
          content::NavigationController::LoadURLParams(url));
    } else {
      OpenNewTabPage(contents);
    }
  } else {
    self->SelectTab(std::min(self->workspaces_[self->current_ws_].active,
                             self->tabs_.size() - 1));
  }

  static bool first_window = true;
  if (first_window) {
    first_window = false;
    RecordFirstPaint(self->active());
  }
  self->widget_->Show();
#if defined(VELOCITY_TEST_AUTOMATION)
  // Developer builds: opens a new tab (as Ctrl+T does) after N ms, for the
  // new-tab flash check; test input can't press the window's shortcuts.
  if (int ms = 0; base::StringToInt(
                      base::CommandLine::ForCurrentProcess()
                          ->GetSwitchValueASCII("velocity-test-new-tab-after"),
                      &ms) &&
                  ms > 0) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<VelocityWindow> w) {
              if (w) w->NewTab();
            },
            self->weak_factory_.GetWeakPtr()),
        base::Milliseconds(ms));
  }
#endif
  const GURL& shown = self->active()->GetVisibleURL();
  if (IsBlankPage(shown)) {
    self->FocusOmnibox();
  } else {
    self->ActiveWebView()->RequestFocus();
  }
  self->UpdateWorkspaceUI();
  ProfileManager::Get()->OnWindowsChanged(
      static_cast<VelocityBrowserContext*>(ctx), /*opened=*/true);
  return self;
}

// static
bool VelocityWindow::ActivateWindowFor(content::BrowserContext* ctx) {
  for (auto it = Windows().rbegin(); it != Windows().rend(); ++it) {
    if ((*it)->browser_context_ == ctx) {
      (*it)->widget_->Activate();
      return true;
    }
  }
  return false;
}

// static
void VelocityWindow::CloseWindowsFor(content::BrowserContext* ctx) {
  for (VelocityWindow* window : Windows()) {
    if (window->browser_context_ == ctx) window->widget_->Close();
  }
}

// static
bool VelocityWindow::OnlyWindowsOf(content::BrowserContext* ctx) {
  for (VelocityWindow* window : Windows()) {
    auto* c = static_cast<VelocityBrowserContext*>(
        window->browser_context_.get());
    if (c->original() != ctx) return false;
  }
  return true;
}

VelocityBrowserContext* VelocityWindow::original_profile() {
  return static_cast<VelocityBrowserContext*>(browser_context_.get())
      ->original();
}

void VelocityWindow::UpdateProfileUI() {
  ProfileManager* pm = ProfileManager::Get();
  const ProfileInfo* info = pm ? pm->InfoFor(browser_context_) : nullptr;
  if (info && avatar_) {
    std::u16string name = base::UTF8ToUTF16(info->name);
    style::SetAvatar(avatar_, name, ProfileColor(info->color));
    avatar_->SetTooltipText(name + u" (switch profile)");
    avatar_->GetViewAccessibility().SetName(u"Profile: " + name);
  }
  UpdateToolbar();  // title shows the profile when there are several
}

// static
bool VelocityWindow::HasWindowFor(content::BrowserContext* ctx) {
  for (VelocityWindow* window : Windows()) {
    if (window->browser_context_ == ctx) return true;
  }
  return false;
}

// static
void VelocityWindow::ForgetClosedTabsSince(content::BrowserContext* ctx,
                                           base::Time begin) {
  for (VelocityWindow* window : Windows()) {
    if (window->browser_context_ != ctx) continue;
    std::erase_if(window->closed_tabs_, [&](const ClosedTab& closed) {
      return TabVisitedSince(closed.state, begin);
    });
  }
  // Rewrite the session file now, not on the next tab change.
  if (auto* store =
          static_cast<VelocityBrowserContext*>(ctx)->session_store()) {
    store->MarkDirty();
  }
}

// static
SessionState VelocityWindow::CaptureSession(content::BrowserContext* ctx) {
  SessionState state;
  for (VelocityWindow* window : Windows()) {
    if (window->browser_context_ != ctx || window->tabs_.empty()) continue;
    WindowState w;
    for (size_t i = 0; i < window->workspaces_.size(); ++i) {
      const Workspace& ws = window->workspaces_[i];
      const bool current = i == window->current_ws_;
      const auto& tabs = current ? window->tabs_ : ws.tabs;
      WorkspaceState saved;
      saved.name = ws.name;
      saved.color = ws.color;
      for (const auto& tab : tabs) saved.tabs.push_back(CaptureTab(tab.get()));
      saved.active =
          static_cast<int>(current ? window->active_index_ : ws.active);
      if (const auto& split = current ? window->split_ : ws.split) {
        for (size_t t = 0; t < tabs.size(); ++t) {
          const auto id = reinterpret_cast<uintptr_t>(tabs[t].get());
          if (id == split->first) saved.split_left = static_cast<int>(t);
          if (id == split->second) saved.split_right = static_cast<int>(t);
        }
        if (saved.split_left < 0 || saved.split_right < 0)
          saved.split_left = saved.split_right = -1;
      }
      w.workspaces.push_back(std::move(saved));
    }
    w.current = static_cast<int>(window->current_ws_);
    w.maximized = window->widget_->IsMaximized();
    const gfx::Size size = window->widget_->GetRestoredBounds().size();
    w.width = size.width();
    w.height = size.height();
    w.split_ratio_permille = static_cast<int>(
        static_cast<PageArea*>(window->page_area_.get())->ratio() * 1000);
    for (const ClosedTab& closed : window->closed_tabs_) {
      w.closed.push_back({closed.state, static_cast<int>(closed.index)});
    }
    state.windows.push_back(std::move(w));
  }
  return state;
}

PrefService* VelocityWindow::prefs() {
  return static_cast<VelocityBrowserContext*>(browser_context_.get())->prefs();
}

void VelocityWindow::OnSearchEngineChanged() {
  const prefs::SearchEngine& engine =
      prefs::SearchEngineById(prefs()->GetString(prefs::kSearchEngine));
  omnibox_->SetPlaceholderText(u"Search " + std::u16string(engine.name) +
                               u" or type a URL");
}

void VelocityWindow::OnWebsiteAppearanceChanged() {
  // Pages re-read their preferences (ContentBrowserClient::
  // OverrideWebPreferences) and switch prefers-color-scheme live.
  for (const auto& tab : tabs_) tab->NotifyPreferencesChanged();
  for (const Workspace& ws : workspaces_) {
    for (const auto& tab : ws.tabs) tab->NotifyPreferencesChanged();
  }
}

SessionStore* VelocityWindow::session_store() {
  return static_cast<VelocityBrowserContext*>(browser_context_.get())
      ->session_store();
}

void VelocityWindow::ReopenClosedTab() {
  if (closed_tabs_.empty()) return;
  ClosedTab closed = std::move(closed_tabs_.back());
  closed_tabs_.pop_back();
  auto contents = NewContents();
  RestoreTab(contents.get(), closed.state);
  AddTab(std::move(contents), closed.index, /*foreground=*/true);
}

// static
void VelocityWindow::CloseAllWindows() {
  if (Windows().empty()) {
    if (QuitClosure()) std::move(QuitClosure()).Run();
    return;
  }
  auto copy = Windows();
  for (VelocityWindow* w : copy) w->widget_->Close();
}

// static
void VelocityWindow::CloseAll() {
  auto copy = Windows();
  for (auto* w : copy) delete w;
}

VelocityWindow::VelocityWindow(content::BrowserContext* ctx)
    : browser_context_(ctx) {
  Windows().push_back(this);
  workspaces_.push_back({"Workspace 1", 0});

  delegate_ = std::make_unique<views::WidgetDelegate>();
  delegate_->SetTitle(u"VELOCITY");
  delegate_->SetHasWindowSizeControls(true);
  delegate_->RegisterWindowClosingCallback(base::BindOnce(
      &VelocityWindow::OnWindowClosing, weak_factory_.GetWeakPtr()));
  auto* root = delegate_->SetContentsView(std::make_unique<views::View>());
  const bool is_private = browser_context_->IsOffTheRecord();
  const style::Palette& palette =
      is_private ? style::kPrivatePalette : style::kNormalPalette;
  root->SetBackground(views::CreateSolidBackground(palette.frame));

  // Vertical: tab strip, toolbar, then the page takes all remaining space.
  auto* layout = root->SetLayoutManager(
      std::make_unique<views::BoxLayout>(views::BoxLayout::Orientation::kVertical));
  layout->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kStretch);

  tab_strip_ =
      root->AddChildView(std::make_unique<TabStripView>(this, is_private));

  auto toolbar = std::make_unique<views::View>();
  toolbar->SetBackground(views::CreateSolidBackground(palette.toolbar));
  auto* bar = toolbar->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(5, 8),
      /*between_child_spacing=*/4));
  bar->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kCenter);

  auto weak = weak_factory_.GetWeakPtr();
  back_ = toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w && w->active()) w->active()->GetController().GoBack();
          },
          weak),
      vector_icons::kArrowBackIcon, u"Back (Alt+Left)"));
  forward_ = toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w && w->active()) w->active()->GetController().GoForward();
          },
          weak),
      vector_icons::kArrowForwardIcon, u"Forward (Alt+Right)"));
  toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w && w->active()) {
              w->active()->GetController().Reload(content::ReloadType::NORMAL,
                                                  true);
            }
          },
          weak),
      vector_icons::kRefreshIcon, u"Reload (Ctrl+R)"));
  omnibox_ = toolbar->AddChildView(std::make_unique<OmniboxField>(
      base::BindRepeating(&VelocityWindow::HideSuggestions, weak)));
  omnibox_->set_controller(this);
  omnibox_->SetAccessibleName(u"Address and search bar");
  // Placeholder names the chosen search engine; set in OnSearchEngineChanged().
  omnibox_->SetProperty(views::kMarginsKey, gfx::Insets::VH(0, 6));
  bar->SetFlexForView(omnibox_, 1);  // omnibox takes the toolbar's spare width
  toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w) w->ToggleSplit();
          },
          weak),
      icons::kSplitScreen, u"Split screen (Ctrl+\\)"));
  shield_ = toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (!w || !w->active() || !w->privacy_toggle_.ShouldOpenOnClick())
              return;
            w->privacy_toggle_.Track(ShowPrivacyBubble(
                w->shield_, w->browser_context_,
                w->active()->GetLastCommittedURL(),
                base::BindRepeating(
                    [](base::WeakPtr<VelocityWindow> w) {
                      if (!w || !w->active()) return;
                      w->UpdateShield();
                      // Takes effect on the next load of the page.
                      w->active()->GetController().Reload(
                          content::ReloadType::NORMAL, /*check_for_repost=*/true);
                    },
                    w)));
          },
          weak),
      icons::kShield, u"Tracker blocking"));
  // Extensions button + each extension's toolbar icon.
  toolbar->AddChildView(extension_hooks::CreateToolbarItems(this));
  star_ = toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w) w->ToggleBookmarkForActiveTab();
          },
          weak),
      icons::kStarOutline, u"Bookmark this page (Ctrl+D)"));
  downloads_button_ = toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w && w->downloads_toggle_.ShouldOpenOnClick())
              w->ShowDownloadsBubble();
          },
          weak),
      vector_icons::kDownloadIcon, u"Downloads (Ctrl+J)"));
  downloads_button_->SetVisible(false);  // appears with the first download
  workspace_button_ = toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w && w->workspaces_toggle_.ShouldOpenOnClick()) {
              w->workspaces_toggle_.Track(
                  ShowWorkspacesBubble(w->workspace_button_, w));
            }
          },
          weak),
      icons::kWorkspaces, u"Workspaces"));
  toolbar->AddChildView(style::MakeIconButton(
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w) w->ShowInternalPage(kSettingsHost);
          },
          weak),
      vector_icons::kSettingsIcon, u"Settings"));
  avatar_ = toolbar->AddChildView(style::MakeAvatarButton(base::BindRepeating(
      [](base::WeakPtr<VelocityWindow> w) {
        if (!w || !w->profiles_toggle_.ShouldOpenOnClick()) return;
        w->profiles_toggle_.Track(ShowProfilesBubble(
            w->avatar_, w->browser_context_,
            base::BindRepeating(
                [](base::WeakPtr<VelocityWindow> w) {
                  if (w) w->ShowInternalPage(kProfilesHost);
                },
                w)));
      },
      weak)));
  avatar_->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 4, 0, 2));
  toolbar_ = root->AddChildView(std::move(toolbar));

  bookmark_bar_ = root->AddChildView(std::make_unique<BookmarkBarView>(
      bookmark_model(),
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w, const GURL& url,
             WindowOpenDisposition disposition) {
            if (w) w->OpenURL(url, disposition);
          },
          weak),
      palette.toolbar));
  if (bookmark_model()) bookmark_model()->AddObserver(this);

  // Settings take effect live in every window.
  pref_change_registrar_.Init(prefs());
  pref_change_registrar_.Add(
      prefs::kSearchEngine,
      base::BindRepeating(&VelocityWindow::OnSearchEngineChanged,
                          base::Unretained(this)));
  pref_change_registrar_.Add(
      prefs::kWebsiteAppearance,
      base::BindRepeating(&VelocityWindow::OnWebsiteAppearanceChanged,
                          base::Unretained(this)));
  pref_change_registrar_.Add(
      prefs::kShowBookmarksBar,
      base::BindRepeating(
          [](VelocityWindow* w) {
            w->bookmark_bar_->SetUserVisible(
                w->prefs()->GetBoolean(prefs::kShowBookmarksBar));
          },
          base::Unretained(this)));
  bookmark_bar_->SetUserVisible(prefs()->GetBoolean(prefs::kShowBookmarksBar));
  OnSearchEngineChanged();
  if (ProfileManager* profiles = ProfileManager::Get()) {
    profiles_subscription_ = profiles->AddObserver(base::BindRepeating(
        &VelocityWindow::UpdateProfileUI, base::Unretained(this)));
  }
  UpdateProfileUI();
  // Background tab management (cheap: walks this window's tab list). 15 s
  // keeps short profile delays (Gaming freezes after 30 s) accurate.
  suspend_timer_.Start(FROM_HERE, base::Seconds(15),
                       base::BindRepeating(&VelocityWindow::SuspendIdleTabs,
                                           base::Unretained(this)));
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "suspend-idle-tabs-after-seconds")) {
    suspend_timer_.Start(FROM_HERE, base::Seconds(1),
                         base::BindRepeating(&VelocityWindow::SuspendIdleTabs,
                                             base::Unretained(this)));
  }
  download_manager_ = browser_context_->GetDownloadManager();
  static_cast<VelocityBrowserContext*>(browser_context_.get())
      ->EnsureDownloadHistory();
  download_manager_->AddObserver(this);
  {  // downloads that started before this window existed
    content::DownloadManager::DownloadVector existing;
    download_manager_->GetAllDownloads(&existing);
    for (download::DownloadItem* item : existing) {
      item->AddObserver(this);
      observed_downloads_.insert(item);
    }
    UpdateDownloadsButton();
  }

  auto page_area = std::make_unique<PageArea>();
  page_area->SetBackground(views::CreateSolidBackground(palette.frame));
  web_view_ = page_area->AddChildView(
      std::make_unique<PageWebView>(browser_context_, palette.frame));
  divider_ = page_area->AddChildView(std::make_unique<SplitDivider>(
      base::BindRepeating(&VelocityWindow::OnDividerDragged,
                          base::Unretained(this)),
      base::BindRepeating(
          [](VelocityWindow* w) {
            static_cast<PageArea*>(w->page_area_.get())->SetRatio(0.5f);
          },
          base::Unretained(this))));
  split_view_ = page_area->AddChildView(
      std::make_unique<PageWebView>(browser_context_, palette.frame));
  divider_->SetVisible(false);
  split_view_->SetVisible(false);
  page_area->SetViews(web_view_, divider_, split_view_);
  page_area_ = root->AddChildView(std::move(page_area));
  layout->SetFlexForView(page_area_, 1);  // pages take the spare height
}

VelocityWindow::~VelocityWindow() {
  weak_factory_.InvalidateWeakPtrs();
  pref_change_registrar_.RemoveAll();
  if (bookmark_model()) bookmark_model()->RemoveObserver(this);
  for (download::DownloadItem* item : observed_downloads_)
    item->RemoveObserver(this);
  observed_downloads_.clear();
  if (download_manager_) download_manager_->RemoveObserver(this);
  SessionStore* store = session_store();
  auto* context = static_cast<VelocityBrowserContext*>(browser_context_.get());
  std::erase(Windows(), this);
  extension_hooks::OnWindowClosed(this);  // chrome.windows.onRemoved
  if (widget_ && widget_->GetFocusManager())
    widget_->GetFocusManager()->UnregisterAccelerators(this);
  web_view_->SetWebContents(nullptr);
  split_view_->SetWebContents(nullptr);
  web_view_ = nullptr;
  split_view_ = nullptr;
  divider_ = nullptr;
  page_area_ = nullptr;
  tab_strip_ = nullptr;
  toolbar_ = nullptr;
  bookmark_bar_ = nullptr;
  star_ = nullptr;
  shield_ = nullptr;
  downloads_button_ = nullptr;
  workspace_button_ = nullptr;
  avatar_ = nullptr;
  omnibox_ = nullptr;
  back_ = nullptr;
  forward_ = nullptr;
  // The suggestion popup is a child window of widget_ and points at it:
  // it goes first.
  omnibox_popup_.reset();
  widget_.reset();  // destroys the views tree
  delegate_.reset();
  tabs_.clear();
  workspaces_.clear();  // tabs parked in other workspaces
  // Other windows remain: drop this one from the saved session (no-op once
  // the store is frozen at the profile's last window).
  if (store) store->MarkDirty();
  // Tell the profile manager (remembers open profiles for next start, and
  // destroys a private profile once its last window is gone).
  if (ProfileManager* profiles = ProfileManager::Get())
    profiles->OnWindowsChanged(context, /*opened=*/false);
  if (Windows().empty() && QuitClosure()) std::move(QuitClosure()).Run();
}

content::WebContents* VelocityWindow::active() const {
  return active_index_ < tabs_.size() ? tabs_[active_index_].get() : nullptr;
}

int VelocityWindow::IndexOf(const content::WebContents* contents) const {
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i].get() == contents) return static_cast<int>(i);
  }
  return -1;
}

std::unique_ptr<content::WebContents> VelocityWindow::NewContents(
    scoped_refptr<content::SiteInstance> site) {
  std::unique_ptr<content::WebContents> contents =
      site ? content::WebContents::Create(
                 content::WebContents::CreateParams(browser_context_, site))
           : content::WebContents::Create(
                 content::WebContents::CreateParams(browser_context_));
  ApplyFingerprintingDefenses(contents.get());  // before anything loads
  return contents;
}

content::WebContents* VelocityWindow::AddTab(
    std::unique_ptr<content::WebContents> contents,
    size_t index,
    bool foreground) {
  index = std::min(index, tabs_.size());
  contents->SetDelegate(this);
  HistoryTabHelper::CreateForWebContents(contents.get());
  ApplyFingerprintingDefenses(contents.get());  // popups made by Chromium
  permissions::PermissionRequestManager::CreateForWebContents(contents.get());
  TrackerLearnerTabHelper::CreateForWebContents(contents.get());
  AdMuteTabHelper::CreateForWebContents(contents.get());
  FaviconTabHelper::CreateForWebContents(contents.get());
  DownloadLimiter::CreateForWebContents(contents.get());
  extension_hooks::AttachToTab(contents.get());  // content scripts' APIs
  auto* raw = contents.get();
  tabs_.insert(tabs_.begin() + index, std::move(contents));
  if ((foreground || tabs_.size() == 1) && !restoring_) {
    SelectTab(index);
  } else {
    if (tabs_.size() > 1 && index <= active_index_) ++active_index_;
    // Background tabs start hidden: lower priority, and they can be frozen.
    if (!restoring_) {
      raw->WasHidden();
      MarkTabHidden(raw);
    }
    UpdateTabStrip();
  }
  if (auto* store = session_store()) store->MarkDirty();
  return raw;
}

void VelocityWindow::SelectTab(size_t index) {
  if (index >= tabs_.size()) return;
  active_index_ = index;
  // Restored tabs load on first show (no-op for tabs that already loaded).
  tabs_[index]->GetController().LoadIfNecessary();
  UpdatePageViews();
  omnibox_edited_ = false;  // unsent edits belong to the tab we left
  HideSuggestions();
  UpdateToolbar();
  UpdateTabStrip();
  const GURL& url = active()->GetVisibleURL();
  if (IsBlankPage(url)) {
    FocusOmnibox();
  } else {
    ActiveWebView()->RequestFocus();
  }
  if (auto* store = session_store()) store->MarkDirty();
}

void VelocityWindow::CloseTab(size_t index) {
  if (index >= tabs_.size()) return;
  if (tabs_.size() == 1) {  // last tab closes the window
    widget_->Hide();  // gone from screen now; teardown continues unseen
    widget_->Close();
    return;
  }
  // Remember it for Ctrl+Shift+T (pages only; an untouched new tab isn't
  // worth reopening).
  TabState closed = CaptureTab(tabs_[index].get());
  if (!IsUntouchedNewTab(closed)) {
    closed_tabs_.push_back({std::move(closed), index});
    if (closed_tabs_.size() > kMaxClosedTabs)
      closed_tabs_.erase(closed_tabs_.begin());
  }
  const bool was_active = index == active_index_;
  const size_t next = ActiveIndexAfterClose(index, active_index_, tabs_.size());
  if (InSplit(index)) split_.reset();  // closing either half ends the split
  for (views::WebView* view : {web_view_.get(), split_view_.get()}) {
    if (view->web_contents() == tabs_[index].get())
      view->SetWebContents(nullptr);
  }
  std::unique_ptr<content::WebContents> doomed = std::move(tabs_[index]);
  tabs_.erase(tabs_.begin() + index);
  active_index_ = next;
  if (was_active) {
    SelectTab(next);
  } else {
    UpdatePageViews();  // the split may have ended
    UpdateTabStrip();
  }
  if (auto* store = session_store()) store->MarkDirty();
  // `doomed` is destroyed here, after the view no longer references it.
}

void VelocityWindow::MoveTab(size_t from, size_t to) {
  if (from >= tabs_.size() || to >= tabs_.size() || from == to) return;
  content::WebContents* was_active = active();
  std::unique_ptr<content::WebContents> moving = std::move(tabs_[from]);
  tabs_.erase(tabs_.begin() + from);
  tabs_.insert(tabs_.begin() + to, std::move(moving));
  active_index_ = static_cast<size_t>(IndexOf(was_active));
  // A split's left/right follow tab order.
  if (split_) {
    int a = -1, b = -1;
    for (size_t i = 0; i < tabs_.size(); ++i) {
      if (IdOf(i) == split_->first || IdOf(i) == split_->second)
        (a < 0 ? a : b) = static_cast<int>(i);
    }
    if (a >= 0 && b >= 0) split_ = {IdOf(a), IdOf(b)};
    UpdatePageViews();
  }
  UpdateTabStrip();
  if (auto* store = session_store()) store->MarkDirty();
}

void VelocityWindow::SplitTabs(size_t dragged, size_t target) {
  if (dragged >= tabs_.size() || target >= tabs_.size() || dragged == target)
    return;
  // Put the carried tab right after its partner, so the pair sits together
  // (it is drawn as one tab-sized unit).
  content::WebContents* carried = tabs_[dragged].get();
  const size_t to = dragged < target ? target : target + 1;
  if (to != dragged) MoveTab(dragged, to);
  // After the move the partner is directly to the left of the carried tab.
  const size_t a = static_cast<size_t>(IndexOf(carried));
  split_ = {IdOf(a - 1), IdOf(a)};
  SelectTab(a);  // the tab you carried becomes the active half
}

std::unique_ptr<content::WebContents> VelocityWindow::RemoveTab(
    size_t index) {
  if (InSplit(index)) split_.reset();
  for (views::WebView* view : {web_view_.get(), split_view_.get()}) {
    if (view->web_contents() == tabs_[index].get())
      view->SetWebContents(nullptr);
  }
  std::unique_ptr<content::WebContents> removed = std::move(tabs_[index]);
  tabs_.erase(tabs_.begin() + index);
  if (!tabs_.empty()) {
    if (index == active_index_) {
      SelectTab(std::min(index, tabs_.size() - 1));
    } else {
      if (index < active_index_) --active_index_;
      UpdatePageViews();
      UpdateTabStrip();
    }
  }
  if (auto* store = session_store()) store->MarkDirty();
  return removed;
}

void VelocityWindow::DetachTab(size_t index) {
  // Dragging out the only tab would just reopen the same window.
  if (index >= tabs_.size() || tabs_.size() < 2) return;
  // The live page (history, scroll, form state) moves to its own window.
  Create(browser_context_, GURL(), nullptr, RemoveTab(index));
}

void VelocityWindow::OnTabDragStarted() {
  // Wayland: start the window-drag session now, while the button is held,
  // so a tab pulled out mid-drag can become a window that follows the
  // pointer (no-op where the platform doesn't need it).
  if (widget_->IsMoveLoopSupported())
    widget_->PrepareForMoveLoop(views::Widget::MoveLoopSource::kMouse);
}

void VelocityWindow::TearOutTab(size_t index, const gfx::Vector2d& grab_offset) {
  if (index >= tabs_.size()) return;
  // Only tab: the whole window follows the pointer. Otherwise the tab moves
  // into a new window, which follows the pointer.
  VelocityWindow* moving =
      tabs_.size() == 1
          ? this
          : Create(browser_context_, GURL(), nullptr, RemoveTab(index));
  if (!moving->widget_->IsMoveLoopSupported()) return;
  widget_->ReleaseCapture();  // the pointer now belongs to the moving window

  base::WeakPtr<VelocityWindow> moving_weak = moving->weak_factory_.GetWeakPtr();
  MovingWindow() = moving_weak;
  PendingMerge() = {};
  // While the window follows the pointer, all pointer events go to it, so
  // other windows can't notice it passing over. Instead ask the platform
  // which of our windows is under the pointer (Wayland: known from the
  // drag's enter events), every 30 ms, only during the drag.
  base::RepeatingTimer probe;
  probe.Start(FROM_HERE, base::Milliseconds(30),
              base::BindRepeating(&VelocityWindow::ProbeMergeTarget,
                                  moving_weak));
  // Nested loop: the window follows the pointer until the button is released
  // or another window's tab strip claims the tab (AttachDraggedTab).
  moving->widget_->RunMoveLoop(grab_offset,
                               views::Widget::MoveLoopSource::kMouse,
                               views::Widget::MoveLoopEscapeBehavior::kDontHide);
  probe.Stop();
  MovingWindow() = nullptr;
  MergeTarget merge = std::exchange(PendingMerge(), {});
  if (!merge.window || !moving_weak || moving_weak->tabs_.size() != 1) return;

  // Combine: the tab (live, nothing reloads) joins the other window and the
  // emptied window closes.
  VelocityWindow* from = moving_weak.get();
  VelocityWindow* into = merge.window.get();
  std::unique_ptr<content::WebContents> tab = from->RemoveTab(0);
  from->widget_->Hide();
  from->widget_->Close();
  into->AddTab(std::move(tab), merge.index, /*foreground=*/true);
  into->widget_->Activate();
}

// static
void VelocityWindow::ProbeMergeTarget(base::WeakPtr<VelocityWindow> moving) {
  if (!moving || PendingMerge().window) return;
  display::Screen* screen = display::Screen::Get();
  const gfx::Point cursor = screen->GetCursorScreenPoint();
  gfx::NativeWindow under = screen->GetLocalProcessWindowAtPoint(
      cursor, {moving->widget_->GetNativeWindow()});
  if (!under) return;
  for (VelocityWindow* w : Windows()) {
    if (w == moving.get() || w->widget_->GetNativeWindow() != under) continue;
    if (!w->CanAttachDraggedTab()) return;
    gfx::Point in_strip = cursor;
    views::View::ConvertPointFromScreen(w->tab_strip_, &in_strip);
    if (in_strip.y() >= 0 && in_strip.y() <= w->tab_strip_->height())
      w->AttachDraggedTab(w->tab_strip_->InsertionIndexAt(in_strip.x()));
    return;
  }
}

bool VelocityWindow::CanAttachDraggedTab() {
  VelocityWindow* moving = MovingWindow().get();
  // Same profile only (never private <-> normal, never across profiles).
  return moving && moving != this && !PendingMerge().window &&
         moving->browser_context_ == browser_context_;
}

void VelocityWindow::AttachDraggedTab(size_t index) {
  if (!CanAttachDraggedTab()) return;
  PendingMerge() = {weak_factory_.GetWeakPtr(), index};
  MovingWindow()->widget_->EndMoveLoop();  // TearOutTab finishes the move
}

std::string VelocityWindow::NextWorkspaceName() const {
  for (int n = 1;; ++n) {
    std::string name = "Workspace " + base::NumberToString(n);
    bool used = false;
    for (const Workspace& ws : workspaces_) used |= ws.name == name;
    if (!used) return name;
  }
}

void VelocityWindow::ParkCurrentWorkspace() {
  // Pages stop being shown (they keep running, like background tabs).
  MarkTabHidden(web_view_->web_contents());
  MarkTabHidden(split_view_->web_contents());
  web_view_->SetWebContents(nullptr);
  split_view_->SetWebContents(nullptr);
  Workspace& ws = workspaces_[current_ws_];
  ws.tabs = std::move(tabs_);
  tabs_.clear();
  ws.active = active_index_;
  ws.split = split_;
  split_.reset();
  active_index_ = 0;
}

void VelocityWindow::SwitchWorkspace(size_t index) {
  if (index >= workspaces_.size() || index == current_ws_) return;
  ParkCurrentWorkspace();
  current_ws_ = index;
  Workspace& ws = workspaces_[index];
  tabs_ = std::move(ws.tabs);
  ws.tabs.clear();
  split_ = ws.split;
  if (tabs_.empty()) {
    OpenNewTabPage(AddTab(NewContents(), 0, /*foreground=*/true));
  } else {
    SelectTab(std::min(ws.active, tabs_.size() - 1));
  }
  UpdateWorkspaceUI();
  if (auto* store = session_store()) store->MarkDirty();
}

void VelocityWindow::NewWorkspace() {
  Workspace ws;
  ws.name = NextWorkspaceName();
  ws.color = static_cast<int>(workspaces_.size()) % kProfileColorCount;
  workspaces_.push_back(std::move(ws));
  SwitchWorkspace(workspaces_.size() - 1);  // starts with a new tab
}

void VelocityWindow::RenameWorkspace(size_t index, const std::string& name) {
  std::string clean = SanitizeProfileName(name);
  if (index >= workspaces_.size() || clean.empty()) return;
  workspaces_[index].name = clean;
  UpdateWorkspaceUI();
  if (auto* store = session_store()) store->MarkDirty();
}

void VelocityWindow::DeleteWorkspace(size_t index) {
  if (index >= workspaces_.size() || workspaces_.size() < 2) return;
  if (index == current_ws_)
    SwitchWorkspace(index == 0 ? 1 : index - 1);
  // Its tabs close; each can still be reopened with Ctrl+Shift+T.
  for (auto& tab : workspaces_[index].tabs) {
    TabState closed = CaptureTab(tab.get());
    if (!IsUntouchedNewTab(closed))
      closed_tabs_.push_back({std::move(closed), tabs_.size()});
  }
  while (closed_tabs_.size() > kMaxClosedTabs) closed_tabs_.erase(closed_tabs_.begin());
  workspaces_.erase(workspaces_.begin() + index);
  if (index < current_ws_) --current_ws_;
  UpdateWorkspaceUI();
  if (auto* store = session_store()) store->MarkDirty();
}

void VelocityWindow::CycleWorkspace(int delta) {
  SwitchWorkspace(CycleTabIndex(current_ws_, workspaces_.size(), delta));
}

std::vector<VelocityWindow::WorkspaceInfo> VelocityWindow::GetWorkspaces()
    const {
  std::vector<WorkspaceInfo> out;
  for (size_t i = 0; i < workspaces_.size(); ++i) {
    const size_t count =
        i == current_ws_ ? tabs_.size() : workspaces_[i].tabs.size();
    out.push_back({workspaces_[i].name, ProfileColor(workspaces_[i].color),
                   count, i == current_ws_});
  }
  return out;
}

void VelocityWindow::UpdateWorkspaceUI() {
  // The toolbar icon takes the current workspace's color; name on hover.
  const Workspace& ws = workspaces_[current_ws_];
  style::SetButtonIcon(workspace_button_, icons::kWorkspaces,
                       ProfileColor(ws.color));
  const std::u16string name = base::UTF8ToUTF16(ws.name);
  workspace_button_->SetTooltipText(
      u"Workspace: " + name + u"\nCtrl+Alt+\u2190/\u2192 to switch, Ctrl+Alt+N for new");
  workspace_button_->GetViewAccessibility().SetName(u"Workspaces, current: " +
                                                    name);
}

void VelocityWindow::SuspendIdleTabs() {
  if (auto* perf = PerformanceController::Get())
    ApplyTabPolicy(perf->TuningFor(browser_context_).tabs);
}

TabFacts VelocityWindow::FactsFor(content::WebContents* tab, bool shown) {
  TabFacts f;
  f.shown = shown;
  f.suspended = tab->GetController().NeedsReload();
  f.audible = tab->IsCurrentlyAudible();
  f.captured = tab->IsBeingCaptured();
  f.loading = tab->IsLoading();
  f.unsaved_warning = tab->NeedToFireBeforeUnloadOrUnloadEvents();
  const GURL& url = tab->GetVisibleURL();
  f.internal_page = url.SchemeIs(kVelocityScheme) ||
                    url.SchemeIs(content::kChromeUIScheme);
  f.device_or_pip =
      tab->HasPictureInPictureVideo() || tab->HasPictureInPictureDocument();
  for (auto cap : {content::WebContentsCapabilityType::kUSB,
                   content::WebContentsCapabilityType::kBluetoothConnected,
                   content::WebContentsCapabilityType::kBluetoothScanning,
                   content::WebContentsCapabilityType::kHID,
                   content::WebContentsCapabilityType::kSerial,
                   content::WebContentsCapabilityType::kGeolocation}) {
    f.device_or_pip |= tab->IsCapabilityActive(cap);
  }
  // Chromium refuses to freeze a page it considers visible.
  f.shown |= tab->GetVisibility() == content::Visibility::VISIBLE;
  f.frozen = IsFrozen(tab);
  f.idle = base::TimeTicks::Now() - LastSeen(tab);
  return f;
}

bool VelocityWindow::IsShown(size_t index) const {
  return index == active_index_ || (InSplit(active_index_) && InSplit(index));
}

void VelocityWindow::ApplyTabPolicy(const TabPolicy& policy) {
  bool changed = false;
  for (size_t i = 0; i < tabs_.size(); ++i) {
    const TabFacts f = FactsFor(tabs_[i].get(), IsShown(i));
    if (ShouldSuspend(f, policy))
      changed |= SuspendTab(tabs_[i], split_);
    else if (ShouldFreeze(f, policy))
      FreezeTab(tabs_[i].get());
  }
  for (size_t w = 0; w < workspaces_.size(); ++w) {
    if (w == current_ws_) continue;
    for (auto& tab : workspaces_[w].tabs) {
      const TabFacts f = FactsFor(tab.get(), /*shown=*/false);
      if (ShouldSuspend(f, policy))
        SuspendTab(tab, workspaces_[w].split);
      else if (ShouldFreeze(f, policy))
        FreezeTab(tab.get());
    }
  }
  if (changed) UpdateTabStrip();
}

bool VelocityWindow::SuspendIfAllowed(content::WebContents* target) {
  // Asked for explicitly: idle time doesn't matter, protections still do.
  auto allowed = [&](content::WebContents* tab, bool shown) {
    TabFacts f = FactsFor(tab, shown);
    f.idle = base::TimeDelta::Max();
    return ShouldSuspend(f, TabPolicy{base::TimeDelta(), base::Seconds(1)});
  };
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i].get() != target) continue;
    if (!allowed(target, IsShown(i)) || !SuspendTab(tabs_[i], split_))
      return false;
    UpdateTabStrip();
    return true;
  }
  for (size_t w = 0; w < workspaces_.size(); ++w) {
    if (w == current_ws_) continue;
    for (auto& tab : workspaces_[w].tabs) {
      if (tab.get() == target)
        return allowed(target, false) && SuspendTab(tab, workspaces_[w].split);
    }
  }
  return false;
}

// static
std::vector<VelocityWindow::TabStatus> VelocityWindow::TabsOf(
    content::BrowserContext* ctx) {
  std::vector<TabStatus> out;
  for (VelocityWindow* window : Windows()) {
    if (window->browser_context_ != ctx) continue;
    for (size_t w = 0; w < window->workspaces_.size(); ++w) {
      if (w == window->current_ws_) {
        for (size_t i = 0; i < window->tabs_.size(); ++i)
          out.push_back({window->tabs_[i].get(), window->IsShown(i)});
      } else {
        for (auto& tab : window->workspaces_[w].tabs)
          out.push_back({tab.get(), false});
      }
    }
  }
  return out;
}

// static
bool VelocityWindow::SuspendNow(content::BrowserContext* ctx,
                                content::WebContents* tab) {
  for (VelocityWindow* window : Windows()) {
    if (window->browser_context_ == ctx && window->SuspendIfAllowed(tab))
      return true;
  }
  return false;
}

bool VelocityWindow::SuspendTab(
    std::unique_ptr<content::WebContents>& slot,
    std::optional<std::pair<uintptr_t, uintptr_t>>& split) {
  TabState state = CaptureTab(slot.get());
  if (state.navigations.empty()) return false;  // blank tab: nothing to free
  // Same path as session restore: history + scroll kept, nothing loaded.
  std::unique_ptr<content::WebContents> light = NewContents();
  RestoreTab(light.get(), state);
  light->SetDelegate(this);
  HistoryTabHelper::CreateForWebContents(light.get());
  extension_hooks::AttachToTab(light.get(), slot.get());  // same tab id
  // Keep showing the page's icon on the suspended tab.
  FaviconTabHelper::CreateForWebContents(light.get());
  if (auto* old_icon = FaviconTabHelper::FromWebContents(slot.get()))
    FaviconTabHelper::FromWebContents(light.get())
        ->SetFavicon(old_icon->favicon());
  const auto old_id = reinterpret_cast<uintptr_t>(slot.get());
  const auto new_id = reinterpret_cast<uintptr_t>(light.get());
  if (split) {
    if (split->first == old_id) split->first = new_id;
    if (split->second == old_id) split->second = new_id;
  }
  slot = std::move(light);  // the old page (and its memory) goes away
  return true;
}

void VelocityWindow::NewTab() {
  OpenNewTabPage(AddTab(NewContents(), tabs_.size(), /*foreground=*/true));
}


void VelocityWindow::ShowInternalPage(const char* host) {
  for (size_t i = 0; i < tabs_.size(); ++i) {  // reuse an open tab
    const GURL& url = tabs_[i]->GetVisibleURL();  // velocity://... (virtual)
    if ((url.SchemeIs(kVelocityScheme) ||
         url.SchemeIs(content::kChromeUIScheme)) &&
        url.host() == host) {
      SelectTab(i);
      return;
    }
  }
  auto* contents = AddTab(NewContents(), active_index_ + 1, /*foreground=*/true);
  contents->GetController().LoadURLWithParams(
      content::NavigationController::LoadURLParams(VelocityPageURL(host)));
  web_view_->RequestFocus();
}

bookmarks::BookmarkModel* VelocityWindow::bookmark_model() {
  return static_cast<VelocityBrowserContext*>(browser_context_.get())
      ->bookmark_model();
}

void VelocityWindow::ToggleBookmarkForActiveTab() {
  if (!active()) return;
  ToggleBookmark(bookmark_model(), active()->GetLastCommittedURL(),
                 active()->GetTitle());
  UpdateStar();  // observer also fires; this covers the no-op case
}

void VelocityWindow::UpdateStar() {
  if (!star_) return;
  bookmarks::BookmarkModel* model = bookmark_model();
  const GURL url = active() ? active()->GetLastCommittedURL() : GURL();
  const bool can = model && model->loaded() && IsBookmarkableURL(url);
  const bool on = can && model->IsBookmarked(url);
  style::SetButtonEnabled(star_, can);
  if (on) {
    style::SetButtonIcon(star_, icons::kStarSolid, style::kAccent);
  } else {
    style::SetButtonIcon(star_, icons::kStarOutline);
  }
  star_->SetTooltipText(on ? u"Remove bookmark (Ctrl+D)"
                           : u"Bookmark this page (Ctrl+D)");
}

void VelocityWindow::OnDownloadCreated(content::DownloadManager* manager,
                                       download::DownloadItem* item) {
  item->AddObserver(this);
  observed_downloads_.insert(item);
  UpdateDownloadsButton();
  // A link that opened a new tab only to download a file leaves that tab
  // blank: close it (never the last tab, never one that showed a page).
  if (item->GetState() == download::DownloadItem::IN_PROGRESS) {
    content::WebContents* source =
        content::DownloadItemUtils::GetWebContents(item);
    if (source && IndexOf(source) >= 0 && tabs_.size() > 1 &&
        source->HasLiveOriginalOpenerChain() &&
        source->GetController().IsInitialBlankNavigation()) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(
                         [](base::WeakPtr<VelocityWindow> w,
                            base::WeakPtr<content::WebContents> tab) {
                           if (!w || !tab) return;
                           const int i = w->IndexOf(tab.get());
                           if (i >= 0 && w->tabs_.size() > 1 &&
                               tab->GetController().IsInitialBlankNavigation())
                             w->CloseTab(static_cast<size_t>(i));
                         },
                         weak_factory_.GetWeakPtr(), source->GetWeakPtr()));
    }
  }
  // New download: drop the bubble down from the button (active window only).
  // Not for downloads restored from the saved list at startup.
  if (widget_ && widget_->IsActive() && !item->IsTemporary() &&
      !item->IsTransient() &&
      item->GetState() == download::DownloadItem::IN_PROGRESS) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<VelocityWindow> w) {
                         if (w) w->ShowDownloadsBubble();
                       },
                       weak_factory_.GetWeakPtr()));
  }
}

void VelocityWindow::ShowDownloadsBubble() {
  if (!downloads_button_ || !download_manager_) return;
  downloads_button_->SetVisible(true);
  toolbar_->InvalidateLayout();
  if (downloads_toggle_.bubble()) {  // already open: just refresh it
    RefreshDownloadsBubble(downloads_toggle_.bubble());
    return;
  }
  downloads_toggle_.Track(velocity::ShowDownloadsBubble(
      downloads_button_, download_manager_,
      base::BindRepeating(
          [](base::WeakPtr<VelocityWindow> w) {
            if (w) w->ShowInternalPage(kDownloadsHost);
          },
          weak_factory_.GetWeakPtr())));
}

void VelocityWindow::ManagerGoingDown(content::DownloadManager* manager) {
  for (download::DownloadItem* item : observed_downloads_)
    item->RemoveObserver(this);
  observed_downloads_.clear();
  manager->RemoveObserver(this);
  download_manager_ = nullptr;
}

void VelocityWindow::OnDownloadUpdated(download::DownloadItem* item) {
  // A file type that can run code is waiting for Keep/Discard: make sure the
  // user sees the question (once per download, in the active window only).
  RefreshDownloadsBubble(downloads_toggle_.bubble());
  if (item->IsDangerous() &&
      item->GetState() == download::DownloadItem::IN_PROGRESS &&
      widget_ && widget_->IsActive() &&
      prompted_dangerous_.insert(item->GetGuid()).second) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<VelocityWindow> w) {
                         if (w) w->ShowDownloadsBubble();
                       },
                       weak_factory_.GetWeakPtr()));
  }
  UpdateDownloadsButton();
}

void VelocityWindow::OnDownloadDestroyed(download::DownloadItem* item) {
  item->RemoveObserver(this);
  observed_downloads_.erase(item);
  RefreshDownloadsBubble(downloads_toggle_.bubble());
  UpdateDownloadsButton();
}

void VelocityWindow::UpdateDownloadsButton() {
  if (!downloads_button_) return;
  // The button shows this session's downloads; older ones (restored from
  // the saved list) are on the downloads page (Ctrl+J) without it.
  static const base::Time session_start = base::Process::Current().CreationTime();
  size_t active = 0;
  bool any = false;
  for (download::DownloadItem* item : observed_downloads_) {
    const bool in_progress =
        item->GetState() == download::DownloadItem::IN_PROGRESS;
    if (in_progress) ++active;
    if (in_progress || item->GetStartTime() >= session_start) any = true;
  }
  if (downloads_button_->GetVisible() != any) {
    downloads_button_->SetVisible(any);
    toolbar_->InvalidateLayout();
  }
  style::SetButtonIcon(downloads_button_, vector_icons::kDownloadIcon,
                       active ? style::kAccent : style::kIcon);
  downloads_button_->SetTooltipText(
      active == 0 ? u"Downloads (Ctrl+J)"
                  : base::UTF8ToUTF16(base::NumberToString(active)) +
                        (active == 1 ? u" download in progress (Ctrl+J)"
                                     : u" downloads in progress (Ctrl+J)"));
}

void VelocityWindow::BookmarkModelChanged() {
  if (bookmark_bar_) bookmark_bar_->Rebuild();
  UpdateStar();
}

// static
const std::vector<VelocityWindow*>& VelocityWindow::AllWindows() {
  return Windows();
}

content::WebContents* VelocityWindow::OpenTabForExtension(const GURL& url,
                                                          size_t index,
                                                          bool active) {
  content::WebContents* tab = AddTab(NewContents(), index, active);
  tab->GetController().LoadURL(url, content::Referrer(),
                               ui::PAGE_TRANSITION_LINK, std::string());
  return tab;
}

bool VelocityWindow::HandleContextMenu(
    content::RenderFrameHost& render_frame_host,
    const content::ContextMenuParams& params) {
  return ShowPageContextMenu(this, render_frame_host, params);
}

void VelocityWindow::OpenURL(const GURL& url,
                             WindowOpenDisposition disposition) {
  if (!active() || !url.SchemeIsHTTPOrHTTPS()) return;
  OpenURLFromTab(active(),
                 content::OpenURLParams(url, content::Referrer(), disposition,
                                        ui::PAGE_TRANSITION_AUTO_BOOKMARK,
                                        /*is_renderer_initiated=*/false),
                 {});
}

uintptr_t VelocityWindow::IdOf(size_t index) const {
  return index < tabs_.size() ? reinterpret_cast<uintptr_t>(tabs_[index].get())
                              : 0;
}

bool VelocityWindow::InSplit(size_t index) const {
  const uintptr_t id = IdOf(index);
  return split_ && id && (split_->first == id || split_->second == id);
}

views::WebView* VelocityWindow::ActiveWebView() {
  return split_view_->GetVisible() &&
                 split_view_->web_contents() == active()
             ? split_view_.get()
             : web_view_.get();
}

void VelocityWindow::UpdateCrashedOverlays() {
  const std::array<views::WebView*, 2> views = {web_view_.get(),
                                                split_view_.get()};
  for (size_t i = 0; i < views.size(); ++i) {
    views::WebView* view = views[i];
    if (!view) continue;
    content::WebContents* wc = view->web_contents();
    const uintptr_t id = reinterpret_cast<uintptr_t>(wc);
    // SetWebContents() drops the overlay when the view shows another page.
    if (crash_overlay_for_[i] != id) crash_overlay_for_[i] = 0;
    const bool crashed = wc && wc->IsCrashed();
    if (crashed && !crash_overlay_for_[i]) {
      view->TakeCrashedOverlayView(MakeCrashedPage(
          wc->GetCrashedStatus(),
          base::BindRepeating(
              [](base::WeakPtr<content::WebContents> page) {
                if (page) {
                  page->GetController().Reload(content::ReloadType::NORMAL,
                                               /*check_for_repost=*/true);
                }
              },
              wc->GetWeakPtr())));
      crash_overlay_for_[i] = id;
    } else if (!crashed && crash_overlay_for_[i]) {
      view->TakeCrashedOverlayView(nullptr);  // shows the page again
      crash_overlay_for_[i] = 0;
    }
  }
}

void VelocityWindow::UpdatePageViews() {
  content::WebContents* left = active();
  content::WebContents* right = nullptr;
  if (InSplit(active_index_)) {
    for (const auto& tab : tabs_) {
      const auto id = reinterpret_cast<uintptr_t>(tab.get());
      if (id == split_->first) left = tab.get();
      if (id == split_->second) right = tab.get();
    }
  }
  // Pages leaving the screen start their idle clock now.
  for (content::WebContents* shown :
       {web_view_->web_contents(), split_view_->web_contents()}) {
    if (shown && shown != left && shown != right) MarkTabHidden(shown);
  }
  // A WebContents can be shown by one view at a time: detach first.
  if (web_view_->web_contents() != left) web_view_->SetWebContents(nullptr);
  if (split_view_->web_contents() != right)
    split_view_->SetWebContents(nullptr);
  web_view_->SetWebContents(left);
  split_view_->SetWebContents(right);
  UpdateCrashedOverlays();
  if (right) right->GetController().LoadIfNecessary();

  const bool split = right != nullptr;
  split_view_->SetVisible(split);
  divider_->SetVisible(split);
  // Thin outline marks the active half.
  for (views::WebView* view : {web_view_.get(), split_view_.get()}) {
    if (!split) {
      view->SetBorder(nullptr);
      continue;
    }
    view->SetBorder(views::CreateSolidBorder(
        2, view->web_contents() == active() ? style::kAccent
                                            : SkColorSetARGB(0, 0, 0, 0)));
  }
  page_area_->InvalidateLayout();
}

void VelocityWindow::ToggleSplit() {
  if (split_) {
    split_.reset();  // back to one page: the active half stays
  } else {
    if (tabs_.size() == 1)  // nothing to pair with: open a new tab
      OpenNewTabPage(AddTab(NewContents(), 1, /*foreground=*/false));
    const size_t other = active_index_ + 1 < tabs_.size() ? active_index_ + 1
                                                          : active_index_ - 1;
    // Left/right follow tab-strip order.
    split_ = {IdOf(std::min(active_index_, other)),
              IdOf(std::max(active_index_, other))};
  }
  SelectTab(active_index_);
}

void VelocityWindow::OnDividerDragged(int x) {
  if (page_area_->width() <= 0) return;
  static_cast<PageArea*>(page_area_.get())
      ->SetRatio(ClampSplitRatio(static_cast<float>(x) / page_area_->width()));
  if (auto* store = session_store()) store->MarkDirty();  // batched, ≤1/s
}

void VelocityWindow::FocusOmnibox() {
  omnibox_->RequestFocus();
  omnibox_->SelectAll(false);
}

void VelocityWindow::Navigate(const std::string& text) {
  GURL url = OmniboxTextToURL(
      text, prefs::SearchEngineById(prefs()->GetString(prefs::kSearchEngine)));
  HideSuggestions();
  if (!url.is_valid() || !active()) return;
  content::NavigationController::LoadURLParams p(url);
  p.transition_type = ui::PAGE_TRANSITION_TYPED;
  omnibox_edited_ = false;
  active()->GetController().LoadURLWithParams(p);
  ActiveWebView()->RequestFocus();
}

void VelocityWindow::UpdateToolbar() {
  content::WebContents* wc = active();
  if (!wc) return;
  style::SetButtonEnabled(back_, wc->GetController().CanGoBack());
  style::SetButtonEnabled(forward_, wc->GetController().CanGoForward());
  // Show the page's URL unless the user is mid-edit. (Focus alone is not
  // "editing": the omnibox can keep focus across a navigation.)
  if (!omnibox_edited_) {
    const GURL& url = wc->GetVisibleURL();
    std::u16string text = IsBlankPage(url)
                              ? std::u16string()
                              : base::UTF8ToUTF16(url.spec());
    if (omnibox_->GetText() != text) omnibox_->SetText(text);
  }
  std::u16string title = wc->GetTitle();
  std::u16string app = browser_context_->IsOffTheRecord()
                           ? u"VELOCITY Private"
                           : u"VELOCITY";
  // With several profiles, say which one this window belongs to.
  if (ProfileManager* pm = ProfileManager::Get();
      pm && pm->profiles().size() > 1) {
    if (const ProfileInfo* info = pm->InfoFor(browser_context_))
      app += u" · " + base::UTF8ToUTF16(info->name);
  }
  delegate_->SetTitle(title.empty() ? app : title + u" — " + app);
  UpdateStar();
  UpdateShield();
  extension_hooks::OnWindowUpdated(this);  // active tab, toolbar icons
}

void VelocityWindow::UpdateShield() {
  if (!shield_) return;
  const GURL url = active() ? active()->GetLastCommittedURL() : GURL();
  TrackerBlocker* blocker = TrackerBlocker::Get();
  const bool on =
      blocker &&
      (prefs()->GetBoolean(prefs::kBlockTrackers) ||
       prefs()->GetBoolean(prefs::kBlockAds)) &&
      !(url.SchemeIsHTTPOrHTTPS() &&
        blocker->IsAllowedOn(browser_context_, TrackerBlocker::SiteFor(url)));
  style::SetButtonIcon(shield_, on ? icons::kShield : icons::kShieldOff);
  shield_->SetTooltipText(on ? u"Trackers and ads are blocked"
                             : u"Trackers and ads are allowed on this site");
}

void VelocityWindow::UpdateTabStrip() {
  std::vector<TabInfo> infos;
  infos.reserve(tabs_.size());
  for (const auto& wc : tabs_) {
    std::u16string title = wc->GetTitle();
    const GURL& url = wc->GetVisibleURL();
    if (url.is_empty() || url.IsAboutBlank()) title.clear();  // "New Tab"
    const uintptr_t id = reinterpret_cast<uintptr_t>(wc.get());
    auto* icon = FaviconTabHelper::FromWebContents(wc.get());
    infos.push_back({title, wc->IsLoading(), id,
                     split_ && (split_->first == id || split_->second == id),
                     wc->GetController().NeedsReload(),
                     IsCapturing(wc.get()),
                     icon ? icon->favicon() : gfx::ImageSkia()});
  }
  tab_strip_->SetTabs(infos, active_index_);
}

void VelocityWindow::RegisterAccelerators() {
  views::FocusManager* fm = widget_->GetFocusManager();
  for (const Shortcut& s : kShortcuts) {
    fm->RegisterAccelerator(ui::Accelerator(s.key, s.modifiers),
                            ui::AcceleratorManager::kNormalPriority, this);
  }
}

bool VelocityWindow::AcceleratorPressed(const ui::Accelerator& accelerator) {
  const Shortcut* s = FindShortcut(accelerator);
  if (!s) return false;
  // Run after the current key event unwinds: closing a tab destroys the
  // WebContents that may be delivering this very event.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<VelocityWindow> w, Command cmd, int arg) {
            if (!w) return;
            content::WebContents* wc = w->active();
            switch (cmd) {
              case Command::kNewTab:
                w->NewTab();
                break;
              case Command::kCloseTab:
                w->tab_strip_->AnimateClose(w->active_index_);
                break;
              case Command::kNextTab:
              case Command::kPrevTab:
                w->SelectTab(CycleTabIndex(w->active_index_, w->tabs_.size(),
                                           cmd == Command::kNextTab ? 1 : -1));
                break;
              case Command::kSelectTab:
                if (auto i = TabIndexForNumberKey(arg, w->tabs_.size()))
                  w->SelectTab(*i);
                break;
              case Command::kShowHistory:
                w->ShowInternalPage(kHistoryHost);
                break;
              case Command::kShowBookmarks:
                w->ShowInternalPage(kBookmarksHost);
                break;
              case Command::kNewWindow:  // always a normal window
                Create(w->original_profile(), GURL());  // same profile
                break;
              case Command::kNewPrivateWindow:
                Create(ProfileManager::Get()->GetOrCreatePrivate(
                           w->original_profile()),
                       GURL());
                break;
              case Command::kNextWorkspace:
                w->CycleWorkspace(+1);
                break;
              case Command::kPrevWorkspace:
                w->CycleWorkspace(-1);
                break;
              case Command::kNewWorkspace:
                w->NewWorkspace();
                break;
              case Command::kToggleSplit:
                w->ToggleSplit();
                break;
              case Command::kReopenClosedTab:
                w->ReopenClosedTab();
                break;
              case Command::kShowDownloads:
                w->ShowInternalPage(kDownloadsHost);
                break;
              case Command::kShowPerformance:
                w->ShowInternalPage(kPerformanceHost);
                break;
              case Command::kToggleBookmark:
                w->ToggleBookmarkForActiveTab();
                break;
              case Command::kToggleBookmarkBar:  // a setting: persists
                w->prefs()->SetBoolean(
                    prefs::kShowBookmarksBar,
                    !w->prefs()->GetBoolean(prefs::kShowBookmarksBar));
                break;
              case Command::kFocusOmnibox:
                w->FocusOmnibox();
                break;
              case Command::kReload:
                if (wc) wc->GetController().Reload(content::ReloadType::NORMAL, true);
                break;
              case Command::kBack:
                if (wc && wc->GetController().CanGoBack())
                  wc->GetController().GoBack();
                break;
              case Command::kForward:
                if (wc && wc->GetController().CanGoForward())
                  wc->GetController().GoForward();
                break;
            }
          },
          weak_factory_.GetWeakPtr(), s->command, s->arg));
  return true;
}

bool VelocityWindow::CanHandleAccelerators() const {
  return true;
}

content::KeyboardEventProcessingResult VelocityWindow::PreHandleKeyboardEvent(
    content::WebContents* source,
    const input::NativeWebKeyboardEvent& event) {
  if (event.GetType() != blink::WebInputEvent::Type::kRawKeyDown)
    return content::KeyboardEventProcessingResult::NOT_HANDLED;
  ui::Accelerator accelerator =
      ui::GetAcceleratorFromNativeWebKeyboardEvent(event);
  if (FindShortcut(accelerator) && AcceleratorPressed(accelerator))
    return content::KeyboardEventProcessingResult::HANDLED;
  return content::KeyboardEventProcessingResult::NOT_HANDLED;
}

bool VelocityWindow::DidAddMessageToConsole(
    content::WebContents* source,
    blink::mojom::ConsoleMessageLevel,
    const std::u16string&,
    int32_t,
    const std::u16string&) {
  // Websites' console messages are theirs (DevTools still shows them); they
  // don't go to VELOCITY's log, which would flood the terminal and record
  // the addresses you visit. VELOCITY's own pages keep logging (returning
  // false hands them to content's default logging).
  return !source->GetLastCommittedURL().SchemeIs(content::kChromeUIScheme);
}

bool VelocityWindow::HandleKeyboardEvent(
    content::WebContents* source,
    const input::NativeWebKeyboardEvent& event) {
  return unhandled_keyboard_.HandleKeyboardEvent(event,
                                                 widget_->GetFocusManager());
}

content::WebContents* VelocityWindow::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  content::WebContents* target = nullptr;
  switch (params.disposition) {
    case WindowOpenDisposition::kCurrentTab:
      target = source;
      break;
    // No separate popup/window UI yet: these all become tabs next to the
    // opener. Middle/Ctrl+click arrive here as NEW_BACKGROUND_TAB.
    case WindowOpenDisposition::kNewForegroundTab:
    case WindowOpenDisposition::kNewBackgroundTab:
    case WindowOpenDisposition::kNewPopup:
    case WindowOpenDisposition::kNewWindow: {
      int at = IndexOf(source);
      target = AddTab(
          NewContents(params.source_site_instance),
          at < 0 ? tabs_.size() : static_cast<size_t>(at) + 1,
          params.disposition != WindowOpenDisposition::kNewBackgroundTab);
      break;
    }
    default:  // SAVE_TO_DISK (no downloads yet), OFF_THE_RECORD, etc.
      return nullptr;
  }
  base::WeakPtr<content::NavigationHandle> handle =
      target->GetController().LoadURLWithParams(
          content::NavigationController::LoadURLParams(params));
  if (navigation_handle_callback && handle)
    std::move(navigation_handle_callback).Run(*handle);
  return target;
}

content::WebContents* VelocityWindow::AddNewContents(
    content::WebContents* source,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    bool* was_blocked) {
  // Popup blocker: window.open() without a user gesture is refused.
  if (!user_gesture) {
    if (was_blocked) *was_blocked = true;
    LOG(INFO) << "VELOCITY blocked a popup to " << target_url.spec();
    return nullptr;
  }
  int at = IndexOf(source);
  return AddTab(std::move(new_contents),
                at < 0 ? tabs_.size() : static_cast<size_t>(at) + 1,
                disposition != WindowOpenDisposition::kNewBackgroundTab);
}

void VelocityWindow::ActivateContents(content::WebContents* contents) {
  int i = IndexOf(contents);
  if (i >= 0) SelectTab(static_cast<size_t>(i));
}

void VelocityWindow::NavigationStateChanged(content::WebContents* source,
                                            content::InvalidateTypes changed) {
  if (changed & (content::INVALIDATE_TYPE_URL | content::INVALIDATE_TYPE_TITLE)) {
    if (auto* store = session_store()) store->MarkDirty();
  }
  if (changed & content::INVALIDATE_TYPE_URL) ResetNewTabBackground(source);
  if (source == active()) UpdateToolbar();
  if (changed & content::INVALIDATE_TYPE_TAB) UpdateCrashedOverlays();
  UpdateTabStrip();
}

namespace {

// Chromium's capture-device list is filled asynchronously: the first look
// starts the enumeration and returns nothing. Wait for it (briefly) before
// letting the controller pick devices, or a granted request comes back
// empty and content refuses it as "Permission denied".
void RequestMediaWhenDevicesKnown(base::WeakPtr<content::WebContents> contents,
                                  content::MediaStreamRequest request,
                                  content::MediaResponseCallback callback,
                                  int attempts_left) {
  if (!contents) return;  // tab closed; the request dies with it
  using blink::mojom::MediaStreamType;
  content::MediaCaptureDevices* devices =
      content::MediaCaptureDevices::GetInstance();
  const bool waiting =
      (request.audio_type == MediaStreamType::DEVICE_AUDIO_CAPTURE &&
       devices->GetAudioCaptureDevices().empty()) ||
      (request.video_type == MediaStreamType::DEVICE_VIDEO_CAPTURE &&
       devices->GetVideoCaptureDevices().empty());
  if (waiting && attempts_left > 0) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&RequestMediaWhenDevicesKnown, contents,
                       std::move(request), std::move(callback),
                       attempts_left - 1),
        base::Milliseconds(100));
    return;
  }
  static base::NoDestructor<MediaDeviceEnumerator> enumerator;
  webrtc::MediaStreamDevicesController::RequestPermissions(
      request, enumerator.get(),
      base::BindOnce(
          [](base::WeakPtr<content::WebContents> contents,
             content::MediaResponseCallback callback,
             const blink::mojom::StreamDevicesSet& stream_devices_set,
             blink::mojom::MediaStreamRequestResult result, bool,
             ContentSetting, ContentSetting) {
            std::unique_ptr<content::MediaStreamUI> ui;
            if (result == blink::mojom::MediaStreamRequestResult::OK && contents)
              ui = CreateCaptureUI(contents.get());  // red dot on the tab
            std::move(callback).Run(stream_devices_set, result, std::move(ui));
          },
          contents, std::move(callback)));
}

}  // namespace

void VelocityWindow::RequestMediaAccessPermission(
    content::WebContents* web_contents,
    const content::MediaStreamRequest& request,
    content::MediaResponseCallback callback) {
  using blink::mojom::MediaStreamType;
  const bool devices_only =
      (request.audio_type == MediaStreamType::NO_SERVICE ||
       request.audio_type == MediaStreamType::DEVICE_AUDIO_CAPTURE) &&
      (request.video_type == MediaStreamType::NO_SERVICE ||
       request.video_type == MediaStreamType::DEVICE_VIDEO_CAPTURE);
  if (!devices_only) {  // screen / tab / window capture needs a picker
    std::move(callback).Run(blink::mojom::StreamDevicesSet(),
                            blink::mojom::MediaStreamRequestResult::NOT_SUPPORTED,
                            nullptr);
    return;
  }
  RequestMediaWhenDevicesKnown(web_contents->GetWeakPtr(), request,
                               std::move(callback), /*attempts_left=*/15);
}

bool VelocityWindow::CheckMediaAccessPermission(
    content::RenderFrameHost* render_frame_host,
    const url::Origin&,
    blink::mojom::MediaStreamType type) {
  const blink::PermissionType permission =
      type == blink::mojom::MediaStreamType::DEVICE_AUDIO_CAPTURE
          ? blink::PermissionType::AUDIO_CAPTURE
          : blink::PermissionType::VIDEO_CAPTURE;
  return render_frame_host->GetBrowserContext()
             ->GetPermissionController()
             ->GetPermissionStatusForCurrentDocument(
                 content::PermissionDescriptorUtil::
                     CreatePermissionDescriptorForPermissionType(permission),
                 render_frame_host) == blink::mojom::PermissionStatus::GRANTED;
}

// static
VelocityWindow* VelocityWindow::ForContents(
    const content::WebContents* contents) {
  for (VelocityWindow* w : Windows()) {
    if (w->IndexOf(contents) >= 0) return w;
  }
  return nullptr;
}

views::View* VelocityWindow::permission_anchor() {
  return omnibox_.get();
}

void VelocityWindow::LoadingStateChanged(content::WebContents* source,
                                         bool should_show_loading_ui) {
  if (source == active()) UpdateToolbar();
  UpdateTabStrip();
}

void VelocityWindow::ContentsMouseEvent(content::WebContents* source,
                                        const ui::Event& event) {
  // The mouse is over the page, so no button in the window chrome can be
  // hovered. (The page is a separate native child window, so the chrome does
  // not always receive the mouse-exit event.)
  // Split: clicking the inactive half makes it the active tab (address bar,
  // back/forward and star follow it).
  if (event.type() == ui::EventType::kMousePressed && source != active()) {
    int i = IndexOf(source);
    if (i >= 0 && InSplit(static_cast<size_t>(i)))
      SelectTab(static_cast<size_t>(i));
  }
  if (event.type() == ui::EventType::kMouseMoved ||
      event.type() == ui::EventType::kMouseEntered) {
    style::ClearHover(tab_strip_);
    style::ClearHover(toolbar_);
    style::ClearHover(bookmark_bar_);
  }
}

void VelocityWindow::CloseContents(content::WebContents* source) {
  // window.close(): defer, since `source` is on the stack.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<VelocityWindow> w,
                        base::WeakPtr<content::WebContents> wc) {
                       if (!w || !wc) return;
                       int i = w->IndexOf(wc.get());
                       if (i >= 0) w->CloseTab(static_cast<size_t>(i));
                     },
                     weak_factory_.GetWeakPtr(), source->GetWeakPtr()));
}

bool VelocityWindow::HandleKeyEvent(views::Textfield* sender,
                                    const ui::KeyEvent& e) {
  if (e.type() != ui::EventType::kKeyPressed) return false;
  // Backspace/Delete removes the completion; don't put it straight back.
  omnibox_inline_allowed_ = e.key_code() != ui::VKEY_BACK &&
                            e.key_code() != ui::VKEY_DELETE;
  const bool popup_open = omnibox_popup_ && omnibox_popup_->IsOpen();
  if (popup_open &&
      (e.key_code() == ui::VKEY_UP || e.key_code() == ui::VKEY_DOWN)) {
    const size_t n = omnibox_popup_->size();
    size_t i = omnibox_popup_->selected();
    i = e.key_code() == ui::VKEY_DOWN ? (i + 1) % n : (i + n - 1) % n;
    omnibox_popup_->SetSelected(i);
    // Show where Enter will go (the typed text for the first row).
    // SetText doesn't count as an edit (no ContentsChanged).
    omnibox_->SetText(i == 0 ? omnibox_input_ : DisplayUrlOfRow(i));
    omnibox_->SetSelectedRange(gfx::Range(omnibox_->GetText().size()));
    return true;
  }
  if (e.key_code() == ui::VKEY_RETURN) {
    if (popup_open) {
      OpenSuggestion(omnibox_popup_->selected());
    } else {
      Navigate(base::UTF16ToUTF8(sender->GetText()));
    }
    return true;
  }
  if (e.key_code() == ui::VKEY_ESCAPE && popup_open) {
    HideSuggestions();  // first Esc: close the list, keep what was typed
    omnibox_->SetText(omnibox_input_);
    return true;
  }
  if (e.key_code() == ui::VKEY_ESCAPE && active()) {  // revert edits
    omnibox_edited_ = false;
    ActiveWebView()->RequestFocus();
    UpdateToolbar();
    return true;
  }
  return false;
}

void VelocityWindow::ContentsChanged(views::Textfield* sender,
                                     const std::u16string& new_contents) {
  omnibox_edited_ = true;  // only user edits reach this, not SetText()
  omnibox_input_ = new_contents;
  QuerySuggestions();
}

void VelocityWindow::QuerySuggestions() {
  suggest_tracker_.TryCancelAll();
  if (base::TrimWhitespace(omnibox_input_, base::TRIM_ALL).empty()) {
    HideSuggestions();
    return;
  }
  // Bookmarks: in memory, matched right away.
  std::vector<SuggestionCandidate> candidates;
  if (bookmarks::BookmarkModel* model = bookmark_model();
      model && model->loaded()) {
    for (const bookmarks::TitledUrlMatch& m : model->GetBookmarksMatching(
             omnibox_input_, 10, query_parser::MatchingAlgorithm::DEFAULT)) {
      SuggestionCandidate c;
      c.url = m.node->GetTitledUrlNodeUrl();
      c.title = std::u16string(m.node->GetTitledUrlNodeTitle());
      c.bookmarked = true;
      candidates.push_back(std::move(c));
    }
  }
  // History (regular windows only: a private window never suggests what
  // you visited, and its own visits aren't recorded). Queried on history's
  // own thread; a newer keystroke cancels this one.
  auto* ctx = static_cast<VelocityBrowserContext*>(browser_context_.get());
  history::HistoryService* history =
      ctx->IsOffTheRecord() ? nullptr : ctx->history_service();
  if (!history) {
    OnSuggestionCandidates(omnibox_input_, std::move(candidates));
    return;
  }
  history::QueryOptions options;
  options.max_count = 40;
  options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
  history->QueryHistory(
      omnibox_input_, options,
      base::BindOnce(
          [](base::WeakPtr<VelocityWindow> self, std::u16string input,
             std::vector<SuggestionCandidate> candidates,
             history::QueryResults results) {
            if (!self) return;
            for (const history::URLResult& r : results) {
              SuggestionCandidate c;
              c.url = r.url();
              c.title = r.title();
              c.visit_count = r.visit_count();
              c.typed_count = r.typed_count();
              c.last_visit = r.last_visit();
              candidates.push_back(std::move(c));
            }
            self->OnSuggestionCandidates(std::move(input),
                                         std::move(candidates));
          },
          weak_factory_.GetWeakPtr(), omnibox_input_, std::move(candidates)),
      &suggest_tracker_);
}

void VelocityWindow::OnSuggestionCandidates(
    std::u16string input,
    std::vector<SuggestionCandidate> candidates) {
  // Stale (the user kept typing) or no longer editing.
  if (input != omnibox_input_ || !omnibox_edited_ || !omnibox_->HasFocus())
    return;
  const prefs::SearchEngine& engine =
      prefs::SearchEngineById(prefs()->GetString(prefs::kSearchEngine));
  const GURL typed = OmniboxTextToURL(base::UTF16ToUTF8(input), engine);
  const bool is_search =
      typed.spec().starts_with(engine.url_prefix);
  // Complete inline only while the caret is at the end of what was typed.
  const gfx::Range sel = omnibox_->GetSelectedRange();
  const bool caret_at_end =
      sel.is_empty() && sel.end() == omnibox_->GetText().size();
  SuggestionResult result =
      RankSuggestions(input, std::move(candidates), typed, is_search,
                      omnibox_inline_allowed_ && caret_at_end,
                      base::Time::Now());
  if (!result.inline_completion.empty() && omnibox_->GetText() == input) {
    omnibox_->SetText(input + result.inline_completion);
    omnibox_->SetSelectedRange(
        gfx::Range(input.size(), input.size() + result.inline_completion.size()));
  }
  local_suggestions_ = std::move(result);
  // Suggestions for an earlier input no longer fit (they're replaced when
  // the new ones arrive; prefixes of the input keep showing until then).
  if (!input.starts_with(search_suggestions_for_)) search_suggestions_.clear();
  ShowSuggestionList();
  MaybeFetchSearchSuggestions(input, is_search);
}

void VelocityWindow::MaybeFetchSearchSuggestions(const std::u16string& input,
                                                 bool is_search) {
  auto* ctx = static_cast<VelocityBrowserContext*>(browser_context_.get());
  const prefs::SearchEngine& engine =
      prefs::SearchEngineById(prefs()->GetString(prefs::kSearchEngine));
  const std::string query = base::UTF16ToUTF8(
      base::TrimWhitespace(input, base::TRIM_ALL));
  const GURL url = prefs::SuggestURL(engine, query);
  if (ctx->IsOffTheRecord() || !prefs()->GetBoolean(prefs::kSearchSuggestions) ||
      !url.is_valid() || !MaySendForSuggestions(input, is_search)) {
    search_fetcher_.Cancel();
    if (!search_suggestions_.empty()) {
      search_suggestions_.clear();
      ShowSuggestionList();
    }
    return;
  }
  search_fetcher_.Start(
      ctx->GetDefaultStoragePartition()->GetURLLoaderFactoryForBrowserProcess(),
      url, input,
      base::BindOnce(
          [](base::WeakPtr<VelocityWindow> self, std::u16string input,
             std::vector<std::u16string> list) {
            if (!self || input != self->omnibox_input_ ||
                !self->omnibox_edited_ || !self->omnibox_->HasFocus()) {
              return;
            }
            self->search_suggestions_ = std::move(list);
            self->search_suggestions_for_ = input;
            self->ShowSuggestionList();
          },
          weak_factory_.GetWeakPtr(), input));
}

void VelocityWindow::ShowSuggestionList() {
  const prefs::SearchEngine& engine =
      prefs::SearchEngineById(prefs()->GetString(prefs::kSearchEngine));
  const std::vector<Suggestion>& local = local_suggestions_.rows;
  // First row (what Enter does), two best history/bookmark matches, the
  // engine's suggestions, then the remaining matches; 8 rows at most.
  constexpr size_t kMaxRows = 8;
  std::vector<Suggestion> rows;
  size_t next_local = 0;
  if (!local.empty()) rows.push_back(local[next_local++]);
  while (next_local < local.size() && next_local < 3)
    rows.push_back(local[next_local++]);
  for (const std::u16string& text : search_suggestions_) {
    if (rows.size() >= kMaxRows) break;
    Suggestion s;
    s.kind = Suggestion::Kind::kSearchSuggestion;
    s.url = prefs::SearchURL(engine, base::UTF16ToUTF8(text));
    s.display_url = text;
    rows.push_back(std::move(s));
  }
  while (next_local < local.size() && rows.size() < kMaxRows)
    rows.push_back(local[next_local++]);

  if (!omnibox_popup_) {
    omnibox_popup_ = std::make_unique<OmniboxPopup>(
        widget_.get(), base::BindRepeating(&VelocityWindow::OpenSuggestion,
                                           weak_factory_.GetWeakPtr()));
  }
  // Just "search for what you typed" isn't worth a list.
  if (rows.size() <= 1 && local_suggestions_.inline_completion.empty()) {
    omnibox_popup_->Hide();
    return;
  }
  // Keep the highlighted row where it was if the list only grew.
  const size_t selected =
      omnibox_popup_->IsOpen() ? omnibox_popup_->selected() : 0;
  omnibox_popup_->Show(rows, selected < rows.size() ? selected : 0,
                       omnibox_->GetBoundsInScreen(), engine.name);
}

std::u16string VelocityWindow::DisplayUrlOfRow(size_t row) const {
  return omnibox_popup_ ? omnibox_popup_->row(row).display_url
                        : std::u16string();
}

void VelocityWindow::OpenSuggestion(size_t row) {
  if (!omnibox_popup_ || row >= omnibox_popup_->size() || !active()) return;
  const Suggestion s = omnibox_popup_->row(row);
  if (s.kind == Suggestion::Kind::kSearch) {
    Navigate(base::UTF16ToUTF8(omnibox_input_));
    return;
  }

  HideSuggestions();
  content::NavigationController::LoadURLParams p(s.url);
  p.transition_type = s.kind == Suggestion::Kind::kBookmark
                          ? ui::PAGE_TRANSITION_AUTO_BOOKMARK
                          : ui::PAGE_TRANSITION_TYPED;
  omnibox_edited_ = false;
  active()->GetController().LoadURLWithParams(p);
  ActiveWebView()->RequestFocus();
}

void VelocityWindow::HideSuggestions() {
  suggest_tracker_.TryCancelAll();
  search_fetcher_.Cancel();
  search_suggestions_.clear();
  search_suggestions_for_.clear();
  if (omnibox_popup_) omnibox_popup_->Hide();
}

void VelocityWindow::OnWindowClosing() {
  // Take the window off screen immediately (title-bar ×, Alt+F4, last tab);
  // tearing down tabs and shutting down then happens out of sight.
  if (widget_) widget_->Hide();
  // Last window of this profile: save the session as it is now (its tabs
  // are about to be torn down, which must not be recorded as "no tabs").
  size_t same_profile = 0;
  for (VelocityWindow* w : Windows())
    same_profile += w->browser_context_ == browser_context_;
  if (same_profile == 1) {
    if (auto* store = session_store()) store->FlushAndFreeze();
  }
  // Native window is going away; delete ourselves once the stack unwinds.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<VelocityWindow> w) { delete w.get(); },
                     weak_factory_.GetWeakPtr()));
}

}  // namespace velocity
