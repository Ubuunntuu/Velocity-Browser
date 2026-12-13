#include "velocity/browser/velocity_content_browser_client.h"

#include "components/embedder_support/user_agent_utils.h"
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

std::string VelocityContentBrowserClient::GetApplicationLocale() {
  return "en-US";
}

std::string VelocityContentBrowserClient::GetAcceptLangs(
    content::BrowserContext*) {
  return "en-US,en";
}

}  // namespace velocity
