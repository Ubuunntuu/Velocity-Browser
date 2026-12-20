#ifndef VELOCITY_BROWSER_VELOCITY_BROWSER_CONTEXT_H_
#define VELOCITY_BROWSER_VELOCITY_BROWSER_CONTEXT_H_

#include <memory>
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/browser_context.h"

class CookieEncryptionProviderImpl;
class PrefService;
namespace bookmarks { class BookmarkModel; }
namespace history { class HistoryService; }
namespace os_crypt_async { class OSCryptAsync; }

namespace velocity {

class SitePermissions;
class VelocityNotificationService;

class SessionStore;
class VelocityDownloadManagerDelegate;
class DownloadHistoryStore;
class VelocityClientHints;

// One profile. off_the_record=true gives a private profile whose storage is
// in-memory only and isolated from the regular profile.
class VelocityBrowserContext : public content::BrowserContext {
 public:
  // `os_crypt` (browser-wide, must outlive this) supplies the key that
  // encrypts on-disk profile data such as bookmarks.
  // `load_async`: the profile directory already exists and settings are read
  // in the background (opening a profile while the browser runs, when the UI
  // thread must not block). Use RunWhenReady() before relying on settings.
  VelocityBrowserContext(const base::FilePath& path,
                         bool off_the_record,
                         os_crypt_async::OSCryptAsync* os_crypt,
                         bool load_async = false);

  // Runs `done` once settings are loaded (immediately if they already are).
  void RunWhenReady(base::OnceClosure done);
  // The profile this one belongs to: itself, or the parent of a private one.
  VelocityBrowserContext* original() { return parent_ ? parent_.get() : this; }
  ~VelocityBrowserContext() override;

  // A private profile on top of `parent`: everything it stores (cookies,
  // cache, site storage, download list) lives in memory only. It records no
  // history and no session, and shares the parent's settings and bookmarks.
  static std::unique_ptr<VelocityBrowserContext> CreatePrivate(
      VelocityBrowserContext* parent);

  base::FilePath GetPath() const override;
  bool IsOffTheRecord() override;
  std::unique_ptr<content::ZoomLevelDelegate> CreateZoomLevelDelegate(
      const base::FilePath&) override;
  content::DownloadManagerDelegate* GetDownloadManagerDelegate() override;
  content::BrowserPluginGuestManager* GetGuestManager() override;
  storage::SpecialStoragePolicy* GetSpecialStoragePolicy() override;
  content::PlatformNotificationService* GetPlatformNotificationService()
      override;
  content::PushMessagingService* GetPushMessagingService() override;
  content::StorageNotificationService* GetStorageNotificationService() override;
  content::SSLHostStateDelegate* GetSSLHostStateDelegate() override;
  content::PermissionControllerDelegate* GetPermissionControllerDelegate()
      override;
  content::ClientHintsControllerDelegate* GetClientHintsControllerDelegate()
      override;
  content::BackgroundFetchDelegate* GetBackgroundFetchDelegate() override;
  content::BackgroundSyncController* GetBackgroundSyncController() override;
  content::BrowsingDataRemoverDelegate* GetBrowsingDataRemoverDelegate()
      override;
  content::ReduceAcceptLanguageControllerDelegate*
  GetReduceAcceptLanguageControllerDelegate() override;
  content::FileSystemAccessPermissionContext*
  GetFileSystemAccessPermissionContext() override;

  // Browsing history (SQLite "History" file in the profile dir). Null for
  // off-the-record profiles: private browsing never writes history.
  history::HistoryService* history_service() { return history_.get(); }
  // Loads the saved download list and keeps it up to date (first call;
  // later calls do nothing). Regular profiles only.
  void EnsureDownloadHistory();
  // Site permissions; created on first use, once preferences have loaded
  // (null before that).
  SitePermissions* site_permissions();
  // User settings ("<profile>/Preferences"; in memory when off the record).
  PrefService* prefs() { return parent_ ? parent_->prefs() : prefs_.get(); }
  // Bookmarks ("Bookmarks" file in the profile dir, loaded off the UI
  // thread). Null for off-the-record profiles.
  bookmarks::BookmarkModel* bookmark_model() {
    return parent_ ? parent_->bookmark_model() : bookmarks_.get();
  }
  // Open windows/tabs, saved continuously for restore after restart or
  // crash. Null for off-the-record profiles.
  SessionStore* session_store() { return session_store_.get(); }
  // Encrypts the on-disk cookie database with the desktop keyring (null
  // for private profiles, whose cookies never touch disk).
  CookieEncryptionProviderImpl* cookie_encryption() {
    return cookie_encryption_.get();
  }

 private:
  // Cancels downloads still waiting for Keep/Discard and deletes their
  // partial files (quitting counts as Discard).
  void DiscardUndecidedDangerousDownloads();
  // Creates this profile's KeyedServices (the extension system among them)
  // once its settings are loaded.
  void StartKeyedServices();

  base::FilePath path_;
  bool off_the_record_;
  raw_ptr<VelocityBrowserContext> parent_ = nullptr;  // private profiles only
  std::unique_ptr<PrefService> prefs_;  // first: others may read settings
  std::unique_ptr<history::HistoryService> history_;
  std::unique_ptr<bookmarks::BookmarkModel> bookmarks_;
  std::unique_ptr<VelocityDownloadManagerDelegate> download_delegate_;
  std::unique_ptr<DownloadHistoryStore> download_history_;
  std::unique_ptr<VelocityClientHints> client_hints_;
  std::unique_ptr<SessionStore> session_store_;
  std::unique_ptr<SitePermissions> site_permissions_;
  std::unique_ptr<VelocityNotificationService> notification_service_;
  std::unique_ptr<CookieEncryptionProviderImpl> cookie_encryption_;
  bool destroying_ = false;
  bool services_started_ = false;
  base::WeakPtrFactory<VelocityBrowserContext> weak_factory_{this};
};

}  // namespace velocity
#endif
