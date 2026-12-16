#include "velocity/browser/velocity_download_manager_delegate.h"
#include "components/history/core/browser/history_service.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/download_limiter.h"

#include <string>
#include <string_view>

#include "base/base_paths.h"
#include "base/containers/fixed_flat_set.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "components/download/public/common/download_item.h"
#include "components/download/public/common/download_target_info.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/download_manager.h"
#include "net/base/filename_util.h"

#include "velocity/browser/security_log.h"
#include "velocity/browser/threat_protection.h"
namespace velocity {

namespace {

constexpr auto kDangerousExtensions = base::MakeFixedFlatSet<std::string_view>({
    // Scripts and launchers that a desktop or shell may execute.
    "sh", "bash", "zsh", "csh", "ksh", "fish", "command", "desktop", "run",
    "bin", "appimage", "py", "pyc", "pl", "rb", "jar", "elf", "out", "so",
    // Packages that install software.
    "deb", "rpm", "flatpak", "flatpakref", "snap", "apk",
    // Windows executables (run under Wine/Proton).
    "exe", "msi", "bat", "cmd", "com", "scr", "ps1", "vbs", "lnk",
});

struct TargetRequest {
  GURL url;
  std::string content_disposition;
  std::string suggested_name;
  std::string mime_type;
  base::FilePath directory;
};

// Runs on a MayBlock thread-pool sequence: name generation + uniqueness check.
base::FilePath ChooseTargetPath(const TargetRequest& request) {
  base::FilePath name = SafeDownloadFileName(net::GenerateFileName(
      request.url, request.content_disposition, /*referrer_charset=*/"",
      request.suggested_name, request.mime_type, "download"));
  if (!base::CreateDirectory(request.directory)) return base::FilePath();
  // Never overwrite: "file (1).zip", "file (2).zip", ...
  return base::GetUniquePath(request.directory.Append(name));
}

// Hands a file or folder to the desktop (default app / file manager). Runs
// off the UI thread: fork+exec can block. The path is passed as one argv
// entry (no shell), and is always absolute, so it cannot be read as an option.
void RunXdgOpen(const base::FilePath& path) {
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](const base::FilePath& p) {
            if (!p.IsAbsolute()) return;
            base::LaunchProcess({"xdg-open", p.value()}, base::LaunchOptions());
          },
          path));
}

}  // namespace

bool IsDangerousDownloadType(const base::FilePath& path) {
  std::string ext = base::ToLowerASCII(path.FinalExtension());
  if (!ext.empty() && ext[0] == '.') ext.erase(0, 1);
  return kDangerousExtensions.contains(ext);
}

base::FilePath SafeDownloadFileName(const base::FilePath& generated) {
  std::string name = generated.BaseName().value();
  // Strip leading dots/spaces: no hidden files, no "." or "..".
  size_t start = name.find_first_not_of(". ");
  name = start == std::string::npos ? std::string() : name.substr(start);
  if (name.empty()) name = "download";
  return base::FilePath(name);
}

VelocityDownloadManagerDelegate::VelocityDownloadManagerDelegate(
    content::BrowserContext* context)
    : context_(context) {}

VelocityDownloadManagerDelegate::~VelocityDownloadManagerDelegate() = default;

// static
base::FilePath VelocityDownloadManagerDelegate::DownloadsDirectory() {
  base::FilePath home;
  base::PathService::Get(base::DIR_HOME, &home);
  return home.Append("Downloads");
}

void VelocityDownloadManagerDelegate::Shutdown() {
  weak_factory_.InvalidateWeakPtrs();
}

void VelocityDownloadManagerDelegate::GetNextId(
    content::DownloadIdCallback callback) {
  // With a saved list, ids continue after the saved ones (the manager asks
  // once, then counts on its own).
  if (history::HistoryService* history = History()) {
    history->GetNextDownloadId(std::move(callback));
    return;
  }
  std::move(callback).Run(next_id_++);
}

