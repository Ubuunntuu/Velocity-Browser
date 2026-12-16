#include "velocity/browser/webui/security_ui.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/values.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/site_isolation_policy.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/browser/zygote_host/zygote_host_linux.h"
#include "content/public/common/url_constants.h"
#include "sandbox/policy/linux/sandbox_linux.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/certificate_transparency.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/secure_dns.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/threat_protection.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/webui/security_resources.h"

namespace velocity {

namespace {

class SecurityHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "get", base::BindRepeating(&SecurityHandler::HandleGet,
                                   base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "clearEvents", base::BindRepeating(&SecurityHandler::HandleClear,
                                           base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "openSettings", base::BindRepeating(&SecurityHandler::HandleSettings,
                                            base::Unretained(this)));
  }

 private:
  VelocityBrowserContext* context() {
    return static_cast<VelocityBrowserContext*>(
        web_ui()->GetWebContents()->GetBrowserContext());
  }

  // args: [callbackId] -> {status, events}
  void HandleGet(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    base::DictValue d;

    using sandbox::policy::SandboxLinux;
    const int sandbox = content::ZygoteHost::GetInstance()
                            ? content::ZygoteHost::GetInstance()
                                  ->GetRendererSandboxStatus()
                            : 0;
    base::DictValue sb;
    sb.Set("seccomp", (sandbox & SandboxLinux::kSeccompBPF) != 0);
    sb.Set("pidns", (sandbox & SandboxLinux::kPIDNS) != 0);
    sb.Set("netns", (sandbox & SandboxLinux::kNetNS) != 0);
    sb.Set("userns", (sandbox & SandboxLinux::kUserNS) != 0);
    sb.Set("suid", (sandbox & SandboxLinux::kSUID) != 0);
    d.Set("sandbox", std::move(sb));
    d.Set("siteIsolation",
          content::SiteIsolationPolicy::UseDedicatedProcessesForAllSites());

    PrefService* p = context()->prefs();
    d.Set("httpsOnly", p->GetBoolean(prefs::kHttpsOnly));
    d.Set("dangerousSites", p->GetBoolean(prefs::kWarnDangerousSites));
    d.Set("thirdPartyCookies", p->GetBoolean(prefs::kBlockThirdPartyCookies));
    d.Set("trackers", p->GetBoolean(prefs::kBlockTrackers));
    d.Set("ads", p->GetBoolean(prefs::kBlockAds));
    d.Set("fingerprinting", p->GetBoolean(prefs::kRandomizeFingerprints));
    d.Set("private", context()->IsOffTheRecord());
    if (ProfileManager* pm = ProfileManager::Get()) {
      d.Set("dnsMode", pm->local_state()->GetString(kDnsModePref));
      d.Set("dnsProvider", pm->local_state()->GetString(kDnsProviderPref));
    }
    if (ThreatProtection* t = ThreatProtection::Get())
      d.Set("threatRules", static_cast<double>(t->rule_count()));
    if (TrackerBlocker* b = TrackerBlocker::Get()) {
      d.Set("trackerRules", static_cast<double>(b->rule_count()));
      d.Set("adRules", static_cast<double>(b->ad_rule_count()));
    }
    d.Set("ctEnforced", IsCtEnforced());
    d.Set("ctListDate", CtLogListDate().InMillisecondsFSinceUnixEpoch());
    d.Set("ctListUpdated", IsCtLogListUpdated());
    d.Set("events", SecurityLog::For(context())->ToList());
    ResolveJavascriptCallback(args[0], base::Value(std::move(d)));
  }

  void HandleClear(const base::ListValue& args) {
    SecurityLog::For(context())->Clear();
  }

  void HandleSettings(const base::ListValue& args) {
    web_ui()->GetWebContents()->GetController().LoadURLWithParams(
        content::NavigationController::LoadURLParams(
            GURL("chrome://settings/#privacy")));
  }
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kSecurityHtml;
  if (path == "security.js") return kSecurityJs;
  if (path == "security.css") return kSecurityCss;
  return {};
}

}  // namespace

SecurityUI::SecurityUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kSecurityHost);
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
  web_ui->AddMessageHandler(std::make_unique<SecurityHandler>());
}

SecurityUI::~SecurityUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(SecurityUI)

SecurityUIConfig::SecurityUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kSecurityHost) {}

}  // namespace velocity
