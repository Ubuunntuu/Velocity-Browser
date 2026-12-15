#ifndef VELOCITY_BROWSER_VELOCITY_CONTENT_BROWSER_CLIENT_H_
#define VELOCITY_BROWSER_VELOCITY_CONTENT_BROWSER_CLIENT_H_

#include "content/public/browser/content_browser_client.h"

namespace velocity {
class VelocityContentBrowserClient : public content::ContentBrowserClient {
 public:
  std::unique_ptr<content::BrowserMainParts> CreateBrowserMainParts(
      bool is_integration_test) override;
  std::string GetUserAgent() override;
  blink::UserAgentMetadata GetUserAgentMetadata() override;
  void AppendExtraCommandLineSwitches(base::CommandLine* command_line,
                                      int child_process_id) override;
  std::string GetAcceptLangs(content::BrowserContext* context) override;
  // velocity://<page> <-> internal WebUI page (see velocity_urls.h).
  void BrowserURLHandlerCreated(content::BrowserURLHandler* handler) override;
  // Applies the "website appearance" setting (prefers-color-scheme).
  // Third-party cookie blocking (Settings › Privacy) for every profile's
  // network context, private ones included.
  void ConfigureNetworkContextParams(
      content::BrowserContext* context,
      bool in_memory,
      const base::FilePath& relative_partition_path,
      network::mojom::NetworkContextParams* network_context_params,
      cert_verifier::mojom::CertVerifierCreationParams*
          cert_verifier_creation_params) override;
  // HTTPS-only mode.
  void OnNetworkServiceCreated(
      network::mojom::NetworkService* network_service) override;
  // Certificate errors are always refused (no way past them); they're
  // recorded for the security center.
  void AllowCertificateError(
      content::WebContents* web_contents,
      int cert_error,
      const net::SSLInfo& ssl_info,
      const GURL& request_url,
      bool is_primary_main_frame_request,
      bool strict_enforcement,
      base::OnceCallback<void(content::CertificateRequestResultType)> callback)
      override;
  void CreateThrottlesForNavigation(
      content::NavigationThrottleRegistry& registry) override;
#if defined(VELOCITY_TEST_AUTOMATION)
  // Dev builds only: required by the test-automation DevTools server.
  std::unique_ptr<content::DevToolsManagerDelegate>
  CreateDevToolsManagerDelegate() override;
#endif
  void OverrideWebPreferences(content::WebContents* web_contents,
                              content::SiteInstance& main_frame_site,
                              blink::web_pref::WebPreferences* prefs) override;
};
}  // namespace velocity
#endif
