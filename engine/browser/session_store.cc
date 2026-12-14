#include "velocity/browser/session_store.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/files/file_util.h"
#include "base/pickle.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/web_contents.h"

namespace velocity {

namespace {

constexpr uint32_t kMagic = 0x56534553;  // "VSES"
constexpr int kVersion = 2;  // 2: workspaces
// Per-navigation cap on serialized page state (scroll/form state).
constexpr int kMaxNavigationBytes = 256 * 1024;
constexpr char kFileName[] = "Session";

}  // namespace

namespace {

void WriteTabs(const std::vector<TabState>& tabs, base::Pickle& pickle) {
  pickle.WriteInt(static_cast<int>(tabs.size()));
  for (const TabState& tab : tabs) {
    pickle.WriteInt(tab.current);
    pickle.WriteInt(static_cast<int>(tab.navigations.size()));
    for (const auto& nav : tab.navigations)
      nav.WriteToPickle(kMaxNavigationBytes, &pickle);
  }
}

// Reads a tab list; false if malformed. Indices are clamped.
bool ReadTabs(base::PickleIterator& it, std::vector<TabState>& tabs) {
  int tab_count;
  if (!it.ReadInt(&tab_count) || tab_count < 0 ||
      static_cast<size_t>(tab_count) > kMaxTabsPerWindow) {
    return false;
  }
  for (int t = 0; t < tab_count; ++t) {
    TabState tab;
    int nav_count;
    if (!it.ReadInt(&tab.current) || !it.ReadInt(&nav_count) ||
        nav_count < 0 || nav_count > kMaxNavigationsPerTab) {
      return false;
    }
    tab.navigations.resize(nav_count);
    for (auto& nav : tab.navigations) {
      if (!nav.ReadFromPickle(&it)) return false;
    }
    tab.current =
        tab.navigations.empty() ? 0 : std::clamp(tab.current, 0, nav_count - 1);
    tabs.push_back(std::move(tab));
  }
  return true;
}

}  // namespace

std::string SerializeSession(const SessionState& state) {
  base::Pickle pickle;
  pickle.WriteUInt32(kMagic);
  pickle.WriteInt(kVersion);
  pickle.WriteInt(static_cast<int>(state.windows.size()));
  for (const WindowState& window : state.windows) {
    pickle.WriteInt(window.current);
    pickle.WriteInt(static_cast<int>(window.workspaces.size()));
    for (const WorkspaceState& ws : window.workspaces) {
      pickle.WriteString(ws.name.substr(0, kMaxWorkspaceNameBytes));
      pickle.WriteInt(ws.color);
      pickle.WriteInt(ws.active);
      WriteTabs(ws.tabs, pickle);
    }
  }
  return std::string(reinterpret_cast<const char*>(pickle.data()),
                     pickle.size());
}

std::optional<SessionState> ParseSession(std::string_view data) {
  base::Pickle pickle =
      base::Pickle::WithUnownedBuffer(base::as_byte_span(data));
  base::PickleIterator it(pickle);
  uint32_t magic;
  int version, window_count;
  if (!it.ReadUInt32(&magic) || magic != kMagic || !it.ReadInt(&version) ||
      (version != 1 && version != 2) || !it.ReadInt(&window_count) ||
      window_count < 0 || static_cast<size_t>(window_count) > kMaxWindows) {
    return std::nullopt;
  }
  SessionState state;
  for (int w = 0; w < window_count; ++w) {
    WindowState window;
    if (version == 1) {  // one implicit workspace
      WorkspaceState ws;
      ws.name = "Workspace 1";
      if (!it.ReadInt(&ws.active) || !ReadTabs(it, ws.tabs))
        return std::nullopt;
      window.workspaces.push_back(std::move(ws));
    } else {
      int ws_count;
      if (!it.ReadInt(&window.current) || !it.ReadInt(&ws_count) ||
          ws_count < 0 ||
          static_cast<size_t>(ws_count) > kMaxWorkspacesPerWindow) {
        return std::nullopt;
      }
      for (int i = 0; i < ws_count; ++i) {
        WorkspaceState ws;
        if (!it.ReadString(&ws.name) ||
            ws.name.size() > kMaxWorkspaceNameBytes ||
            !it.ReadInt(&ws.color) || !it.ReadInt(&ws.active) ||
            !ReadTabs(it, ws.tabs)) {
          return std::nullopt;
        }
        window.workspaces.push_back(std::move(ws));
      }
    }
    for (auto& ws : window.workspaces) {
      ws.active = ws.tabs.empty()
                      ? 0
                      : std::clamp(ws.active, 0,
                                   static_cast<int>(ws.tabs.size()) - 1);
    }
    if (window.workspaces.empty()) continue;
    bool any_tabs = false;
    for (const auto& ws : window.workspaces) any_tabs |= !ws.tabs.empty();
    if (!any_tabs) continue;  // nothing to restore in this window
    window.current = std::clamp(window.current, 0,
                                static_cast<int>(window.workspaces.size()) - 1);
    state.windows.push_back(std::move(window));
  }
  return state;
}

TabState CaptureTab(content::WebContents* contents) {
  TabState tab;
  content::NavigationController& controller = contents->GetController();
  const int count = controller.GetEntryCount();
  int current = controller.GetLastCommittedEntryIndex();
  if (count <= 0 || current < 0) return tab;
  // Keep a window of history around the current entry.
  const int begin = std::max(0, current - (kMaxNavigationsPerTab - 10));
  const int end = std::min(count, begin + kMaxNavigationsPerTab);
  int saved_current = 0;
  for (int i = begin; i < end; ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    if (entry && entry->GetURL().is_valid()) {
      tab.navigations.push_back(
          sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
              static_cast<int>(tab.navigations.size()), entry));
    }
    // The current page, or the nearest saved one before it if it was skipped.
    if (i == current && !tab.navigations.empty())
      saved_current = static_cast<int>(tab.navigations.size()) - 1;
  }
  tab.current = saved_current;
  return tab;
}

