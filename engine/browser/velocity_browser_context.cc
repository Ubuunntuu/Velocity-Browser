#include "velocity/browser/velocity_browser_context.h"

#include "services/network/public/cpp/cookie_encryption_provider_impl.h"

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/version_info/channel.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/history/content/browser/history_database_helper.h"
#include "components/prefs/json_pref_store.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/pref_service_factory.h"
#include "components/history/core/browser/history_database_params.h"
#include "components/history/core/browser/history_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/zoom_level_delegate.h"
#include "velocity/browser/notifications/velocity_notification_service.h"
#include "velocity/browser/permissions/site_permissions.h"
#include "velocity/browser/velocity_bookmark_client.h"
#include "velocity/browser/session_store.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/velocity_download_manager_delegate.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

VelocityBrowserContext::VelocityBrowserContext(
    const base::FilePath& path,
    bool off_the_record,
    os_crypt_async::OSCryptAsync* os_crypt,
    bool load_async)
    : path_(path), off_the_record_(off_the_record) {
  // Runs during PreMainMessageLoopRun, before the UI thread forbids blocking:
  // the profile directory must exist, and the small Preferences file is read
  // once here. Later writes are batched onto a background sequence.
  if (!off_the_record_ && !load_async) base::CreateDirectory(path_);
  if (!off_the_record_) {
    // Syncable only because //components/content_settings registers its
    // prefs on that type; nothing is synced.
    auto registry = base::MakeRefCounted<user_prefs::PrefRegistrySyncable>();
    prefs::RegisterProfilePrefs(registry.get());
    SitePermissions::RegisterProfilePrefs(registry.get());
    PrefServiceFactory factory;
    factory.set_user_prefs(
        base::MakeRefCounted<JsonPrefStore>(path_.Append("Preferences")));
    factory.set_async(load_async);
    prefs_ = factory.Create(registry);
  }
  if (!off_the_record_) {
    // All database I/O runs on the history backend sequence, never the UI
    // thread.
    history_ = std::make_unique<history::HistoryService>();
    history_->Init(history::HistoryDatabaseParamsForPath(
        path_, version_info::Channel::UNKNOWN));
    bookmarks_ = std::make_unique<bookmarks::BookmarkModel>(
        std::make_unique<VelocityBookmarkClient>(os_crypt));
    bookmarks_->Load(path_);  // reads/decrypts on a background sequence
    if (os_crypt) {
      cookie_encryption_ =
          std::make_unique<CookieEncryptionProviderImpl>(os_crypt);
    }
    session_store_ = std::make_unique<SessionStore>(
        path_, base::BindRepeating(&VelocityWindow::CaptureSession,
                                   base::Unretained(this)));
  }
}

void VelocityBrowserContext::RunWhenReady(base::OnceClosure done) {
  PrefService* p = prefs();
  if (!p ||
      p->GetInitializationStatus() != PrefService::INITIALIZATION_STATUS_WAITING) {
    std::move(done).Run();
    return;
  }
  p->AddPrefInitObserver(base::BindOnce(
      [](base::OnceClosure done, bool) { std::move(done).Run(); },
      std::move(done)));
}

// static
std::unique_ptr<VelocityBrowserContext> VelocityBrowserContext::CreatePrivate(
    VelocityBrowserContext* parent) {
  // Same path as the parent (content needs one), but off the record: content
  // keeps every storage partition of this profile in memory.
  auto context = std::make_unique<VelocityBrowserContext>(
      parent->GetPath(), /*off_the_record=*/true, /*os_crypt=*/nullptr);
  context->parent_ = parent;
  return context;
}

VelocityBrowserContext::~VelocityBrowserContext() {
  // From here on site_permissions() returns null: a late caller (a WebUI
  // handler, a pref observer while prefs_ is being destroyed) must not
  // build a new one on top of half-destroyed settings.
  destroying_ = true;
  // The DownloadManager belongs to the BrowserContext base class and shuts
  // down in its destructor, after our members (including the delegate) are
  // already gone. Disconnect the delegate first so the manager never calls
  // into freed memory (this crashed every shutdown before).
  if (download_delegate_) {
    GetDownloadManager()->SetDelegate(nullptr);
    download_delegate_.reset();
  }
  session_store_.reset();  // windows already saved it via FlushAndFreeze()
  if (prefs_) prefs_->CommitPendingWrite();  // recent settings changes
  bookmarks_.reset();  // flushes pending writes
  if (history_) history_->Shutdown();
  NotifyWillBeDestroyed();
  ShutdownStoragePartitions();
  notification_service_.reset();  // closes its desktop notifications
  site_permissions_.reset();  // before prefs_ (its settings) go away
}

SitePermissions* VelocityBrowserContext::site_permissions() {
  if (!site_permissions_ && !destroying_) {
    PrefService* p = prefs();
    if (!p || p->GetInitializationStatus() ==
                  PrefService::INITIALIZATION_STATUS_WAITING) {
      return nullptr;
    }
    site_permissions_ =
        std::make_unique<SitePermissions>(this, p, off_the_record_);
    // Only now: the manager asks for this profile's services while it is
    // built (doing it in the constructor recursed forever).
    site_permissions_->CreateManager();
  }
  return site_permissions_.get();
}

base::FilePath VelocityBrowserContext::GetPath() const { return path_; }
bool VelocityBrowserContext::IsOffTheRecord() { return off_the_record_; }

std::unique_ptr<content::ZoomLevelDelegate>
VelocityBrowserContext::CreateZoomLevelDelegate(const base::FilePath&) {
  return nullptr;
}

// Returning nullptr from the delegates below means content uses its built-in
// safe default (for permissions: deny), never a silent grant.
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
// Web notifications as desktop notifications; private profiles get none
// (their notification permission is always denied).
content::PlatformNotificationService*
VelocityBrowserContext::GetPlatformNotificationService() {
  if (off_the_record_ || destroying_) return nullptr;
  if (!notification_service_)
    notification_service_ = std::make_unique<VelocityNotificationService>(this);
  return notification_service_.get();
}
content::PushMessagingService*
VelocityBrowserContext::GetPushMessagingService() { return nullptr; }
content::StorageNotificationService*
VelocityBrowserContext::GetStorageNotificationService() { return nullptr; }
content::SSLHostStateDelegate*
VelocityBrowserContext::GetSSLHostStateDelegate() { return nullptr; }
// Chromium's permission manager (//components/permissions); requests with
// no handler there are denied.
content::PermissionControllerDelegate*
VelocityBrowserContext::GetPermissionControllerDelegate() {
  SitePermissions* p = site_permissions();
  return p ? p->controller_delegate() : nullptr;  // null = deny everything
}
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
