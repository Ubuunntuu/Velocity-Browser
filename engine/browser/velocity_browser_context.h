#ifndef VELOCITY_BROWSER_VELOCITY_BROWSER_CONTEXT_H_
#define VELOCITY_BROWSER_VELOCITY_BROWSER_CONTEXT_H_

#include <memory>
#include "base/files/file_path.h"
#include "content/public/browser/browser_context.h"

namespace history { class HistoryService; }

namespace velocity {

// One profile. off_the_record=true gives a private profile whose storage is
// in-memory only and isolated from the regular profile.
class VelocityBrowserContext : public content::BrowserContext {
 public:
  VelocityBrowserContext(const base::FilePath& path, bool off_the_record);
  ~VelocityBrowserContext() override;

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

 private:
  base::FilePath path_;
  bool off_the_record_;
  std::unique_ptr<history::HistoryService> history_;
};

}  // namespace velocity
#endif
