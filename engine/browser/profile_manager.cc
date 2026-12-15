#include "velocity/browser/profile_manager.h"
#include "velocity/browser/privacy_cleanup.h"
#include "velocity/browser/secure_dns.h"

#include <algorithm>
#include <array>
#include <set>
#include <utility>

#include "base/check.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "components/prefs/json_pref_store.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/pref_service_factory.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "velocity/browser/session_store.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

namespace {

ProfileManager* g_instance = nullptr;

constexpr char kDefaultDir[] = "Default";
constexpr size_t kMaxNameLength = 40;

// "<user data>/Local State" keys.
constexpr char kProfilesList[] = "velocity.profiles.list";
constexpr char kLastOpen[] = "velocity.profiles.last_open";
constexpr char kLastUsed[] = "velocity.profiles.last_used";
constexpr char kPendingDelete[] = "velocity.profiles.pending_delete";

constexpr std::array<SkColor, kProfileColorCount> kColors = {
    SkColorSetRGB(0x3d, 0x8b, 0xff), SkColorSetRGB(0x9b, 0x5c, 0xff),
    SkColorSetRGB(0x2e, 0xb8, 0x7a), SkColorSetRGB(0xf0, 0x8c, 0x2a),
    SkColorSetRGB(0xe0, 0x4f, 0x6a), SkColorSetRGB(0x1f, 0xb5, 0xc9),
    SkColorSetRGB(0xd4, 0xb0, 0x1c), SkColorSetRGB(0x8a, 0x8f, 0xa0)};

}  // namespace

std::string SanitizeProfileName(std::string_view name) {
  std::u16string in = base::UTF8ToUTF16(name);
  std::u16string out;
  // Control characters are single UTF-16 code units, so dropping them can't
  // split a surrogate pair.
  for (char16_t c : in) {
    if (c < 0x20 || c == 0x7f) continue;
    out.push_back(c);
  }
  std::u16string trimmed;
  base::TrimWhitespace(out, base::TRIM_ALL, &trimmed);
  std::string result = base::UTF16ToUTF8(trimmed);
  if (result.size() > kMaxNameLength) {
    base::TruncateUTF8ToByteSize(result, kMaxNameLength, &result);
  }
  return result;
}

bool IsValidProfileDir(std::string_view dir) {
  if (dir == kDefaultDir) return true;
  constexpr std::string_view kPrefix = "Profile ";
  if (!base::StartsWith(dir, kPrefix)) return false;
  std::string_view digits = dir.substr(kPrefix.size());
  int n;
  return !digits.empty() && digits.size() <= 4 && digits[0] != '0' &&
         base::StringToInt(digits, &n) && n > 0;
}

std::string NextProfileDir(const std::vector<ProfileInfo>& profiles) {
  for (int n = 1;; ++n) {
    std::string dir = "Profile " + base::NumberToString(n);
    if (std::none_of(profiles.begin(), profiles.end(),
                     [&](const ProfileInfo& p) { return p.dir == dir; })) {
      return dir;
    }
  }
}

SkColor ProfileColor(int index) {
  return kColors[std::clamp(index, 0, kProfileColorCount - 1)];
}

ProfileManager::ProfileManager(const base::FilePath& user_data_dir,
                               os_crypt_async::OSCryptAsync* os_crypt)
    : user_data_dir_(user_data_dir), os_crypt_(os_crypt) {
  CHECK(!g_instance);
  g_instance = this;

  // Read once at startup (small file, UI thread may still block here).
  base::CreateDirectory(user_data_dir_);
  auto registry = base::MakeRefCounted<PrefRegistrySimple>();
  registry->RegisterListPref(kProfilesList);
  registry->RegisterListPref(kLastOpen);
  registry->RegisterStringPref(kLastUsed, kDefaultDir);
  registry->RegisterListPref(kPendingDelete);
  RegisterSecureDnsPrefs(registry.get());
  PrefServiceFactory factory;
  factory.set_user_prefs(base::MakeRefCounted<JsonPrefStore>(
      user_data_dir_.Append("Local State")));
  local_state_ = factory.Create(registry);

  for (const base::Value& v : local_state_->GetList(kProfilesList)) {
    if (!v.is_dict()) continue;
    const std::string* dir = v.GetDict().FindString("dir");
    const std::string* name = v.GetDict().FindString("name");
    if (!dir || !IsValidProfileDir(*dir) || Find(*dir)) continue;
    ProfileInfo info;
    info.dir = *dir;
    info.name = name ? SanitizeProfileName(*name) : std::string();
    if (info.name.empty()) info.name = *dir;
    info.color = v.GetDict().FindInt("color").value_or(0);
    profiles_.push_back(std::move(info));
  }
  if (profiles_.empty()) {  // first run, or upgrade from a single profile
    profiles_.push_back({kDefaultDir, "Personal", 0});
    Save();
  }
  last_used_ = local_state_->GetString(kLastUsed);
  if (!Find(last_used_)) last_used_ = profiles_.front().dir;

  // Finish deletions that were interrupted (e.g. VELOCITY quit meanwhile).
  for (const base::Value& v : local_state_->GetList(kPendingDelete)) {
    if (v.is_string() && IsValidProfileDir(v.GetString()) &&
        !Find(v.GetString())) {
      DeleteFolderInBackground(v.GetString());
    }
  }
}

