#include "velocity/extensions/browser/tabs_bridge.h"

#include "velocity/extensions/browser/api/web_navigation_api.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_multi_source_observation.h"
#include "base/task/single_thread_task_runner.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "content/public/browser/browser_context.h"
#include "extensions/browser/extension_web_contents_observer.h"
#include "extensions/common/mojom/frame.mojom.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "extensions/common/event_args.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/browser/permissions/active_tab_permission_granter.h"
#include "extensions/browser/script_executor.h"
#include "extensions/common/extension.h"
#include "extensions/common/permissions/permissions_data.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "velocity/browser/favicon_tab_helper.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/common/velocity_urls.h"

namespace velocity::tabs_bridge {

namespace {

using extensions::Extension;
namespace tabs = extensions::api::tabs;
namespace windows = extensions::api::windows;

int NextTabId() {
  static int next = 1;
  return next++;
}

content::BrowserContext* Original(content::BrowserContext* context) {
  return extensions::ExtensionsBrowserClient::Get()->GetOriginalContext(
      context);
}

bool IsRegular(const VelocityWindow* window) {
  return window->browser_context() &&
         !window->browser_context()->IsOffTheRecord();
}

// Sends `name` to every extension listening for it in `context`, with
// arguments built per extension (URLs and titles only for extensions that
// may see them).
void Dispatch(content::BrowserContext* context,
              extensions::events::HistogramValue histogram,
              const std::string& name,
              base::RepeatingCallback<base::ListValue(const Extension*)> args) {
  if (!context || context->IsOffTheRecord()) return;
  auto* router = extensions::EventRouter::Get(context);
  if (!router) return;
  for (const auto& extension :
       extensions::ExtensionRegistry::Get(context)->enabled_extensions()) {
    if (!router->ExtensionHasEventListener(extension->id(), name)) continue;
    router->DispatchEventToExtension(
        extension->id(),
        std::make_unique<extensions::Event>(
            histogram, name,
            base::MakeRefCounted<extensions::EventArgs>(
                args.Run(extension.get())),
            context));
  }
}

// Per tab: its id, the state last reported to extensions (for
// tabs.onUpdated), and its script executor.
class TabHelper : public content::WebContentsObserver,
                  public content::WebContentsUserData<TabHelper> {
 public:
  ~TabHelper() override = default;

  int id() const { return id_; }
  extensions::ScriptExecutor* script_executor() { return &script_executor_; }
  void set_window_id(int id) { window_id_ = id; }
  void set_window_closing() { window_closing_ = true; }
  // The tab lives on in a replacement (suspension): don't report removal.
  void set_replaced() { replaced_ = true; }
  void set_announced() { announced_ = true; }

  void AnnounceSoon() {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&TabHelper::Announce,
                                  weak_factory_.GetWeakPtr()));
  }

 private:
  friend class content::WebContentsUserData<TabHelper>;

  TabHelper(content::WebContents* contents, int id)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<TabHelper>(*contents),
        id_(id),
        script_executor_(contents) {
    extensions::ActiveTabPermissionGranter::CreateForWebContents(
        contents, id, contents->GetBrowserContext());
    loading_ = contents->IsLoading();
    url_ = contents->GetVisibleURL();
    title_ = contents->GetTitle();
    contents->ForEachRenderFrameHost(
        [this](content::RenderFrameHost* host) { SendTabId(host); });
  }

  // The page's renderer checks activeTab grants and fills in sender.tab by
  // tab id, so every frame learns it (as Chrome's TabHelper does).
  void SendTabId(content::RenderFrameHost* host) {
    if (!host->IsRenderFrameLive()) return;  // RenderFrameCreated follows
    auto* observer =
        extensions::ExtensionWebContentsObserver::GetForWebContents(
            web_contents());
    if (auto* frame = observer ? observer->GetLocalFrame(host) : nullptr)
      frame->SetTabId(id_);
  }

