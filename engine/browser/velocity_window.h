#ifndef VELOCITY_BROWSER_VELOCITY_WINDOW_H_
#define VELOCITY_BROWSER_VELOCITY_WINDOW_H_

#include <array>
#include <memory>
#include <vector>

#include "base/callback_list.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/timer/timer.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include <optional>
#include <set>
#include <utility>

#include "components/bookmarks/browser/base_bookmark_model_observer.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/controls/webview/unhandled_keyboard_event_handler.h"
#include "ui/views/view_tracker.h"
#include "url/gurl.h"
#include "components/prefs/pref_change_registrar.h"
#include "velocity/browser/bubble_toggle.h"
#include "velocity/browser/omnibox_suggestions.h"
#include "velocity/browser/search_suggestions.h"
#include "velocity/browser/session_store.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/tab_strip_view.h"
#include "velocity/browser/tab_suspension.h"

namespace bookmarks { class BookmarkModel; }
namespace content { class BrowserContext; class WebContents; }
namespace views {
class ImageButton;
class LabelButton;
class Textfield;
class WebView;
class Widget;
class WidgetDelegate;
}  // namespace views

namespace velocity {

class BookmarkBarView;
class OmniboxPopup;
class VelocityBrowserContext;

// Browser window: tab strip, toolbar (back/forward/reload/omnibox) and one
// WebView showing the active tab. Owns every tab's WebContents.
// Owns its views::Widget (CLIENT_OWNS_WIDGET) and WidgetDelegate; deletes
// itself after the native window closes. Closing the last tab closes it.
class VelocityWindow : public content::WebContentsDelegate,
                       public views::TextfieldController,
                       public ui::AcceleratorTarget,
                       public TabStripDelegate,
                       public bookmarks::BaseBookmarkModelObserver,
                       public content::DownloadManager::Observer,
                       public download::DownloadItem::Observer {
 public:
  // Opens a window. With `restore`, its saved tabs come back first (only the
  // active one loads now; the rest load when first shown). A valid `url`
  // opens as an extra, active tab. With neither, the window starts on a new
  // tab with the address bar focused.
  static VelocityWindow* Create(
      content::BrowserContext* ctx,
      const GURL& url,
      const WindowState* restore = nullptr,
      // A live tab moved in from another window (tab dragged out).
      std::unique_ptr<content::WebContents> adopted = nullptr);
  static bool HasWindowFor(content::BrowserContext* ctx);

  // --- Workspaces: named groups of tabs in this window. The current one's
  // tabs live in tabs_; the others are parked in workspaces_.
  struct WorkspaceInfo {
    std::string name;
    SkColor color;
    size_t tab_count;
    bool current;
  };
  std::vector<WorkspaceInfo> GetWorkspaces() const;
  void SwitchWorkspace(size_t index);
  void NewWorkspace();  // Ctrl+Alt+N
  void RenameWorkspace(size_t index, const std::string& name);
  void DeleteWorkspace(size_t index);
  void CycleWorkspace(int delta);  // Ctrl+Alt+Right / Left
  // Brings the most recent window of `ctx` forward; false if it has none.
  static bool ActivateWindowFor(content::BrowserContext* ctx);
  static void CloseWindowsFor(content::BrowserContext* ctx);
  // True if every open window belongs to `ctx` (or its private profile).
  static bool OnlyWindowsOf(content::BrowserContext* ctx);
  // Current tabs of every window of `ctx`, for the session file.
  static SessionState CaptureSession(content::BrowserContext* ctx);
  static void CloseAll();
  // History was cleared from `begin` on: forget recently closed tabs (in
  // every window of `ctx`) that hold pages from that range.
  static void ForgetClosedTabsSince(content::BrowserContext* ctx,
                                    base::Time begin);
  // Asks every window to close normally; quits once the last one is gone
  // (or right away if there are none).
  static void CloseAllWindows();
  static void SetQuitClosure(base::OnceClosure quit);

  // --- velocity://performance
  struct TabStatus {
    raw_ptr<content::WebContents> contents;  // valid during the call only
    bool shown;                              // on screen right now
  };
  // Every tab of every workspace in the windows of `ctx`.
  static std::vector<TabStatus> TabsOf(content::BrowserContext* ctx);

  // The window showing `contents` in its current workspace, or null.
  static VelocityWindow* ForContents(const content::WebContents* contents);
  // Where permission prompts point (the address bar).
  views::View* permission_anchor();
  // Suspends `tab` now unless it is on screen or protected (audio, capture,
  // unsaved changes...). True if it was suspended.
  static bool SuspendNow(content::BrowserContext* ctx,
                         content::WebContents* tab);

  // --- Extensions (engine/extensions/browser/tabs_bridge.*): what
  // chrome.tabs / chrome.windows see. Only the current workspace's tabs.
  static const std::vector<VelocityWindow*>& AllWindows();
  content::BrowserContext* browser_context() const { return browser_context_; }
  size_t tab_count() const { return tabs_.size(); }
  content::WebContents* tab_at(size_t index) const {
    return index < tabs_.size() ? tabs_[index].get() : nullptr;
  }
  size_t active_tab_index() const { return active_index_; }
  int TabIndexOf(const content::WebContents* contents) const {
    return IndexOf(contents);
  }
  views::Widget* widget() const { return widget_.get(); }
  // Opens `url` in a new tab at `index` (the end if past it).
  content::WebContents* OpenTabForExtension(const GURL& url,
                                            size_t index,
                                            bool active);

  ~VelocityWindow() override;

  // TabStripDelegate
  void SelectTab(size_t index) override;
  void CloseTab(size_t index) override;
  void NewTab() override;
  void MoveTab(size_t from, size_t to) override;
  void SplitTabs(size_t dragged, size_t target) override;
  void DetachTab(size_t index) override;
  void OnTabDragStarted() override;
  void TearOutTab(size_t index, const gfx::Vector2d& grab_offset) override;
  bool CanAttachDraggedTab() override;
  // During a window drag: snap the tab into the tab strip under the pointer.
  static void ProbeMergeTarget(base::WeakPtr<VelocityWindow> moving);
  void AttachDraggedTab(size_t index) override;

  // content::WebContentsDelegate
  content::WebContents* OpenURLFromTab(
      content::WebContents* source,
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override;
  content::WebContents* AddNewContents(
      content::WebContents* source,
      std::unique_ptr<content::WebContents> new_contents,
      const GURL& target_url,
      WindowOpenDisposition disposition,
      const blink::mojom::WindowFeatures& window_features,
      bool user_gesture,
      bool* was_blocked) override;
  void ActivateContents(content::WebContents* contents) override;
  void NavigationStateChanged(content::WebContents* source,
                              content::InvalidateTypes changed) override;
  // Camera / microphone (permission prompt via //components/permissions,
  // device choice via //components/webrtc). Screen capture: not yet.
  void RequestMediaAccessPermission(
      content::WebContents* web_contents,
      const content::MediaStreamRequest& request,
      content::MediaResponseCallback callback) override;
  bool CheckMediaAccessPermission(content::RenderFrameHost* render_frame_host,
                                  const url::Origin& security_origin,
                                  blink::mojom::MediaStreamType type) override;
  void LoadingStateChanged(content::WebContents* source,
                           bool should_show_loading_ui) override;
  void CloseContents(content::WebContents* source) override;
  // Right-click menu on pages (extensions/browser/page_context_menu.*).
  bool HandleContextMenu(content::RenderFrameHost& render_frame_host,
                         const content::ContextMenuParams& params) override;
  void ContentsMouseEvent(content::WebContents* source,
                          const ui::Event& event) override;
  content::KeyboardEventProcessingResult PreHandleKeyboardEvent(
      content::WebContents* source,
      const input::NativeWebKeyboardEvent& event) override;
  bool HandleKeyboardEvent(content::WebContents* source,
                           const input::NativeWebKeyboardEvent& event) override;
  bool DidAddMessageToConsole(content::WebContents* source,
                              blink::mojom::ConsoleMessageLevel log_level,
                              const std::u16string& message,
                              int32_t line_no,
                              const std::u16string& source_id) override;

  // views::TextfieldController
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override;

  // ui::AcceleratorTarget
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override;
  bool CanHandleAccelerators() const override;

  // bookmarks::BaseBookmarkModelObserver
  void BookmarkModelChanged() override;

  // content::DownloadManager::Observer
  void OnDownloadCreated(content::DownloadManager* manager,
                         download::DownloadItem* item) override;
  void ManagerGoingDown(content::DownloadManager* manager) override;

  // download::DownloadItem::Observer
  void OnDownloadUpdated(download::DownloadItem* item) override;
  void OnDownloadDestroyed(download::DownloadItem* item) override;

 private:
  explicit VelocityWindow(content::BrowserContext* ctx);

  content::WebContents* active() const;
  int IndexOf(const content::WebContents* contents) const;  // -1 if absent
  // Inserts at `index` (clamped) and takes ownership.
  content::WebContents* AddTab(std::unique_ptr<content::WebContents> contents,
                               size_t index,
                               bool foreground);
  std::unique_ptr<content::WebContents> NewContents(
      scoped_refptr<content::SiteInstance> site = nullptr);
  void Navigate(const std::string& text);
  // Address-bar suggestions (omnibox_suggestions.h, omnibox_popup.h).
  void QuerySuggestions();
  void OnSuggestionCandidates(std::u16string input,
                              std::vector<SuggestionCandidate> candidates);
  void OpenSuggestion(size_t row);
  // Shows the local matches merged with the engine's search suggestions.
  void ShowSuggestionList();
  void MaybeFetchSearchSuggestions(const std::u16string& input, bool is_search);
  void HideSuggestions();
  std::u16string DisplayUrlOfRow(size_t row) const;
  void UpdateToolbar();
  void UpdateTabStrip();
  void FocusOmnibox();
  // Opens chrome://<host>/ or switches to a tab already showing it.
  void ShowInternalPage(const char* host);
  void ReopenClosedTab();  // Ctrl+Shift+T

  // Takes a tab out (moving, not closing it): fixes up split, views and the
  // active tab. Leaves the window empty if it was the last tab.
  std::unique_ptr<content::WebContents> RemoveTab(size_t index);
  // Split screen (Ctrl+\): active tab side by side with its neighbour.
  void ToggleSplit();
  // Shows "This page crashed" + Reload over each visible page whose process
  // died, and removes it once the page runs again.
  void UpdateCrashedOverlays();
  void UpdatePageViews();  // which tab(s) the page area shows

  views::WebView* ActiveWebView();
  uintptr_t IdOf(size_t index) const;
  bool InSplit(size_t index) const;
  void ParkCurrentWorkspace();
  // Background tab management (Phase 3).
  void SuspendIdleTabs();
  void ApplyTabPolicy(const TabPolicy& policy);
  TabFacts FactsFor(content::WebContents* tab, bool shown);
  bool IsShown(size_t index) const;  // active tab or visible split half
  // Finds `tab` in this window (any workspace); suspends it if allowed.
  bool SuspendIfAllowed(content::WebContents* tab);
  bool SuspendTab(std::unique_ptr<content::WebContents>& slot,
                  std::optional<std::pair<uintptr_t, uintptr_t>>& split);
  void UpdateWorkspaceUI();
  std::string NextWorkspaceName() const;
  void OnDividerDragged(int x);
  PrefService* prefs();
  VelocityBrowserContext* original_profile();
  void UpdateProfileUI();  // avatar + title after profile changes
  void OnSearchEngineChanged();
  void OnWebsiteAppearanceChanged();
  SessionStore* session_store();
  void ToggleBookmarkForActiveTab();  // star / Ctrl+D
  void UpdateStar();
  void UpdateShield();  // tracker blocking state for the active page
  void UpdateDownloadsButton();
  void ShowDownloadsBubble();
  bookmarks::BookmarkModel* bookmark_model();
  void OpenURL(const GURL& url, WindowOpenDisposition disposition);
  void RegisterAccelerators();
  void OnWindowClosing();

  raw_ptr<content::BrowserContext> browser_context_;
  std::unique_ptr<views::WidgetDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  std::vector<std::unique_ptr<content::WebContents>> tabs_;
  struct Workspace {
    std::string name;
    int color = 0;
    // Parked tabs (empty for the current workspace, whose tabs are tabs_).
    std::vector<std::unique_ptr<content::WebContents>> tabs;
    size_t active = 0;
    std::optional<std::pair<uintptr_t, uintptr_t>> split;
  };
  std::vector<Workspace> workspaces_;  // never empty
  size_t current_ws_ = 0;
  base::RepeatingTimer suspend_timer_;
  // Recently closed tabs of this window, newest last (Ctrl+Shift+T).
  struct ClosedTab {
    TabState state;
    size_t index;
  };
  std::vector<ClosedTab> closed_tabs_;
  bool restoring_ = false;  // adding restored tabs: don't load them yet
  PrefChangeRegistrar pref_change_registrar_;
  size_t active_index_ = 0;
  bool omnibox_edited_ = false;  // user typed since the last navigation
  // What the user typed (without inline completion), and whether the last
  // edit may be completed inline (not right after Backspace/Delete).
  std::u16string omnibox_input_;
  bool omnibox_inline_allowed_ = true;
  std::unique_ptr<OmniboxPopup> omnibox_popup_;
  SuggestionResult local_suggestions_;      // history/bookmarks for the input
  std::vector<std::u16string> search_suggestions_;  // from the engine
  std::u16string search_suggestions_for_;   // the input they belong to
  SearchSuggestionFetcher search_fetcher_;
  base::CancelableTaskTracker suggest_tracker_;
  std::vector<ui::Accelerator> accelerators_;
  views::UnhandledKeyboardEventHandler unhandled_keyboard_;
  raw_ptr<TabStripView> tab_strip_ = nullptr;
  raw_ptr<views::View> toolbar_ = nullptr;
  raw_ptr<BookmarkBarView> bookmark_bar_ = nullptr;
  raw_ptr<views::ImageButton> star_ = nullptr;
  raw_ptr<views::ImageButton> shield_ = nullptr;
  raw_ptr<views::ImageButton> downloads_button_ = nullptr;
  raw_ptr<views::LabelButton> avatar_ = nullptr;
  raw_ptr<views::ImageButton> workspace_button_ = nullptr;
  base::CallbackListSubscription profiles_subscription_;
  raw_ptr<content::DownloadManager> download_manager_ = nullptr;
  std::set<raw_ptr<download::DownloadItem>> observed_downloads_;
  // Toolbar drop-downs: a second click on the button closes them.
  BubbleToggle downloads_toggle_;
  BubbleToggle privacy_toggle_;
  BubbleToggle workspaces_toggle_;
  BubbleToggle profiles_toggle_;
  // Downloads for which the "Keep or discard?" bubble was already shown.
  std::set<std::string> prompted_dangerous_;
  // Which page (WebContents id) each view's crashed overlay was made for:
  // [0] web_view_, [1] split_view_. 0 = none. Ids, not pointers: a closed
  // tab must not leave a dangling pointer here.
  std::array<uintptr_t, 2> crash_overlay_for_ = {0, 0};
  raw_ptr<views::WebView> web_view_ = nullptr;    // left / only page
  raw_ptr<views::WebView> split_view_ = nullptr;  // right page in a split
  raw_ptr<views::View> divider_ = nullptr;
  raw_ptr<views::View> page_area_ = nullptr;
  // The split pair (tab ids, left then right); kept while you visit other
  // tabs, shown whenever one of the two is active.
  std::optional<std::pair<uintptr_t, uintptr_t>> split_;
  raw_ptr<views::Textfield> omnibox_ = nullptr;
  raw_ptr<views::ImageButton> back_ = nullptr;
  raw_ptr<views::ImageButton> forward_ = nullptr;
  base::WeakPtrFactory<VelocityWindow> weak_factory_{this};
};

// Pure function, unit-testable: turns omnibox text into a URL. Bare words go
// to the search engine; host-like input gets https:// (HTTPS-first).
// `engine` defaults to the default search engine (DuckDuckGo).
GURL OmniboxTextToURL(const std::string& text,
                      const prefs::SearchEngine& engine =
                          prefs::SearchEngineById(""));

}  // namespace velocity
#endif
