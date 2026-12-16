#include "velocity/browser/webui/downloads_ui.h"
#include "components/history/core/browser/history_service.h"
#include "velocity/browser/velocity_browser_context.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/values.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/velocity_download_manager_delegate.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/webui/downloads_resources.h"

namespace velocity {

namespace {

using download::DownloadItem;

std::string StateName(const DownloadItem& item) {
  if (item.IsDangerous() && item.GetState() == DownloadItem::IN_PROGRESS)
    return "dangerous";  // waiting for Keep/Discard
  switch (item.GetState()) {
    case DownloadItem::IN_PROGRESS:
      return item.IsPaused() ? "paused" : "in_progress";
    case DownloadItem::COMPLETE:
      return "complete";
    case DownloadItem::CANCELLED:
      return "cancelled";
    case DownloadItem::INTERRUPTED:
      return "interrupted";
    default:
      return "unknown";
  }
}

class DownloadsHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "list", base::BindRepeating(&DownloadsHandler::HandleList,
                                    base::Unretained(this)));
    for (const char* action : {"pause", "resume", "cancel", "keep", "discard",
                               "open", "show", "remove"}) {
      web_ui()->RegisterMessageCallback(
          action, base::BindRepeating(&DownloadsHandler::HandleAction,
                                      base::Unretained(this),
                                      std::string(action)));
    }
  }

 private:
  content::DownloadManager* manager() {
    auto* context = static_cast<VelocityBrowserContext*>(
        web_ui()->GetWebContents()->GetBrowserContext());
    context->EnsureDownloadHistory();  // the saved list (no-op once loaded)
    return context->GetDownloadManager();
  }

  // Lookup by GUID only among this profile's downloads.
  DownloadItem* ItemFromArg(const base::Value& arg) {
    if (!arg.is_string()) return nullptr;
    content::DownloadManager::DownloadVector all;
    manager()->GetAllDownloads(&all);
    for (DownloadItem* item : all) {
      if (item->GetGuid() == arg.GetString()) return item;
    }
    return nullptr;
  }

  // args: [callbackId] -> [{guid,name,url,state,received,total,speed,...}]
  void HandleList(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    content::DownloadManager::DownloadVector all;
    manager()->GetAllDownloads(&all);
    std::sort(all.begin(), all.end(), [](DownloadItem* a, DownloadItem* b) {
      return a->GetStartTime() > b->GetStartTime();  // newest first
    });
    base::ListValue list;
    for (DownloadItem* item : all) {
      if (item->IsTemporary() || item->IsTransient()) continue;
      base::DictValue d;
      d.Set("guid", item->GetGuid());
      d.Set("name", item->GetFileNameToReportUser().value());
      d.Set("url", item->GetURL().spec());
      d.Set("state", StateName(*item));
      d.Set("danger", item->GetDangerType() ==
                              download::DOWNLOAD_DANGER_TYPE_DANGEROUS_URL
                          ? "url"
                          : "file");
      // Byte counts as doubles: JS numbers are exact up to 2^53.
      d.Set("received", static_cast<double>(item->GetReceivedBytes()));
      d.Set("total", static_cast<double>(item->GetTotalBytes()));
      d.Set("speed", static_cast<double>(item->CurrentSpeed()));
      d.Set("canResume", item->CanResume());
      d.Set("canOpen", item->GetState() == DownloadItem::COMPLETE &&
                           !IsDangerousDownloadType(item->GetTargetFilePath()));
      list.Append(std::move(d));
    }
    ResolveJavascriptCallback(args[0], base::Value(std::move(list)));
  }

  // args: [callbackId, guid]
  void HandleAction(const std::string& action, const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string()) return;
    AllowJavascript();
    DownloadItem* item = ItemFromArg(args[1]);
    if (item) {
      const bool in_progress = item->GetState() == DownloadItem::IN_PROGRESS;
      if (action == "pause" && in_progress) {
        item->Pause();
      } else if (action == "resume" && item->CanResume()) {
        item->Resume(/*user_resume=*/true);
      } else if (action == "cancel" && in_progress) {
        item->Cancel(/*user_cancel=*/true);
      } else if (action == "keep" && item->IsDangerous() && in_progress) {
        SecurityLog::Record(web_ui()->GetWebContents()->GetBrowserContext(),
                            SecurityEvent::kDownloadKept, item->GetURL());
        item->ValidateDangerousDownload();
      } else if (action == "discard" && item->IsDangerous()) {
        item->Remove();  // cancels and deletes the partial file
      } else if (action == "open") {
        item->OpenDownload();  // delegate refuses unfinished/dangerous files
      } else if (action == "show" &&
                 item->GetState() == DownloadItem::COMPLETE) {
        item->ShowDownloadInShell();
      } else if (action == "remove" && !in_progress) {
        item->Remove();  // removes from the list; a finished file stays
      }
    }
    ResolveJavascriptCallback(args[0], base::Value(item != nullptr));
  }
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kDownloadsHtml;
  if (path == "downloads.js") return kDownloadsJs;
  if (path == "downloads.css") return kDownloadsCss;
  return {};
}

}  // namespace

DownloadsUI::DownloadsUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kDownloadsHost);
  source->SetRequestFilter(
      base::BindRepeating(
          [](const std::string& path) { return !ResourceForPath(path).empty(); }),
      base::BindRepeating([](const std::string& path,
                             content::WebUIDataSource::GotDataCallback done) {
        std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
            std::string(ResourceForPath(path))));
      }));
  using network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ScriptSrc,
                                        "script-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::StyleSrc,
                                        "style-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ImgSrc,
                                        "img-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ConnectSrc,
                                        "connect-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::FrameAncestors,
                                        "frame-ancestors 'none';");
  web_ui->AddMessageHandler(std::make_unique<DownloadsHandler>());
}

DownloadsUI::~DownloadsUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(DownloadsUI)

DownloadsUIConfig::DownloadsUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kDownloadsHost) {}

}  // namespace velocity