  // tabs.onCreated, once the tab is in its window.
  void Announce() {
    if (announced_) return;
    announced_ = true;
    RememberWindow();
    content::WebContents* contents = web_contents();
    Dispatch(contents->GetBrowserContext(),
             extensions::events::TABS_ON_CREATED, tabs::OnCreated::kEventName,
             base::BindRepeating(
                 [](content::WebContents* contents, const Extension* e) {
                   return tabs::OnCreated::Create(MakeTab(contents, e));
                 },
                 contents));
  }

  // The window the tab is in now (a background tab opened without the
  // window's toolbar updating isn't covered by WindowTracker::Updated).
  void RememberWindow() {
    if (VelocityWindow* w = WindowOf(web_contents())) window_id_ = WindowIdOf(w);
  }

  void Changed(base::DictValue change) {
    if (!announced_) return;
    RememberWindow();
    content::WebContents* contents = web_contents();
    const bool url_or_title =
        change.Find("url") || change.Find("title") ||
        change.Find("favIconUrl");
    Dispatch(contents->GetBrowserContext(),
             extensions::events::TABS_ON_UPDATED, tabs::OnUpdated::kEventName,
             base::BindRepeating(
                 [](content::WebContents* contents, int id,
                    const base::DictValue* change, bool url_or_title,
                    const Extension* e) {
                   base::DictValue info = change->Clone();
                   if (url_or_title && !CanSeeUrl(e, contents)) {
                     info.Remove("url");
                     info.Remove("title");
                     info.Remove("favIconUrl");
                   }
                   base::ListValue args;
                   args.Append(id);
                   args.Append(std::move(info));
                   args.Append(MakeTab(contents, e).ToValue());
                   return args;
                 },
                 contents, id_, base::Owned(new base::DictValue(std::move(change))),
                 url_or_title));
  }

  // content::WebContentsObserver:
  void RenderFrameCreated(content::RenderFrameHost* host) override {
    SendTabId(host);
  }
  void DidStartLoading() override {
    if (loading_) return;
    loading_ = true;
    base::DictValue change;
    change.Set("status", "loading");
    Changed(std::move(change));
  }
  void DidStopLoading() override {
    if (!loading_) return;
    loading_ = false;
    base::DictValue change;
    change.Set("status", "complete");
    Changed(std::move(change));
  }
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted()) return;
    const GURL url = web_contents()->GetLastCommittedURL();
    if (url == url_) return;
    url_ = url;
    GURL shown = url;
    InternalToVelocityURL(&shown);
    base::DictValue change;
    change.Set("url", shown.spec());
    Changed(std::move(change));
  }
  void TitleWasSet(content::NavigationEntry*) override {
    const std::u16string title = web_contents()->GetTitle();
    if (title == title_) return;
    title_ = title;
    base::DictValue change;
    change.Set("title", title);
    Changed(std::move(change));
  }
  void OnAudioStateChanged(bool audible) override {
    base::DictValue change;
    change.Set("audible", audible);
    Changed(std::move(change));
  }
  void WebContentsDestroyed() override {
    // Never seen in a window: nothing was told about it.
    if (replaced_ || !announced_ || window_id_ < 0) return;
    tabs::OnRemoved::RemoveInfo info;
    info.window_id = window_id_;
    info.is_window_closing = window_closing_;
    Dispatch(web_contents()->GetBrowserContext(),
             extensions::events::TABS_ON_REMOVED, tabs::OnRemoved::kEventName,
             base::BindRepeating(
                 [](int id, const tabs::OnRemoved::RemoveInfo* info,
                    const Extension*) {
                   return tabs::OnRemoved::Create(id, *info);
                 },
                 id_, base::Owned(new tabs::OnRemoved::RemoveInfo(
                          std::move(info)))));
  }

  const int id_;
  int window_id_ = kNone;
  bool announced_ = false;
  bool window_closing_ = false;
  bool replaced_ = false;
  bool loading_ = false;
  GURL url_;
  std::u16string title_;
  extensions::ScriptExecutor script_executor_;
  base::WeakPtrFactory<TabHelper> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(TabHelper);

