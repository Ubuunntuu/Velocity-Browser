#ifndef VELOCITY_EXTENSIONS_COMMON_VELOCITY_EXTENSIONS_API_PROVIDER_H_
#define VELOCITY_EXTENSIONS_COMMON_VELOCITY_EXTENSIONS_API_PROVIDER_H_

#include <string>
#include <string_view>

#include "extensions/common/extensions_api_provider.h"

namespace velocity {

// The extension APIs VELOCITY adds on top of //extensions: tabs, windows,
// action, contextMenus, notifications (schemas copied into
// engine/extensions/api, see docs/EXTENSIONS.md), and the "tabs",
// "contextMenus" and "notifications" permissions.
class VelocityExtensionsAPIProvider : public extensions::ExtensionsAPIProvider {
 public:
  VelocityExtensionsAPIProvider();
  ~VelocityExtensionsAPIProvider() override;

  void AddAPIFeatures(extensions::FeatureProvider* provider) override;
  void AddManifestFeatures(extensions::FeatureProvider* provider) override {}
  void AddPermissionFeatures(extensions::FeatureProvider* provider) override;
  void AddBehaviorFeatures(extensions::FeatureProvider* provider) override {}
  void AddAPIJSONSources(
      extensions::JSONFeatureProviderSource* json_source) override {}
  bool IsAPISchemaGenerated(const std::string& name) override;
  std::string_view GetAPISchema(const std::string& name) override;
  void RegisterPermissions(
      extensions::PermissionsInfo* permissions_info) override;
  void RegisterManifestHandlers(
      extensions::ManifestHandlerRegistry* registry) override {}
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_COMMON_VELOCITY_EXTENSIONS_API_PROVIDER_H_