void RestoreTab(content::WebContents* contents, const TabState& state) {
  if (state.navigations.empty()) return;  // was a new tab
  std::vector<std::unique_ptr<content::NavigationEntry>> entries =
      sessions::ContentSerializedNavigationBuilder::ToNavigationEntries(
          state.navigations, contents->GetBrowserContext());
  contents->GetController().Restore(state.current,
                                    content::RestoreType::kRestored, &entries);
}

SessionStore::SessionStore(const base::FilePath& profile_dir,
                           base::RepeatingCallback<SessionState()> capture)
    : path_(profile_dir.Append(kFileName)),
      capture_(std::move(capture)),
      writer_(path_,
              base::ThreadPool::CreateSequencedTaskRunner(
                  {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
                   // The final write at shutdown must finish.
                   base::TaskShutdownBehavior::BLOCK_SHUTDOWN}),
              /*interval=*/base::Seconds(1)) {}

SessionStore::~SessionStore() {
  if (writer_.HasPendingWrite()) writer_.DoScheduledWrite();
}

std::optional<SessionState> SessionStore::Load() {
  std::string data;
  // Small file, read once during startup before the UI thread forbids
  // blocking. A missing or damaged file simply means "nothing to restore".
  if (!base::ReadFileToStringWithMaxSize(path_, &data, 64 * 1024 * 1024))
    return std::nullopt;
  return ParseSession(data);
}

void SessionStore::LoadAsync(
    base::OnceCallback<void(std::optional<SessionState>)> done) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_BLOCKING},
      base::BindOnce(
          [](const base::FilePath& path) -> std::optional<SessionState> {
            std::string data;
            if (!base::ReadFileToStringWithMaxSize(path, &data,
                                                   64 * 1024 * 1024)) {
              return std::nullopt;
            }
            return ParseSession(data);
          },
          path_),
      std::move(done));
}

void SessionStore::MarkDirty() {
  if (!frozen_) writer_.ScheduleWrite(this);
}

void SessionStore::FlushAndFreeze() {
  if (frozen_) return;
  std::optional<std::string> data = SerializeData();
  frozen_ = true;  // also turns any still-scheduled write into a no-op
  if (data) writer_.WriteNow(std::move(*data));
}

void SessionStore::Unfreeze() {
  if (!frozen_) return;
  frozen_ = false;
  MarkDirty();
}

std::optional<std::string> SessionStore::SerializeData() {
  // After FlushAndFreeze() the windows are being torn down; a late scheduled
  // write would capture an empty session and overwrite the real one.
  if (frozen_) return std::nullopt;
  return SerializeSession(capture_.Run());
}

}  // namespace velocity