// Windows: ids, which tab was last reported active, focus order.
struct WindowRecord {
  int id = kNone;
  bool announced = false;
  int active_tab = kNone;
  uint64_t focus_order = 0;
};

class WindowTracker : public views::WidgetObserver {
 public:
  static WindowTracker& Get() {
    static base::NoDestructor<WindowTracker> tracker;
    return *tracker;
  }

  WindowRecord& Record(const VelocityWindow* window) {
    WindowRecord& r = records_[window];
    if (r.id == kNone) r.id = next_id_++;
    return r;
  }

  void Updated(VelocityWindow* window) {
    if (!IsRegular(window)) return;
    WindowRecord& r = Record(window);
    content::BrowserContext* context = window->browser_context();
    if (!r.announced) {
      r.announced = true;
      if (views::Widget* widget = window->widget();
          widget && !observation_.IsObservingSource(widget)) {
        observation_.AddObservation(widget);
        widgets_[widget] = window;
      }
      Dispatch(context, extensions::events::WINDOWS_ON_CREATED,
               windows::OnCreated::kEventName,
               base::BindRepeating(
                   [](VelocityWindow* w, const Extension* e) {
                     return windows::OnCreated::Create(MakeWindow(w, e, false));
                   },
                   window));
    }
    for (size_t i = 0; i < window->tab_count(); ++i) {
      if (auto* helper = TabHelper::FromWebContents(window->tab_at(i)))
        helper->set_window_id(r.id);
    }
    content::WebContents* active = window->tab_at(window->active_tab_index());
    const int active_id = TabIdOf(active);
    if (active_id != kNone && active_id != r.active_tab) {
      r.active_tab = active_id;
      tabs::OnActivated::ActiveInfo info;
      info.tab_id = active_id;
      info.window_id = r.id;
      Dispatch(context, extensions::events::TABS_ON_ACTIVATED,
               tabs::OnActivated::kEventName,
               base::BindRepeating(
                   [](const tabs::OnActivated::ActiveInfo* info,
                      const Extension*) {
                     return tabs::OnActivated::Create(*info);
                   },
                   base::Owned(new tabs::OnActivated::ActiveInfo(
                       std::move(info)))));
    }
  }

  void Closed(VelocityWindow* window) {
    auto it = records_.find(window);
    if (it == records_.end()) return;
    const WindowRecord r = it->second;
    records_.erase(it);
    for (size_t i = 0; i < window->tab_count(); ++i) {
      if (auto* helper = TabHelper::FromWebContents(window->tab_at(i))) {
        helper->set_window_id(r.id);
        helper->set_window_closing();
      }
    }
    if (views::Widget* widget = window->widget();
        widget && observation_.IsObservingSource(widget)) {
      observation_.RemoveObservation(widget);
      widgets_.erase(widget);
    }
    if (r.announced && IsRegular(window)) {
      Dispatch(window->browser_context(), extensions::events::WINDOWS_ON_REMOVED,
               windows::OnRemoved::kEventName,
               base::BindRepeating(
                   [](int id, const Extension*) {
                     return windows::OnRemoved::Create(id);
                   },
                   r.id));
    }
  }

  uint64_t FocusOrder(const VelocityWindow* window) {
    auto it = records_.find(window);
    return it == records_.end() ? 0 : it->second.focus_order;
  }

