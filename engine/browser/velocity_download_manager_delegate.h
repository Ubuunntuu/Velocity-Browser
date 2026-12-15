#ifndef VELOCITY_BROWSER_VELOCITY_DOWNLOAD_MANAGER_DELEGATE_H_
#define VELOCITY_BROWSER_VELOCITY_DOWNLOAD_MANAGER_DELEGATE_H_

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/download_manager_delegate.h"

namespace content { class BrowserContext; }

namespace velocity {

// File types that can run code on a Linux desktop (scripts, launchers,
// packages, binaries). Downloads of these wait for the user to click "Keep"
// and are never opened by VELOCITY.
bool IsDangerousDownloadType(const base::FilePath& path);

// Final guard on a generated file name: no hidden (dot) files, no path
// separators, never empty.
base::FilePath SafeDownloadFileName(const base::FilePath& generated);

// Saves every download into ~/Downloads under a sanitized, unique name (never
// overwrites). All file-system work runs on a background thread.
class VelocityDownloadManagerDelegate : public content::DownloadManagerDelegate {
 public:
  explicit VelocityDownloadManagerDelegate(content::BrowserContext* context);
  ~VelocityDownloadManagerDelegate() override;

  // content::DownloadManagerDelegate
  void Shutdown() override;
  void GetNextId(content::DownloadIdCallback callback) override;
  bool DetermineDownloadTarget(
      download::DownloadItem* item,
      download::DownloadTargetCallback* callback) override;
  bool ShouldOpenDownload(
      download::DownloadItem* item,
      content::DownloadOpenDelayedCallback callback) override;
  void OpenDownload(download::DownloadItem* item) override;
  void ShowDownloadInShell(download::DownloadItem* item) override;

  static base::FilePath DownloadsDirectory();

 private:
  void OnTargetPathChosen(uint32_t download_id,
                          bool dangerous_url,
                          const GURL& url,
                          download::DownloadTargetCallback callback,
                          const base::FilePath& target);

  raw_ptr<content::BrowserContext> context_;
  uint32_t next_id_ = 1;  // kInvalidId is 0
  base::WeakPtrFactory<VelocityDownloadManagerDelegate> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_VELOCITY_DOWNLOAD_MANAGER_DELEGATE_H_