void VelocityDownloadManagerDelegate::CheckDownloadAllowed(
    const content::WebContents::Getter& web_contents_getter,
    const GURL& url,
    const std::string& request_method,
    std::optional<url::Origin> request_initiator,
    bool from_download_cross_origin_redirect,
    bool content_initiated,
    const std::string& mime_type,
    std::optional<ui::PageTransition> page_transition,
    content::CheckDownloadAllowedCallback check_download_allowed_cb) {
  content::WebContents* contents =
      web_contents_getter ? web_contents_getter.Run() : nullptr;
  DownloadLimiter* limiter =
      contents ? DownloadLimiter::FromWebContents(contents) : nullptr;
  // Typed into the address bar / opened from the browser's own UI.
  const bool by_user =
      !content_initiated ||
      (page_transition &&
       ui::PageTransitionCoreTypeIs(*page_transition, ui::PAGE_TRANSITION_TYPED));
  if (by_user || !limiter) {
    std::move(check_download_allowed_cb).Run(true);
    return;
  }
  limiter->CanDownload(std::move(check_download_allowed_cb));
}

bool VelocityDownloadManagerDelegate::SupportsHistoryLoading() {
  return History() != nullptr;
}

history::HistoryService* VelocityDownloadManagerDelegate::History() {
  auto* context = static_cast<VelocityBrowserContext*>(context_.get());
  return context->IsOffTheRecord() ? nullptr : context->history_service();
}

bool VelocityDownloadManagerDelegate::DetermineDownloadTarget(
    download::DownloadItem* item,
    download::DownloadTargetCallback* callback) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!item->GetForcedFilePath().empty()) {  // e.g. save-page; path is ours
    download::DownloadTargetInfo info;
    info.target_path = item->GetForcedFilePath();
    info.intermediate_path = item->GetForcedFilePath();
    std::move(*callback).Run(std::move(info));
    return true;
  }
  // Any address on the way (redirects included) on a malware/scam list.
  bool dangerous_url = false;
  if (ThreatProtection* threats = ThreatProtection::Get();
      threats && ThreatProtection::EnabledFor(context_)) {
    for (const GURL& url : item->GetUrlChain()) {
      if (threats->Check(url)) dangerous_url = true;
    }
  }
  TargetRequest request{item->GetURL(), item->GetContentDisposition(),
                        item->GetSuggestedFilename(), item->GetMimeType(),
                        DownloadsDirectory()};
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&ChooseTargetPath, std::move(request)),
      base::BindOnce(&VelocityDownloadManagerDelegate::OnTargetPathChosen,
                     weak_factory_.GetWeakPtr(), item->GetId(), dangerous_url,
                     item->GetURL(),
                     std::move(*callback)));
  return true;
}

void VelocityDownloadManagerDelegate::OnTargetPathChosen(
    uint32_t download_id,
    bool dangerous_url,
    const GURL& url,
    download::DownloadTargetCallback callback,
    const base::FilePath& target) {
  download::DownloadTargetInfo info;  // empty target_path = cancel
  if (!target.empty()) {
    info.target_path = target;
    // Bytes land in "<name>.crdownload" and are renamed only when complete
    // (and, for dangerous types, only after the user clicks Keep).
    info.intermediate_path = target.AddExtension(FILE_PATH_LITERAL("crdownload"));
    if (dangerous_url) {
      // Waits for Keep/Discard like a dangerous file type, whatever its type.
      info.danger_type = download::DOWNLOAD_DANGER_TYPE_DANGEROUS_URL;
    } else if (IsDangerousDownloadType(target)) {
      info.danger_type = download::DOWNLOAD_DANGER_TYPE_DANGEROUS_FILE;
    }
    if (info.danger_type != download::DOWNLOAD_DANGER_TYPE_NOT_DANGEROUS) {
      SecurityLog::Record(context_, SecurityEvent::kDownloadHeld, url,
                          dangerous_url ? "dangerous address" : "file type");
    }
  }
  std::move(callback).Run(std::move(info));
}

bool VelocityDownloadManagerDelegate::ShouldOpenDownload(
    download::DownloadItem* item,
    content::DownloadOpenDelayedCallback callback) {
  return true;  // no scanners to wait for
}

void VelocityDownloadManagerDelegate::OpenDownload(
    download::DownloadItem* item) {
  // Only finished, non-executable files; xdg-open picks the user's default
  // app for the type.
  if (item->GetState() != download::DownloadItem::COMPLETE ||
      IsDangerousDownloadType(item->GetTargetFilePath())) {
    return;
  }
  RunXdgOpen(item->GetTargetFilePath());
}

void VelocityDownloadManagerDelegate::ShowDownloadInShell(
    download::DownloadItem* item) {
  RunXdgOpen(item->GetTargetFilePath().DirName());
}

}  // namespace velocity
