#ifndef VELOCITY_BROWSER_PERMISSIONS_SITE_PERMISSION_TYPES_H_
#define VELOCITY_BROWSER_PERMISSIONS_SITE_PERMISSION_TYPES_H_

#include <optional>
#include <string_view>

#include "base/containers/span.h"
#include "components/content_settings/core/common/content_settings_types.h"

// The permissions Settings › Site permissions shows and can change, by the
// names the page uses. Anything else can't be named by the page at all.
namespace velocity {

struct SitePermissionType {
  const char* name;  // "camera", "microphone", ...
  ContentSettingsType type;
};

base::span<const SitePermissionType> SitePermissionTypes();
std::optional<ContentSettingsType> SitePermissionTypeByName(
    std::string_view name);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERMISSIONS_SITE_PERMISSION_TYPES_H_
