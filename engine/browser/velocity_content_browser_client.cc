#include "velocity/browser/velocity_content_browser_client.h"

#include "components/embedder_support/user_agent_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_url_handler.h"
#include "base/command_line.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/css/preferred_color_scheme.mojom-shared.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/https_only_throttle.h"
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

void VelocityContentBrowserClient::CreateThrottlesForNavigation(
    content::NavigationThrottleRegistry& registry) {
  HttpsOnlyThrottle::MaybeAdd(registry);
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
