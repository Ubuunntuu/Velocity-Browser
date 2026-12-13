#ifndef VELOCITY_BROWSER_VELOCITY_CONTENT_BROWSER_CLIENT_H_
#define VELOCITY_BROWSER_VELOCITY_CONTENT_BROWSER_CLIENT_H_

#include "content/public/browser/content_browser_client.h"

namespace velocity {
class VelocityContentBrowserClient : public content::ContentBrowserClient {
 public:
  std::unique_ptr<content::BrowserMainParts> CreateBrowserMainParts(
      bool is_integration_test) override;
  std::string GetUserAgent() override;
  std::string GetApplicationLocale() override;
  std::string GetAcceptLangs(content::BrowserContext* context) override;
};
}  // namespace velocity
#endif
