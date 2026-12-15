#include "velocity/browser/webui/not_secure_ui.h"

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
#include "url/origin.h"
#include "url/url_constants.h"
#include "velocity/browser/https_only_throttle.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/webui/not_secure_resources.h"

namespace velocity {

namespace {

class NotSecureHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "info", base::BindRepeating(&NotSecureHandler::HandleInfo,
                                    base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "proceed", base::BindRepeating(&NotSecureHandler::HandleProceed,
                                       base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "back", base::BindRepeating(&NotSecureHandler::HandleBack,
                                    base::Unretained(this)));
  }

 private:
  // The blocked page comes from this page's own URL (set by the browser),
  // never from the page script, and must be plain http.
  GURL BlockedURL() {
    std::string value;
    if (!net::GetValueForKeyInQuery(
            web_ui()->GetWebContents()->GetLastCommittedURL(), "url",
            &value)) {
      return GURL();
    }
    GURL url(value);
    return url.is_valid() && url.SchemeIs(url::kHttpScheme) ? url : GURL();
  }

  // args: [callbackId] -> {url, host, reason}
  void HandleInfo(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    std::string reason;
    net::GetValueForKeyInQuery(
        web_ui()->GetWebContents()->GetLastCommittedURL(), "reason", &reason);
    const GURL url = BlockedURL();
    base::DictValue d;
    d.Set("url", url.is_valid() ? url.spec() : std::string());
    d.Set("host", url.is_valid() ? url.host() : std::string());
    d.Set("reason", reason);
    ResolveJavascriptCallback(args[0], base::Value(std::move(d)));
  }

  void HandleProceed(const base::ListValue& args) {
    const GURL url = BlockedURL();
    if (!url.is_valid()) return;
    content::WebContents* wc = web_ui()->GetWebContents();
    AllowHttpForSession(wc->GetBrowserContext(), url);
    SecurityLog::Record(wc->GetBrowserContext(), SecurityEvent::kHttpsBypassed,
                        url);
    // Replace the warning in history so Back skips it.
    content::NavigationController::LoadURLParams params(url);
    params.should_replace_current_entry = true;
    wc->GetController().LoadURLWithParams(params);
  }

  void HandleBack(const base::ListValue& args) {
    content::NavigationController& c =
        web_ui()->GetWebContents()->GetController();
    if (c.CanGoBack()) {
      c.GoBack();
    } else {
      const GURL blank(url::kAboutBlankURL);
      content::NavigationController::LoadURLParams params(blank);
      params.should_replace_current_entry = true;
      c.LoadURLWithParams(params);
    }
  }
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kNotSecureHtml;
  if (path == "not_secure.js") return kNotSecureJs;
  if (path == "not_secure.css") return kNotSecureCss;
  return {};
}

}  // namespace

NotSecureUI::NotSecureUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kNotSecureHost);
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
  web_ui->AddMessageHandler(std::make_unique<NotSecureHandler>());
}

NotSecureUI::~NotSecureUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(NotSecureUI)

NotSecureUIConfig::NotSecureUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kNotSecureHost) {}

}  // namespace velocity
