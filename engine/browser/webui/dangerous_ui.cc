#include "velocity/browser/webui/dangerous_ui.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/values.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "net/base/url_util.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "url/url_constants.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/threat_protection.h"
#include "velocity/browser/webui/dangerous_resources.h"

namespace velocity {

namespace {

class DangerousHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "info", base::BindRepeating(&DangerousHandler::HandleInfo,
                                    base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "proceed", base::BindRepeating(&DangerousHandler::HandleProceed,
                                       base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "back", base::BindRepeating(&DangerousHandler::HandleBack,
                                    base::Unretained(this)));
  }

 private:
  // The blocked URL, if this page is the warning the browser showed for
  // it in this tab. The query string alone is never trusted: someone could
  // link to this page with any URL to get a site pre-approved.
  GURL BlockedURL() {
    content::WebContents* wc = web_ui()->GetWebContents();
    std::string value;
    if (!net::GetValueForKeyInQuery(wc->GetLastCommittedURL(), "url",
                                    &value)) {
      return GURL();
    }
    const GURL url(value);
    if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() ||
        url != PendingDangerousURL(wc)) {
      return GURL();
    }
    return url;
  }

  // args: [callbackId] -> {url, host, kind, canProceed}
  void HandleInfo(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    content::WebContents* wc = web_ui()->GetWebContents();
    std::string kind, shown;
    net::GetValueForKeyInQuery(wc->GetLastCommittedURL(), "kind", &kind);
    net::GetValueForKeyInQuery(wc->GetLastCommittedURL(), "url", &shown);
    if (kind != "phishing" && kind != "malware" && kind != "scam")
      kind = "phishing";
    const GURL shown_url(shown);
    const GURL blocked = BlockedURL();
    base::DictValue d;
    d.Set("url", shown_url.is_valid() ? shown_url.spec() : std::string());
    d.Set("host", shown_url.is_valid() ? shown_url.host() : std::string());
    d.Set("kind", kind);
    d.Set("canProceed", blocked.is_valid());
    ResolveJavascriptCallback(args[0], base::Value(std::move(d)));
  }

  void HandleProceed(const base::ListValue& args) {
    const GURL url = BlockedURL();
    if (!url.is_valid()) return;
    content::WebContents* wc = web_ui()->GetWebContents();
    AllowDangerousSiteForSession(wc->GetBrowserContext(), url);
    SecurityLog::Record(wc->GetBrowserContext(),
                        SecurityEvent::kDangerousSiteBypassed, url);
    content::NavigationController::LoadURLParams params(url);
    params.should_replace_current_entry = true;  // Back skips the warning
    wc->GetController().LoadURLWithParams(params);
  }

  void HandleBack(const base::ListValue& args) {
    content::NavigationController& c =
        web_ui()->GetWebContents()->GetController();
    if (c.CanGoBack()) {
      c.GoBack();
    } else {
      content::NavigationController::LoadURLParams params(
          GURL("chrome://newtab/"));
      params.should_replace_current_entry = true;
      c.LoadURLWithParams(params);
    }
  }
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kDangerousHtml;
  if (path == "dangerous.js") return kDangerousJs;
  if (path == "dangerous.css") return kDangerousCss;
  return {};
}

}  // namespace

DangerousUI::DangerousUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kDangerousHost);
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
  web_ui->AddMessageHandler(std::make_unique<DangerousHandler>());
}

DangerousUI::~DangerousUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(DangerousUI)

DangerousUIConfig::DangerousUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kDangerousHost) {}

}  // namespace velocity