ProfileManager::~ProfileManager() {
  DestroyAll();
  g_instance = nullptr;
}

// static
ProfileManager* ProfileManager::Get() {
  return g_instance;
}

const ProfileInfo* ProfileManager::Find(std::string_view dir) const {
  for (const ProfileInfo& p : profiles_) {
    if (p.dir == dir) return &p;
  }
  return nullptr;
}

const ProfileInfo* ProfileManager::InfoFor(
    content::BrowserContext* context) const {
  auto* original = static_cast<VelocityBrowserContext*>(context)->original();
  return Find(original->GetPath().BaseName().value());
}

VelocityBrowserContext* ProfileManager::GetOrLoad(std::string_view dir) {
  if (!Find(dir)) return nullptr;
  auto it = loaded_.find(std::string(dir));
  if (it != loaded_.end()) return it->second.get();
  // Synchronous: startup only (see OpenProfile for the async path).
  auto context = std::make_unique<VelocityBrowserContext>(
      user_data_dir_.Append(dir), /*off_the_record=*/false, os_crypt_);
  auto* raw = context.get();
  loaded_[std::string(dir)] = std::move(context);
  WatchCleanup(raw, std::string(dir));
  return raw;
}

VelocityBrowserContext* ProfileManager::GetOrCreatePrivate(
    VelocityBrowserContext* parent) {
  parent = parent->original();
  auto& slot = private_[parent];
  if (!slot) slot = VelocityBrowserContext::CreatePrivate(parent);
  return slot.get();
}

std::vector<VelocityBrowserContext*> ProfileManager::LoadedProfiles() {
  std::vector<VelocityBrowserContext*> out;
  for (auto& [dir, ctx] : loaded_) out.push_back(ctx.get());
  return out;
}

VelocityBrowserContext* ProfileManager::LoadedProfile(std::string_view dir) {
  auto it = loaded_.find(std::string(dir));
  return it == loaded_.end() ? nullptr : it->second.get();
}

VelocityBrowserContext* ProfileManager::AnyLoadedProfile() {
  return loaded_.empty() ? nullptr : loaded_.begin()->second.get();
}

VelocityBrowserContext* ProfileManager::GetPrivateIfExists(
    VelocityBrowserContext* parent) {
  auto it = private_.find(parent->original());
  return it == private_.end() ? nullptr : it->second.get();
}

namespace {

// Opens `context`'s windows: its saved tabs if the profile restores on
// startup, otherwise one new tab; `url` becomes an extra active tab.
void OpenWindows(VelocityBrowserContext* context,
                 const GURL& url,
                 std::optional<SessionState> session) {
  if (session && !session->windows.empty()) {
    for (size_t i = 0; i < session->windows.size(); ++i) {
      VelocityWindow::Create(context, i == 0 ? url : GURL(),
                             &session->windows[i]);
    }
  } else {
    VelocityWindow::Create(context, url);
  }
}

bool WantsRestore(VelocityBrowserContext* context) {
  // Clearing history on close means the open tabs don't come back either.
  return context->session_store() &&
         context->prefs()->GetString(prefs::kStartup) == "restore" &&
         !context->prefs()->GetBoolean(prefs::kClearHistoryOnExit);
}

}  // namespace

