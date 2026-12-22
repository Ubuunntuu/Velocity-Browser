#include "velocity/extensions/common/velocity_extensions_api_provider.h"

#include "base/containers/span.h"
#include "extensions/common/permissions/api_permission.h"
#include "extensions/common/permissions/permissions_info.h"
#include "velocity/extensions/api/api_features.h"
#include "velocity/extensions/api/generated_schemas.h"
#include "velocity/extensions/api/permission_features.h"

namespace velocity {

namespace {

using extensions::APIPermissionInfo;
using extensions::mojom::APIPermissionID;

// Same flags as Chrome's registrations of these permissions.
constexpr APIPermissionInfo::InitInfo kPermissions[] = {
    {APIPermissionID::kTab, "tabs",
     APIPermissionInfo::kFlagRequiresManagementUIWarning},
    {APIPermissionID::kContextMenus, "contextMenus",
     APIPermissionInfo::kFlagDoesNotRequireManagedSessionFullLoginWarning},
    {APIPermissionID::kScripting, "scripting",
     APIPermissionInfo::kFlagRequiresManagementUIWarning},
    {APIPermissionID::kNotifications, "notifications",
     APIPermissionInfo::kFlagDoesNotRequireManagedSessionFullLoginWarning},
    {APIPermissionID::kWebNavigation, "webNavigation",
     APIPermissionInfo::kFlagRequiresManagementUIWarning},
};

}  // namespace

VelocityExtensionsAPIProvider::VelocityExtensionsAPIProvider() = default;
VelocityExtensionsAPIProvider::~VelocityExtensionsAPIProvider() = default;

void VelocityExtensionsAPIProvider::AddAPIFeatures(
    extensions::FeatureProvider* provider) {
  extensions::AddVelocityAPIFeatures(provider);
}

void VelocityExtensionsAPIProvider::AddPermissionFeatures(
    extensions::FeatureProvider* provider) {
  extensions::AddVelocityPermissionFeatures(provider);
}

bool VelocityExtensionsAPIProvider::IsAPISchemaGenerated(
    const std::string& name) {
  return extensions::api::VelocityGeneratedSchemas::IsGenerated(name);
}

std::string_view VelocityExtensionsAPIProvider::GetAPISchema(
    const std::string& name) {
  return extensions::api::VelocityGeneratedSchemas::Get(name);
}

void VelocityExtensionsAPIProvider::RegisterPermissions(
    extensions::PermissionsInfo* permissions_info) {
  permissions_info->RegisterPermissions(base::span(kPermissions), {});
}

}  // namespace velocity
