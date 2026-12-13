#include "velocity/browser/profile_manager.h"

#include "base/check.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

namespace {
ProfileManager* g_instance = nullptr;
}  // namespace

ProfileManager::ProfileManager(const base::FilePath& profile_dir,
                               os_crypt_async::OSCryptAsync* os_crypt)
    : regular_(std::make_unique<VelocityBrowserContext>(
          profile_dir, /*off_the_record=*/false, os_crypt)) {
  CHECK(!g_instance);
  g_instance = this;
}

ProfileManager::~ProfileManager() {
  DestroyAll();
  g_instance = nullptr;
}

// static
ProfileManager* ProfileManager::Get() {
  return g_instance;
}

VelocityBrowserContext* ProfileManager::GetOrCreatePrivate() {
  if (!private_)
    private_ = VelocityBrowserContext::CreatePrivate(regular_.get());
  return private_.get();
}

void ProfileManager::DestroyPrivateIfUnused() {
  if (private_ && !VelocityWindow::HasWindowFor(private_.get()))
    private_.reset();
}

void ProfileManager::DestroyAll() {
  private_.reset();
  regular_.reset();
}

}  // namespace velocity