void ProfileManager::OpenStartupProfiles(const GURL& url,
                                         const std::string& only_dir) {
  std::vector<std::string> dirs;
  if (!only_dir.empty() && Find(only_dir)) dirs.push_back(only_dir);
  for (const base::Value& v : local_state_->GetList(kLastOpen)) {
    if (!dirs.empty() && !only_dir.empty()) break;
    if (v.is_string() && Find(v.GetString()) &&
        std::ranges::find(dirs, v.GetString()) == dirs.end()) {
      dirs.push_back(v.GetString());
    }
  }
  if (dirs.empty()) dirs.push_back(last_used_);
  if (!only_dir.empty()) last_used_ = only_dir;
  // The last-used profile opens last so its window ends up in front, and it
  // gets the command-line URL.
  std::stable_partition(dirs.begin(), dirs.end(),
                        [&](const std::string& d) { return d != last_used_; });
  for (const std::string& dir : dirs) {
    VelocityBrowserContext* context = GetOrLoad(dir);
    std::optional<SessionState> session;
    if (WantsRestore(context)) session = context->session_store()->Load();
    OpenWindows(context, dir == dirs.back() ? url : GURL(), std::move(session));
  }
}

void ProfileManager::OpenProfile(std::string_view dir_view, const GURL& url) {
  if (!Find(dir_view)) return;
  std::string dir(dir_view);
  auto open = [](base::WeakPtr<ProfileManager> self, std::string dir,
                 GURL url) {
    if (!self) return;
    VelocityBrowserContext* context = self->loaded_[dir].get();
    if (VelocityWindow::ActivateWindowFor(context)) return;
    if (!WantsRestore(context)) {
      OpenWindows(context, url, std::nullopt);
      return;
    }
    context->session_store()->LoadAsync(base::BindOnce(
        [](base::WeakPtr<ProfileManager> self, std::string dir, GURL url,
           std::optional<SessionState> session) {
          if (!self || !self->loaded_.count(dir)) return;
          OpenWindows(self->loaded_[dir].get(), url, std::move(session));
        },
        self, dir, url));
  };

  if (loaded_.count(dir)) {
    open(weak_factory_.GetWeakPtr(), dir, url);
    return;
  }
  // Not loaded yet: create its folder off the UI thread, then load its
  // settings asynchronously; the window opens when everything is ready.
  base::FilePath path = user_data_dir_.Append(dir);
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_BLOCKING},
      base::BindOnce(base::IgnoreResult(&base::CreateDirectory), path),
      base::BindOnce(
          [](base::WeakPtr<ProfileManager> self, std::string dir,
             base::FilePath path, GURL url, decltype(open) open) {
            if (!self || !self->Find(dir)) return;
            if (!self->loaded_.count(dir)) {
              self->loaded_[dir] = std::make_unique<VelocityBrowserContext>(
                  path, /*off_the_record=*/false, self->os_crypt_,
                  /*load_async=*/true);
              self->WatchCleanup(self->loaded_[dir].get(), dir);
            }
            self->loaded_[dir]->RunWhenReady(
                base::BindOnce(open, self, dir, url));
          },
          weak_factory_.GetWeakPtr(), dir, path, url, open));
}

void ProfileManager::WatchCleanup(VelocityBrowserContext* context,
                                  std::string dir) {
  // Once its settings are loaded, as a task (never mid-construction or
  // before the main loop runs).
  context->RunWhenReady(base::BindOnce(
      [](base::WeakPtr<ProfileManager> self, std::string dir) {
        base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE,
            base::BindOnce(
                [](base::WeakPtr<ProfileManager> self, std::string dir) {
                  if (!self) return;
                  if (VelocityBrowserContext* c = self->LoadedProfile(dir))
                    OnProfileReady(c);
                },
                self, std::move(dir)));
      },
      weak_factory_.GetWeakPtr(), std::move(dir)));
}

std::string ProfileManager::last_used_dir() const {
  return last_used_;
}

std::string ProfileManager::CreateProfile(std::string_view name) {
  ProfileInfo info;
  info.dir = NextProfileDir(profiles_);
  info.name = SanitizeProfileName(name);
  if (info.name.empty()) info.name = info.dir;
  info.color = static_cast<int>(profiles_.size()) % kProfileColorCount;
  profiles_.push_back(info);
  Save();
  NotifyChanged();
  return info.dir;
}

bool ProfileManager::Rename(std::string_view dir, std::string_view name) {
  std::string clean = SanitizeProfileName(name);
  for (ProfileInfo& p : profiles_) {
    if (p.dir == dir && !clean.empty()) {
      p.name = clean;
      Save();
      NotifyChanged();
      return true;
    }
  }
  return false;
}

