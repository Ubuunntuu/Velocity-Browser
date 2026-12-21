#ifndef VELOCITY_APP_VELOCITY_MAIN_DELEGATE_H_
#define VELOCITY_APP_VELOCITY_MAIN_DELEGATE_H_

#include <memory>
#include <optional>

#include "content/public/app/content_main_delegate.h"

namespace velocity {
class VelocityContentClient;
class VelocityContentBrowserClient;
class VelocityContentRendererClient;
class VelocityContentUtilityClient;

class VelocityMainDelegate : public content::ContentMainDelegate {
 public:
  VelocityMainDelegate();
  ~VelocityMainDelegate() override;

  std::optional<int> BasicStartupComplete() override;
  void PreSandboxStartup() override;
  content::ContentClient* CreateContentClient() override;
  content::ContentBrowserClient* CreateContentBrowserClient() override;
  content::ContentRendererClient* CreateContentRendererClient() override;
  content::ContentUtilityClient* CreateContentUtilityClient() override;

 private:
  std::unique_ptr<VelocityContentBrowserClient> browser_client_;
  std::unique_ptr<VelocityContentRendererClient> renderer_client_;
  std::unique_ptr<VelocityContentUtilityClient> utility_client_;
  // Last, so it is destroyed first: it keeps raw_ptrs to the clients
  // above (a utility process crashed on exit when it outlived them).
  std::unique_ptr<VelocityContentClient> content_client_;
};
}  // namespace velocity

#endif