  bool IsFocused(const VelocityWindow* window) {
    return window->widget() && window->widget()->IsActive();
  }

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    auto it = widgets_.find(widget);
    if (it == widgets_.end()) return;
    VelocityWindow* window = it->second;
    WindowRecord& r = Record(window);
    if (active) r.focus_order = ++focus_counter_;
    Dispatch(window->browser_context(),
             extensions::events::WINDOWS_ON_FOCUS_CHANGED,
             windows::OnFocusChanged::kEventName,
             base::BindRepeating(
                 [](int id, const Extension*) {
                   return windows::OnFocusChanged::Create(id);
                 },
                 active ? r.id : extensions::api::windows::WINDOW_ID_NONE));
  }
  void OnWidgetDestroying(views::Widget* widget) override {
    observation_.RemoveObservation(widget);
    widgets_.erase(widget);
  }

 private:
  std::map<const VelocityWindow*, WindowRecord> records_;
  std::map<views::Widget*, raw_ptr<VelocityWindow>> widgets_;
  base::ScopedMultiSourceObservation<views::Widget, views::WidgetObserver>
      observation_{this};
  int next_id_ = 1;
  uint64_t focus_counter_ = 0;
};

}  // namespace

void AttachTab(content::WebContents* contents, content::WebContents* replaces) {
  if (TabHelper::FromWebContents(contents)) return;
  TabHelper* old = replaces ? TabHelper::FromWebContents(replaces) : nullptr;
  TabHelper::CreateForWebContents(contents, old ? old->id() : NextTabId());
  auto* helper = TabHelper::FromWebContents(contents);
  if (old) {
    // Same tab to extensions: no onRemoved for the old copy, no onCreated
    // for the new one.
    old->set_replaced();
    helper->set_announced();
  } else {
    helper->AnnounceSoon();
  }
  web_navigation::TabAttached(contents);
}

void OnWindowUpdated(VelocityWindow* window) {
  WindowTracker::Get().Updated(window);
}

void OnWindowClosed(VelocityWindow* window) {
  WindowTracker::Get().Closed(window);
}

int TabIdOf(const content::WebContents* contents) {
  if (!contents) return kNone;
  auto* helper = TabHelper::FromWebContents(contents);
  return helper ? helper->id() : kNone;
}

int WindowIdOf(const VelocityWindow* window) {
  return window ? WindowTracker::Get().Record(window).id : kNone;
}

std::vector<VelocityWindow*> WindowsFor(content::BrowserContext* context) {
  std::vector<VelocityWindow*> out;
  if (!context) return out;
  context = Original(context);
  for (VelocityWindow* w : VelocityWindow::AllWindows()) {
    if (w->browser_context() == context && IsRegular(w) && w->widget())
      out.push_back(w);
  }
  return out;
}

content::WebContents* FindTab(content::BrowserContext* context,
                              int tab_id,
                              VelocityWindow** window,
                              int* index) {
  if (tab_id == kNone) return nullptr;
  for (VelocityWindow* w : WindowsFor(context)) {
    for (size_t i = 0; i < w->tab_count(); ++i) {
      if (TabIdOf(w->tab_at(i)) != tab_id) continue;
      if (window) *window = w;
      if (index) *index = static_cast<int>(i);
      return w->tab_at(i);
    }
  }
  return nullptr;
}

VelocityWindow* FindWindow(content::BrowserContext* context, int window_id) {
  for (VelocityWindow* w : WindowsFor(context)) {
    if (WindowIdOf(w) == window_id) return w;
  }
  return nullptr;
}

VelocityWindow* LastFocusedWindow(content::BrowserContext* context) {
  VelocityWindow* best = nullptr;
  uint64_t best_order = 0;
  for (VelocityWindow* w : WindowsFor(context)) {
    const uint64_t order = WindowTracker::Get().FocusOrder(w);
    if (!best || order >= best_order) {  // ties: the newest window
      best = w;
      best_order = order;
    }
  }
  return best;
}

VelocityWindow* WindowOf(const content::WebContents* contents) {
  if (!contents) return nullptr;
  for (VelocityWindow* w :
       WindowsFor(const_cast<content::WebContents*>(contents)
                      ->GetBrowserContext())) {
    if (w->TabIndexOf(contents) >= 0) return w;
  }
  return nullptr;
}

