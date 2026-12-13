#include "velocity/browser/velocity_browser_context.h"

#include "content/public/browser/browser_context.h"
#include "content/public/browser/zoom_level_delegate.h"

namespace velocity {

VelocityBrowserContext::VelocityBrowserContext(const base::FilePath& path,
                                               bool off_the_record)
    : path_(path), off_the_record_(off_the_record) {}

VelocityBrowserContext::~VelocityBrowserContext() {
  NotifyWillBeDestroyed();
  ShutdownStoragePartitions();
}

base::FilePath VelocityBrowserContext::GetPath() const { return path_; }
bool VelocityBrowserContext::IsOffTheRecord() { return off_the_record_; }

std::unique_ptr<content::ZoomLevelDelegate>
VelocityBrowserContext::CreateZoomLevelDelegate(const base::FilePath&) {
  return nullptr;
}

// Milestone 1: returning nullptr from the delegates below means content uses
// its built-in safe default. In particular a null PermissionControllerDelegate
// DENIES every permission (camera, mic, geolocation, notifications) — never
// silently grants. Real delegates arrive in Phase 2/4/5 (see ROADMAP.md).
content::DownloadManagerDelegate*
VelocityBrowserContext::GetDownloadManagerDelegate() { return nullptr; }
content::BrowserPluginGuestManager* VelocityBrowserContext::GetGuestManager() {
  return nullptr;
}
storage::SpecialStoragePolicy*
VelocityBrowserContext::GetSpecialStoragePolicy() { return nullptr; }
content::PlatformNotificationService*
VelocityBrowserContext::GetPlatformNotificationService() { return nullptr; }
content::PushMessagingService*
VelocityBrowserContext::GetPushMessagingService() { return nullptr; }
content::StorageNotificationService*
VelocityBrowserContext::GetStorageNotificationService() { return nullptr; }
content::SSLHostStateDelegate*
VelocityBrowserContext::GetSSLHostStateDelegate() { return nullptr; }
content::PermissionControllerDelegate*
VelocityBrowserContext::GetPermissionControllerDelegate() { return nullptr; }
content::ClientHintsControllerDelegate*
VelocityBrowserContext::GetClientHintsControllerDelegate() { return nullptr; }
content::BackgroundFetchDelegate*
VelocityBrowserContext::GetBackgroundFetchDelegate() { return nullptr; }
content::BackgroundSyncController*
VelocityBrowserContext::GetBackgroundSyncController() { return nullptr; }
content::BrowsingDataRemoverDelegate*
VelocityBrowserContext::GetBrowsingDataRemoverDelegate() { return nullptr; }
content::ReduceAcceptLanguageControllerDelegate*
VelocityBrowserContext::GetReduceAcceptLanguageControllerDelegate() {
  return nullptr;
}
content::FileSystemAccessPermissionContext*
VelocityBrowserContext::GetFileSystemAccessPermissionContext() {
  return nullptr;
}

}  // namespace velocity
