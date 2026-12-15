#ifndef VELOCITY_BROWSER_PROFILE_MANAGER_H_
#define VELOCITY_BROWSER_PROFILE_MANAGER_H_

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"

class PrefService;
namespace content { class BrowserContext; }
namespace os_crypt_async { class OSCryptAsync; }

namespace velocity {

class VelocityBrowserContext;

struct ProfileInfo {
  std::string dir;   // folder under the user data dir: "Default", "Profile 3"
  std::string name;  // shown to the user
  int color = 0;     // index into ProfileColor()
};

// --- Pure helpers (unit-tested) ---

// Trims, drops control characters, caps at 40 characters. May return "".
std::string SanitizeProfileName(std::string_view name);
// Only names VELOCITY generates are valid folders ("Default", "Profile N"),
// so nothing user-typed ever becomes a path.
bool IsValidProfileDir(std::string_view dir);
// First unused "Profile N" (N >= 1).
std::string NextProfileDir(const std::vector<ProfileInfo>& profiles);
SkColor ProfileColor(int index);
inline constexpr int kProfileColorCount = 8;

// Owns every profile. Profiles are listed in "<user data>/Local State" and
// loaded only when a window needs them; each can have one private
// (in-memory) companion profile while private windows of it are open.
class ProfileManager {
 public:
  ProfileManager(const base::FilePath& user_data_dir,
                 os_crypt_async::OSCryptAsync* os_crypt);
  ~ProfileManager();

  static ProfileManager* Get();  // the single instance (UI thread)

  const std::vector<ProfileInfo>& profiles() const { return profiles_; }
  const ProfileInfo* Find(std::string_view dir) const;
  // Works for private profiles too (reports the profile they belong to).
  const ProfileInfo* InfoFor(content::BrowserContext* context) const;

  // Loads (or returns) the profile in `dir`; null if it isn't listed.
  VelocityBrowserContext* GetOrLoad(std::string_view dir);
  VelocityBrowserContext* GetOrCreatePrivate(VelocityBrowserContext* parent);
  // Some loaded regular profile (for browser-wide downloads that send no
  // cookies, like filter lists); null if none is loaded yet.
  VelocityBrowserContext* AnyLoadedProfile();
  // Regular (not private) profiles currently loaded, and one by folder.
  std::vector<VelocityBrowserContext*> LoadedProfiles();
  VelocityBrowserContext* LoadedProfile(std::string_view dir);
  base::WeakPtr<ProfileManager> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }
  // Browser-wide settings ("<user data>/Local State").
  PrefService* local_state() { return local_state_.get(); }
  // Null if `parent` has no private windows open.
  VelocityBrowserContext* GetPrivateIfExists(VelocityBrowserContext* parent);

  // Brings the profile's window forward, or opens it (restoring its saved
  // tabs if its startup setting says so). `url` opens as an extra tab.
  void OpenProfile(std::string_view dir, const GURL& url = GURL());
  // Opens the profiles that were open when VELOCITY last quit (or only
  // `only_dir`, if given). Synchronous: startup only.
  void OpenStartupProfiles(const GURL& url, const std::string& only_dir = "");
  std::string last_used_dir() const;

  // Returns the new profile's dir.
  std::string CreateProfile(std::string_view name);
  bool Rename(std::string_view dir, std::string_view name);
  // Closes its windows, removes it, deletes its folder in the background.
  // Refuses to delete the last profile.
  bool Delete(std::string_view dir);

  // Windows call this when they open or close.
  void OnWindowsChanged(VelocityBrowserContext* context, bool opened);
  void DestroyPrivateIfUnused();
  // Shutdown: save every loaded profile's session while windows exist.
  void FlushAllSessions();
  void set_shutting_down() { shutting_down_ = true; }
  void DestroyAll();

  // Notified after any change to the profile list (names, colors, count).
  base::CallbackListSubscription AddObserver(base::RepeatingClosure callback);

 private:
  void Save();
  void NotifyChanged();
  void FinishDelete(std::string dir);
  void WatchCleanup(VelocityBrowserContext* context, std::string dir);
  void DeleteFolderInBackground(std::string dir);

  base::FilePath user_data_dir_;
  raw_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  std::unique_ptr<PrefService> local_state_;
  std::vector<ProfileInfo> profiles_;
  std::string last_used_;
  std::map<std::string, std::unique_ptr<VelocityBrowserContext>> loaded_;
  // parent profile -> its private profile
  std::map<VelocityBrowserContext*, std::unique_ptr<VelocityBrowserContext>>
      private_;
  base::RepeatingClosureList observers_;
  bool shutting_down_ = false;
  base::WeakPtrFactory<ProfileManager> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PROFILE_MANAGER_H_
