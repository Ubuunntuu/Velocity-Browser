#include "velocity/browser/velocity_content_browser_client.h"

#include "components/embedder_support/user_agent_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_url_handler.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/css/preferred_color_scheme.mojom-shared.h"
#include "velocity/browser/velocity_browser_context.h"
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

}  // namespace velocity
