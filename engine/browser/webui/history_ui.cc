#include "velocity/browser/webui/history_ui.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "url/gurl.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/webui/history_resources.h"

namespace velocity {

namespace {

constexpr int kPageSize = 150;

// Handles chrome.send() from the history page. Every message carries a
// callback id first; arguments are type-checked and malformed calls ignored.
class HistoryHandler : public content::WebUIMessageHandler {
 public:
  HistoryHandler() = default;
  ~HistoryHandler() override = default;

  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "query", base::BindRepeating(&HistoryHandler::HandleQuery,
                                     base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "remove", base::BindRepeating(&HistoryHandler::HandleRemove,
                                      base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "clearAll", base::BindRepeating(&HistoryHandler::HandleClearAll,
                                        base::Unretained(this)));
  }

  void OnJavascriptDisallowed() override {
    tracker_.TryCancelAll();
    weak_factory_.InvalidateWeakPtrs();
  }

 private:
  history::HistoryService* service() {
    return static_cast<VelocityBrowserContext*>(
               web_ui()->GetWebContents()->GetBrowserContext())
        ->history_service();
  }

  // args: [callbackId: string, text: string, beforeMs: number (0 = now)]
  void HandleQuery(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[1].is_string() ||
        !(args[2].is_double() || args[2].is_int())) {
      return;
    }
    AllowJavascript();
    std::string callback_id = args[0].GetString();
    history::HistoryService* svc = service();
    if (!svc) {
      ResolveJavascriptCallback(base::Value(callback_id),
                                base::Value(base::ListValue()));
      return;
    }
    history::QueryOptions options;
    options.max_count = kPageSize;
    double before_ms = args[2].GetDouble();
    if (before_ms > 0)
      options.end_time = base::Time::FromMillisecondsSinceUnixEpoch(before_ms);
    svc->QueryHistory(
        base::UTF8ToUTF16(args[1].GetString()), options,
        base::BindOnce(&HistoryHandler::OnQueryDone,
                       weak_factory_.GetWeakPtr(), callback_id),
        &tracker_);
  }

  void OnQueryDone(const std::string& callback_id,
                   history::QueryResults results) {
    base::ListValue list;
    for (const history::URLResult& r : results) {
      base::DictValue entry;
      entry.Set("url", r.url().spec());
      entry.Set("title", r.title());
      entry.Set("time", r.visit_time().InMillisecondsFSinceUnixEpoch());
      list.Append(std::move(entry));
    }
    ResolveJavascriptCallback(base::Value(callback_id),
                              base::Value(std::move(list)));
  }

  // args: [callbackId: string, url: string]
  void HandleRemove(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    GURL url(args[1].GetString());
    if (history::HistoryService* svc = service(); svc && url.is_valid())
      svc->DeleteURLs({url});
    // Backend runs tasks in order, so a later query sees the deletion.
    ResolveJavascriptCallback(args[0], base::Value(true));
  }

  // args: [callbackId: string]
  void HandleClearAll(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    history::HistoryService* svc = service();
    if (!svc) {
      ResolveJavascriptCallback(args[0], base::Value(true));
      return;
    }
    svc->ExpireHistoryBetween(
        /*restrict_urls=*/{}, /*restrict_app_id=*/std::nullopt, base::Time(),
        base::Time(), /*user_initiated=*/true,
        base::BindOnce(
            [](base::WeakPtr<HistoryHandler> h, std::string id) {
              if (h) h->ResolveJavascriptCallback(base::Value(id),
                                                  base::Value(true));
            },
            weak_factory_.GetWeakPtr(), args[0].GetString()),
        &tracker_);
  }

  base::CancelableTaskTracker tracker_;
  base::WeakPtrFactory<HistoryHandler> weak_factory_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kHistoryHtml;
  if (path == "history.js") return kHistoryJs;
  if (path == "history.css") return kHistoryCss;
  return {};
}

}  // namespace

HistoryUI::HistoryUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kHistoryHost);
  source->SetRequestFilter(
      base::BindRepeating(
          [](const std::string& path) { return !ResourceForPath(path).empty(); }),
      base::BindRepeating([](const std::string& path,
                             content::WebUIDataSource::GotDataCallback done) {
        std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
            std::string(ResourceForPath(path))));
      }));
  // Tighter than the WebUI default: only our own script, no network access,
  // never framed by anything.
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

  web_ui->AddMessageHandler(std::make_unique<HistoryHandler>());
}

HistoryUI::~HistoryUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(HistoryUI)

HistoryUIConfig::HistoryUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kHistoryHost) {}

}  // namespace velocity
