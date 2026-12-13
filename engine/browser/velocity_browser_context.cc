#include "velocity/browser/velocity_browser_context.h"

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/version_info/channel.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/history/content/browser/history_database_helper.h"
#include "components/history/core/browser/history_database_params.h"
#include "components/history/core/browser/history_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/zoom_level_delegate.h"
#include "velocity/browser/velocity_bookmark_client.h"
#include "velocity/browser/session_store.h"
#include "velocity/browser/velocity_download_manager_delegate.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

VelocityBrowserContext::VelocityBrowserContext(
    const base::FilePath& path,
    bool off_the_record,
    os_crypt_async::OSCryptAsync* os_crypt)
    : path_(path), off_the_record_(off_the_record) {
  if (!off_the_record_) {
    // Runs during PreMainMessageLoopRun, before the UI thread forbids
    // blocking; HistoryBackend needs the directory to exist.
    base::CreateDirectory(path_);
    // All database I/O runs on the history backend sequence, never the UI
    // thread.
    history_ = std::make_unique<history::HistoryService>();
    history_->Init(history::HistoryDatabaseParamsForPath(
        path_, version_info::Channel::UNKNOWN));
    bookmarks_ = std::make_unique<bookmarks::BookmarkModel>(
        std::make_unique<VelocityBookmarkClient>(os_crypt));
    bookmarks_->Load(path_);  // reads/decrypts on a background sequence
    session_store_ = std::make_unique<SessionStore>(
        path_, base::BindRepeating(&VelocityWindow::CaptureSession,
                                   base::Unretained(this)));
  }
}

VelocityBrowserContext::~VelocityBrowserContext() {
  // The DownloadManager belongs to the BrowserContext base class and shuts
  // down in its destructor, after our members (including the delegate) are
  // already gone. Disconnect the delegate first so the manager never calls
  // into freed memory (this crashed every shutdown before).
  if (download_delegate_) {
    GetDownloadManager()->SetDelegate(nullptr);
    download_delegate_.reset();
  }
  session_store_.reset();  // windows already saved it via FlushAndFreeze()
  bookmarks_.reset();  // flushes pending writes
  if (history_) history_->Shutdown();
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
VelocityBrowserContext::GetDownloadManagerDelegate() {
  if (!download_delegate_) {
    download_delegate_ =
        std::make_unique<VelocityDownloadManagerDelegate>(this);
  }
  return download_delegate_.get();
}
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
