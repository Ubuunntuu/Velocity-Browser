#ifndef VELOCITY_BROWSER_VELOCITY_DOWNLOAD_MANAGER_DELEGATE_H_
#define VELOCITY_BROWSER_VELOCITY_DOWNLOAD_MANAGER_DELEGATE_H_

#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/download_manager_delegate.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"
#include "url/origin.h"

namespace content { class BrowserContext; }
namespace history { class HistoryService; }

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
  bool SupportsHistoryLoading() override;
  // Pages may start one download on their own; more need a click or your
  // OK (download_limiter.h). Downloads you start yourself aren't limited.
  void CheckDownloadAllowed(
      const content::WebContents::Getter& web_contents_getter,
      const GURL& url,
      const std::string& request_method,
      std::optional<url::Origin> request_initiator,
      bool from_download_cross_origin_redirect,
      bool content_initiated,
      const std::string& mime_type,
      std::optional<ui::PageTransition> page_transition,
      content::CheckDownloadAllowedCallback check_download_allowed_cb) override;

  static base::FilePath DownloadsDirectory();

 private:
  // The profile's history service (holds the saved download list); null
  // for private profiles.
  history::HistoryService* History();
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
