#ifndef VELOCITY_EXTENSIONS_BROWSER_VELOCITY_RUNTIME_API_DELEGATE_H_
#define VELOCITY_EXTENSIONS_BROWSER_VELOCITY_RUNTIME_API_DELEGATE_H_

#include "base/memory/raw_ptr.h"
#include "extensions/browser/api/runtime/runtime_api_delegate.h"

namespace content {
class BrowserContext;
}

namespace velocity {

// Browser-specific parts of chrome.runtime: reload works; update checks
// report "no update" (there is no extension updater yet); uninstall URLs
// are not opened (an extension must not get to open a page as it is being
// removed); restartDevice is refused.
class VelocityRuntimeAPIDelegate : public extensions::RuntimeAPIDelegate {
 public:
  explicit VelocityRuntimeAPIDelegate(content::BrowserContext* context);
  ~VelocityRuntimeAPIDelegate() override;

  void AddUpdateObserver(extensions::UpdateObserver* observer) override;
  void RemoveUpdateObserver(extensions::UpdateObserver* observer) override;
  void ReloadExtension(const extensions::ExtensionId& extension_id) override;
  bool CheckForUpdates(const extensions::ExtensionId& extension_id,
                       UpdateCheckCallback callback) override;
  void OpenURL(const GURL& uninstall_url) override;
  bool GetPlatformInfo(extensions::api::runtime::PlatformInfo* info) override;
  bool RestartDevice(std::string* error_message) override;

 private:
  raw_ptr<content::BrowserContext> context_;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_VELOCITY_RUNTIME_API_DELEGATE_H_