bool CanSeeUrl(const Extension* extension, content::WebContents* contents) {
  if (!extension || !contents) return false;
  const int tab_id = TabIdOf(contents);
  const extensions::PermissionsData* permissions =
      extension->permissions_data();
  // "tabs", host access to the page, or activeTab after a click.
  return permissions->HasAPIPermissionForTab(
             tab_id, extensions::mojom::APIPermissionID::kTab) ||
         permissions->GetPageAccess(contents->GetLastCommittedURL(), tab_id,
                                    nullptr) ==
             extensions::PermissionsData::PageAccess::kAllowed;
}

tabs::Tab MakeTab(content::WebContents* contents, const Extension* extension) {
  tabs::Tab tab;
  VelocityWindow* window = WindowOf(contents);
  const int index = window ? window->TabIndexOf(contents) : -1;
  tab.id = TabIdOf(contents);
  tab.index = index;
  tab.window_id = window ? WindowIdOf(window) : kNone;
  tab.group_id = -1;
  tab.active = window && index >= 0 &&
               static_cast<size_t>(index) == window->active_tab_index();
  tab.selected = tab.active;
  tab.highlighted = tab.active;
  tab.pinned = false;
  tab.frozen = false;
  tab.discarded = false;
  tab.auto_discardable = true;
  tab.incognito = contents->GetBrowserContext()->IsOffTheRecord();
  tab.last_accessed =
      contents->GetLastActiveTime().InMillisecondsFSinceUnixEpoch();
  tab.audible = contents->IsCurrentlyAudible();
  tabs::MutedInfo muted;
  muted.muted = contents->IsAudioMuted();
  tab.muted_info = std::move(muted);
  tab.status = contents->IsLoading() ? tabs::TabStatus::kLoading
                                     : tabs::TabStatus::kComplete;
  const gfx::Size size = contents->GetContainerBounds().size();
  tab.width = size.width();
  tab.height = size.height();
  if (CanSeeUrl(extension, contents)) {
    // VELOCITY's own pages as the user sees them (velocity://settings).
    GURL url = contents->GetLastCommittedURL();
    InternalToVelocityURL(&url);
    tab.url = url.spec();
    tab.title = base::UTF16ToUTF8(contents->GetTitle());
    if (const content::NavigationEntry* pending =
            contents->GetController().GetPendingEntry()) {
      GURL pending_url = pending->GetURL();
      InternalToVelocityURL(&pending_url);
      tab.pending_url = pending_url.spec();
    }
  }
  return tab;
}

windows::Window MakeWindow(VelocityWindow* window,
                           const Extension* extension,
                           bool populate) {
  windows::Window out;
  out.id = WindowIdOf(window);
  out.focused = WindowTracker::Get().IsFocused(window);
  out.incognito = false;
  out.always_on_top = false;
  out.type = windows::WindowType::kNormal;
  if (views::Widget* widget = window->widget()) {
    out.state = widget->IsMinimized()    ? windows::WindowState::kMinimized
                : widget->IsFullscreen() ? windows::WindowState::kFullscreen
                : widget->IsMaximized()  ? windows::WindowState::kMaximized
                                         : windows::WindowState::kNormal;
    const gfx::Rect bounds = widget->GetWindowBoundsInScreen();
    out.left = bounds.x();
    out.top = bounds.y();
    out.width = bounds.width();
    out.height = bounds.height();
  }
  if (populate) {
    std::vector<tabs::Tab> list;
    for (size_t i = 0; i < window->tab_count(); ++i)
      list.push_back(MakeTab(window->tab_at(i), extension));
    out.tabs = std::move(list);
  }
  return out;
}

extensions::ScriptExecutor* ScriptExecutorFor(content::WebContents* contents) {
  auto* helper = contents ? TabHelper::FromWebContents(contents) : nullptr;
  return helper ? helper->script_executor() : nullptr;
}

void GrantActiveTab(const Extension* extension,
                    content::WebContents* contents) {
  if (!extension || !contents) return;
  if (auto* granter =
          extensions::ActiveTabPermissionGranter::FromWebContents(contents)) {
    granter->GrantIfRequested(extension, base::DoNothing());
  }
}

}  // namespace velocity::tabs_bridge