bool ProfileManager::Delete(std::string_view dir_view) {
  if (profiles_.size() <= 1 || !Find(dir_view)) return false;
  std::string dir(dir_view);
  auto loaded = loaded_.find(dir);
  VelocityBrowserContext* context =
      loaded == loaded_.end() ? nullptr : loaded->second.get();

  // Never leave the user with no window: if every open window belongs to
  // this profile, open another profile first.
  if (context && VelocityWindow::OnlyWindowsOf(context)) {
    for (const ProfileInfo& p : profiles_) {
      if (p.dir != dir) {
        OpenProfile(p.dir);
        break;
      }
    }
  }

  std::erase_if(profiles_, [&](const ProfileInfo& p) { return p.dir == dir; });
  if (last_used_ == dir) last_used_ = profiles_.front().dir;
  {
    ScopedListPrefUpdate pending(local_state_.get(), kPendingDelete);
    pending->Append(dir);
  }
  Save();
  NotifyChanged();

  if (context) {
    if (auto it = private_.find(context); it != private_.end())
      VelocityWindow::CloseWindowsFor(it->second.get());
    VelocityWindow::CloseWindowsFor(context);
  }
  FinishDelete(dir);
  return true;
}

void ProfileManager::FinishDelete(std::string dir) {
  auto loaded = loaded_.find(dir);
  if (loaded != loaded_.end()) {
    VelocityBrowserContext* context = loaded->second.get();
    auto priv = private_.find(context);
    const bool windows_left =
        VelocityWindow::HasWindowFor(context) ||
        (priv != private_.end() &&
         VelocityWindow::HasWindowFor(priv->second.get()));
    if (windows_left) {  // windows close asynchronously; check again shortly
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(&ProfileManager::FinishDelete,
                         weak_factory_.GetWeakPtr(), dir),
          base::Milliseconds(50));
      return;
    }
    if (priv != private_.end()) private_.erase(priv);
    loaded_.erase(loaded);  // profile shuts down; its files are released
  }
  DeleteFolderInBackground(dir);
}

void ProfileManager::DeleteFolderInBackground(std::string dir) {
  CHECK(IsValidProfileDir(dir));  // never anything but our own folders
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
                  base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(base::IgnoreResult(&base::DeletePathRecursively),
                     user_data_dir_.Append(dir)),
      base::BindOnce(
          [](base::WeakPtr<ProfileManager> self, std::string dir) {
            if (!self) return;
            ScopedListPrefUpdate pending(self->local_state_.get(),
                                         kPendingDelete);
            pending->EraseValue(base::Value(dir));
          },
          weak_factory_.GetWeakPtr(), dir));
}

void ProfileManager::OnWindowsChanged(VelocityBrowserContext* context,
                                      bool opened) {
  if (context->IsOffTheRecord()) {
    if (!opened) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&ProfileManager::DestroyPrivateIfUnused,
                                    weak_factory_.GetWeakPtr()));
    }
    return;
  }
  if (shutting_down_) return;
  if (opened) {
    last_used_ = context->GetPath().BaseName().value();
    local_state_->SetString(kLastUsed, last_used_);
  }
  // Profiles with normal windows open = the ones to reopen next start. When
  // the very last window closes VELOCITY is quitting: keep the list as is.
  base::ListValue open;
  for (const ProfileInfo& p : profiles_) {
    auto it = loaded_.find(p.dir);
    if (it != loaded_.end() && VelocityWindow::HasWindowFor(it->second.get()))
      open.Append(p.dir);
  }
  if (!open.empty()) local_state_->SetList(kLastOpen, std::move(open));
  // Written now (in the background), not after the default 10 s delay, so a
  // crash or power loss still reopens the right profiles.
  local_state_->CommitPendingWrite();
}

void ProfileManager::DestroyPrivateIfUnused() {
  for (auto it = private_.begin(); it != private_.end();) {
    if (!VelocityWindow::HasWindowFor(it->second.get())) {
      it = private_.erase(it);
    } else {
      ++it;
    }
  }
}

void ProfileManager::FlushAllSessions() {
  for (auto& [dir, context] : loaded_) {
    if (SessionStore* store = context->session_store()) store->FlushAndFreeze();
  }
}

void ProfileManager::DestroyAll() {
  private_.clear();  // private profiles borrow from their parents
  loaded_.clear();
  if (local_state_) local_state_->CommitPendingWrite();
}

base::CallbackListSubscription ProfileManager::AddObserver(
    base::RepeatingClosure callback) {
  return observers_.Add(std::move(callback));
}

void ProfileManager::Save() {
  base::ListValue list;
  for (const ProfileInfo& p : profiles_) {
    base::DictValue d;
    d.Set("dir", p.dir);
    d.Set("name", p.name);
    d.Set("color", p.color);
    list.Append(std::move(d));
  }
  local_state_->SetList(kProfilesList, std::move(list));
  local_state_->CommitPendingWrite();  // profile list changes are rare
}

void ProfileManager::NotifyChanged() {
  observers_.Notify();
}

}  // namespace velocity
