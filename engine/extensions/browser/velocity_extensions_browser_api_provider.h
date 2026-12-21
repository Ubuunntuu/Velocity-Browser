#ifndef VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_BROWSER_API_PROVIDER_H_
#define VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_BROWSER_API_PROVIDER_H_

#include "extensions/browser/extensions_browser_api_provider.h"

namespace velocity {

// Browser-side functions of VELOCITY's own APIs (tabs, windows, action,
// contextMenus, notifications); see VelocityExtensionsAPIProvider.
class VelocityExtensionsBrowserAPIProvider
    : public extensions::ExtensionsBrowserAPIProvider {
 public:
  void RegisterExtensionFunctions(
      ExtensionFunctionRegistry* registry) override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_BROWSER_API_PROVIDER_H_
