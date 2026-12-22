#ifndef VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_API_CLIENT_H_
#define VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_API_CLIENT_H_

#include <memory>

#include "extensions/browser/api/extensions_api_client.h"
#include "extensions/browser/extensions_browser_api_provider.h"

namespace extensions {
class MessagingDelegate;
class WebstorePrivateAPIDelegate;
}

namespace velocity {

// VELOCITY's answers to API-specific questions from //extensions. Most
// defaults are fine; the Chrome Web Store delegate is required (the store's
// private API exists in //extensions but installs go through //chrome), so
// VELOCITY supplies one that refuses everything until store installs are
// built (stage 4 of docs/EXTENSIONS.md).
class VelocityExtensionsAPIClient : public extensions::ExtensionsAPIClient {
 public:
  VelocityExtensionsAPIClient();
  ~VelocityExtensionsAPIClient() override;

  extensions::WebstorePrivateAPIDelegate* GetWebstorePrivateAPIDelegate()
      override;
  // chrome.runtime messaging (required: //extensions checks it exists).
  extensions::MessagingDelegate* GetMessagingDelegate() override;
  // Read-only: enough for chrome.management's events not to crash (its
  // functions are refused by VelocityRefusedFunctionsProvider).
  extensions::ManagementAPIDelegate* CreateManagementAPIDelegate()
      const override;
  // chrome.storage.sync, kept on this computer (sync_storage.h).
  void AddAdditionalValueStoreCaches(
      content::BrowserContext* context,
      const scoped_refptr<value_store::ValueStoreFactory>& factory,
      extensions::SettingsChangedCallback observer,
      std::map<extensions::settings_namespace::Namespace,
               raw_ptr<extensions::ValueStoreCache, CtnExperimental>>* caches)
      override;

 private:
  std::unique_ptr<extensions::MessagingDelegate> messaging_delegate_;
  std::unique_ptr<extensions::WebstorePrivateAPIDelegate> webstore_delegate_;
};

// Registered after //extensions' own functions: replaces the Web Store's
// private functions (callable by chromewebstore.google.com pages) with ones
// that answer "not supported", so the store can't reach install code that
// needs Chrome's UI.
class VelocityRefusedFunctionsProvider
    : public extensions::ExtensionsBrowserAPIProvider {
 public:
  void RegisterExtensionFunctions(
      ExtensionFunctionRegistry* registry) override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_API_CLIENT_H_
