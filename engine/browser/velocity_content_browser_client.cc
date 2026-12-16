#include "velocity/browser/velocity_content_browser_client.h"

#include "net/http/http_util.h"
#include "components/history/content/browser/visited_link_navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/web_contents.h"
#include "velocity/browser/velocity_browser_context.h"
#include "components/embedder_support/user_agent_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_url_handler.h"
#include "base/command_line.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "net/base/net_errors.h"
#include "content/public/browser/certificate_request_result_type.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/css/preferred_color_scheme.mojom-shared.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/ad_frame_throttle.h"
#include "services/network/public/cpp/cookie_encryption_provider_impl.h"
#include "velocity/browser/certificate_transparency.h"
#include "velocity/browser/https_only_throttle.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/threat_protection.h"
#include "velocity/browser/fingerprinting.h"
#include "content/public/browser/devtools_manager_delegate.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/common/velocity_urls.h"
#include "velocity/browser/velocity_browser_main_parts.h"

namespace velocity {

std::unique_ptr<content::BrowserMainParts>
VelocityContentBrowserClient::CreateBrowserMainParts(bool) {
  return std::make_unique<VelocityBrowserMainParts>();
}

// Use Chromium's standard (reduced) UA so sites don't fingerprint/break us.
std::string VelocityContentBrowserClient::GetUserAgent() {
  return embedder_support::GetUserAgent();
}

// Same client hints as stock Chromium, minus the kernel build.
blink::UserAgentMetadata VelocityContentBrowserClient::GetUserAgentMetadata() {
  return ReduceUserAgentMetadata(embedder_support::GetUserAgentMetadata());
}

void VelocityContentBrowserClient::AppendExtraCommandLineSwitches(
    base::CommandLine* command_line,
    int child_process_id) {
  if (command_line->GetSwitchValueASCII("type") != "renderer") return;
  content::RenderProcessHost* host =
      content::RenderProcessHost::FromID(child_process_id);
  if (host) AppendFingerprintSwitches(command_line, host->GetBrowserContext());
}

std::string VelocityContentBrowserClient::GetAcceptLangs(
    content::BrowserContext*) {
  return "en-US,en";
}

void VelocityContentBrowserClient::BrowserURLHandlerCreated(
    content::BrowserURLHandler* handler) {
  handler->AddHandlerPair(
      [](GURL* url, content::BrowserContext*) {
        return VelocityToInternalURL(url);
      },
      [](GURL* url, content::BrowserContext*) {
        return InternalToVelocityURL(url);  // what the address bar shows
      });
}

void VelocityContentBrowserClient::OverrideWebPreferences(
    content::WebContents* web_contents,
    content::SiteInstance& main_frame_site,
    blink::web_pref::WebPreferences* web_prefs) {
  auto* context =
      static_cast<VelocityBrowserContext*>(web_contents->GetBrowserContext());
  const bool light =
      context->prefs()->GetString(prefs::kWebsiteAppearance) == "light";
  web_prefs->preferred_color_scheme =
      light ? blink::mojom::PreferredColorScheme::kLight
            : blink::mojom::PreferredColorScheme::kDark;
}

void VelocityContentBrowserClient::ConfigureNetworkContextParams(
    content::BrowserContext* context,
    bool in_memory,
    const base::FilePath& relative_partition_path,
    network::mojom::NetworkContextParams* network_context_params,
    cert_verifier::mojom::CertVerifierCreationParams*
        cert_verifier_creation_params) {
  ContentBrowserClient::ConfigureNetworkContextParams(
      context, in_memory, relative_partition_path, network_context_params,
      cert_verifier_creation_params);
  // Certificate Transparency, as in Chrome (certificate_transparency.h).
  network_context_params->enforce_chrome_ct_policy = true;
  // Request headers as Chrome sends them (content's defaults differ:
  // "en-us,en" and no zstd), so VELOCITY doesn't stand out to sites.
  network_context_params->accept_language =
      net::HttpUtil::GenerateAcceptLanguageHeader(GetAcceptLangs(context));
  network_context_params->enable_zstd = true;
  // Regular profiles keep cookies (encrypted with the desktop keyring), the
  // HTTP cache and network state on disk, like Chrome; private ones keep
  // everything in memory. (Without file paths the network service keeps
  // cookies in memory only: everyone was signed out at every restart.)
  auto* velocity_context = static_cast<VelocityBrowserContext*>(context);
  if (!in_memory && !context->IsOffTheRecord()) {
    const base::FilePath path =
        context->GetPath().Append(relative_partition_path);
    auto& files = network_context_params->file_paths;
    files = network::mojom::NetworkContextFilePaths::New();
    files->data_directory = path.Append(FILE_PATH_LITERAL("Network"));
    files->unsandboxed_data_path = path;
    files->trigger_migration = false;
    files->cookie_database_name = base::FilePath(FILE_PATH_LITERAL("Cookies"));
    files->http_server_properties_file_name =
        base::FilePath(FILE_PATH_LITERAL("Network Persistent State"));
    files->transport_security_persister_file_name =
        base::FilePath(FILE_PATH_LITERAL("TransportSecurity"));
    files->trust_token_database_name =
        base::FilePath(FILE_PATH_LITERAL("Trust Tokens"));
    files->reporting_and_nel_store_database_name =
        base::FilePath(FILE_PATH_LITERAL("Reporting and NEL"));
    files->http_cache_directory = path.Append(FILE_PATH_LITERAL("Cache"));
    if (CookieEncryptionProviderImpl* crypt =
            velocity_context->cookie_encryption()) {
      network_context_params->enable_encrypted_cookies = true;
      network_context_params->cookie_encryption_provider =
          crypt->BindNewRemote();
    }
  }
  network_context_params->cookie_manager_params =
      network::mojom::CookieManagerParams::New();
  // Settings may still be loading for a profile opened at runtime: block
  // until they say otherwise (the live toggle applies the real value).
  PrefService* prefs =
      static_cast<VelocityBrowserContext*>(context)->prefs();
  network_context_params->cookie_manager_params->block_third_party_cookies =
      !prefs ||
      prefs->GetInitializationStatus() ==
          PrefService::INITIALIZATION_STATUS_WAITING ||
      prefs->GetBoolean(prefs::kBlockThirdPartyCookies);
}

void VelocityContentBrowserClient::OnNetworkServiceCreated(
    network::mojom::NetworkService* network_service) {
  ConfigureCertificateTransparency(network_service);
}

void VelocityContentBrowserClient::AllowCertificateError(
    content::WebContents* web_contents,
    int cert_error,
    const net::SSLInfo& ssl_info,
    const GURL& request_url,
    bool is_primary_main_frame_request,
    bool strict_enforcement,
    base::OnceCallback<void(content::CertificateRequestResultType)> callback) {
  SecurityLog::Record(web_contents->GetBrowserContext(),
                      SecurityEvent::kCertificateError, request_url,
                      net::ErrorToShortString(cert_error));
  std::move(callback).Run(content::CERTIFICATE_REQUEST_RESULT_TYPE_DENY);
}

void VelocityContentBrowserClient::CreateThrottlesForNavigation(
    content::NavigationThrottleRegistry& registry) {
  // Dangerous sites first: a phishing page gets the warning even over http.
  DangerousSiteThrottle::MaybeAdd(registry);
  HttpsOnlyThrottle::MaybeAdd(registry);
  AdFrameThrottle::MaybeAdd(registry);
  // Hands the page its origin's visited-link salt (regular profiles only:
  // private windows keep no history, so nothing shows as visited).
  auto* context = static_cast<VelocityBrowserContext*>(
      registry.GetNavigationHandle().GetWebContents()->GetBrowserContext());
  if (!context->IsOffTheRecord() && context->history_service()) {
    registry.AddThrottle(std::make_unique<VisitedLinkNavigationThrottle>(
        registry, context->history_service()));
  }
}

#if defined(VELOCITY_TEST_AUTOMATION)
std::unique_ptr<content::DevToolsManagerDelegate>
VelocityContentBrowserClient::CreateDevToolsManagerDelegate() {
  // Defaults only: lets scripts/e2e attach to existing tabs; it can't open
  // windows or tabs (no CreateNewTarget).
  return std::make_unique<content::DevToolsManagerDelegate>();
}
#endif

}  // namespace velocity
