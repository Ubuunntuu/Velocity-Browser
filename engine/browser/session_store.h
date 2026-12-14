#ifndef VELOCITY_BROWSER_SESSION_STORE_H_
#define VELOCITY_BROWSER_SESSION_STORE_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/important_file_writer.h"
#include "base/functional/callback.h"
#include "components/sessions/core/serialized_navigation_entry.h"

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace velocity {

// --- Session data (plain values; serializable and unit-testable) ---

struct TabState {
  std::vector<sessions::SerializedNavigationEntry> navigations;
  int current = 0;  // index into `navigations`
};

// A named group of tabs within a window.
struct WorkspaceState {
  std::string name;
  int color = 0;
  std::vector<TabState> tabs;
  int active = 0;  // index into `tabs`
  // Split-screen pair as tab indices (left, right); -1 = no split.
  int split_left = -1;
  int split_right = -1;
};

// A recently closed tab (Ctrl+Shift+T) and where it was.
struct ClosedTabState {
  TabState tab;
  int index = 0;
};

struct WindowState {
  std::vector<WorkspaceState> workspaces;  // at least one
  int current = 0;                         // index into `workspaces`
  // Size when not maximized (0 = default). Wayland doesn't let apps choose
  // where a window goes, so position isn't saved.
  int width = 0;
  int height = 0;
  bool maximized = false;
  int split_ratio_permille = 500;       // left half's share of the width
  std::vector<ClosedTabState> closed;   // oldest first
};

struct SessionState {
  std::vector<WindowState> windows;
};

// Limits applied when saving (privacy + file size) and enforced when loading
// (a damaged or hand-edited file can't make us allocate without bound).
inline constexpr int kMaxNavigationsPerTab = 50;
inline constexpr size_t kMaxTabsPerWindow = 500;
inline constexpr size_t kMaxWindows = 32;
inline constexpr size_t kMaxWorkspacesPerWindow = 64;
inline constexpr size_t kMaxWorkspaceNameBytes = 160;
inline constexpr size_t kMaxClosedTabs = 25;
inline constexpr int kMinWindowSize = 400;
inline constexpr int kMaxWindowSize = 16384;

// Binary format: magic, version, then windows/workspaces/tabs/navigations
// (base::Pickle). Version 1 files (no workspaces) load as one workspace;
// version 2 files (no window size, split pairs or closed tabs) load without
// them.
std::string SerializeSession(const SessionState& state);
// Returns nullopt for anything malformed; indices are clamped into range.
std::optional<SessionState> ParseSession(std::string_view data);

// True if any page in the tab's history was visited at or after `begin`
// (base::Time() = all time) or has no timestamp: clearing history for that
// range must also forget the tab.
bool TabVisitedSince(const TabState& tab, base::Time begin);

// Snapshot one tab's back/forward history (at most kMaxNavigationsPerTab
// entries around the current one). A tab that never navigated gives an
// empty TabState (restored as a new tab).
TabState CaptureTab(content::WebContents* contents);

// Rebuilds history into a fresh WebContents. Nothing loads yet: the page is
// fetched only when the tab is first shown (NavigationController::
// LoadIfNecessary), which keeps startup fast with many restored tabs.
void RestoreTab(content::WebContents* contents, const TabState& state);

// --- Persistence ---

// Keeps "<profile>/Session" up to date. Changes are batched (at most one
// write per second), serialized on the UI thread and written atomically
// (temp file + rename) on a background thread, so a crash at any moment
// leaves either the previous or the new file, never a torn one.
class SessionStore : public base::ImportantFileWriter::DataSerializer {
 public:
  // `capture` returns the current state of all windows when a write is due.
  SessionStore(const base::FilePath& profile_dir,
               base::RepeatingCallback<SessionState()> capture);
  ~SessionStore() override;

  // Reads the last saved session (blocking; call during startup only).
  std::optional<SessionState> Load();
  // Same, read on a background thread (for profiles opened later).
  void LoadAsync(
      base::OnceCallback<void(std::optional<SessionState>)> done);

  // Something changed (navigation, tab opened/closed/switched).
  void MarkDirty();

  // The last window is closing or the browser is shutting down: write the
  // current state now and ignore later changes, so tearing down the tabs
  // doesn't overwrite the session with an empty one.
  void FlushAndFreeze();
  // A new window of this profile opened after FlushAndFreeze(): resume.
  void Unfreeze();

  // base::ImportantFileWriter::DataSerializer
  std::optional<std::string> SerializeData() override;

 private:
  base::FilePath path_;
  base::RepeatingCallback<SessionState()> capture_;
  base::ImportantFileWriter writer_;
  bool frozen_ = false;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_SESSION_STORE_H_
