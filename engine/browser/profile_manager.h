#ifndef VELOCITY_BROWSER_PROFILE_MANAGER_H_
#define VELOCITY_BROWSER_PROFILE_MANAGER_H_

#include <memory>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"

namespace os_crypt_async { class OSCryptAsync; }

namespace velocity {

class VelocityBrowserContext;

// Owns the browser's profiles: the regular one (on disk) and, while any
// private window is open, one private profile that lives only in memory.
// When the last private window closes the private profile is destroyed,
// taking its cookies, cache and site storage with it.
class ProfileManager {
 public:
  ProfileManager(const base::FilePath& profile_dir,
                 os_crypt_async::OSCryptAsync* os_crypt);
  ~ProfileManager();

  static ProfileManager* Get();  // the single instance (UI thread)

  VelocityBrowserContext* regular() { return regular_.get(); }
  VelocityBrowserContext* GetOrCreatePrivate();
  VelocityBrowserContext* private_profile() { return private_.get(); }

  // Called (posted) after a private window is gone: destroys the private
  // profile if no window uses it any more.
  void DestroyPrivateIfUnused();

  // Shutdown: private profile first (it borrows from the regular one).
  void DestroyAll();

 private:
  std::unique_ptr<VelocityBrowserContext> regular_;
  std::unique_ptr<VelocityBrowserContext> private_;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PROFILE_MANAGER_H_
