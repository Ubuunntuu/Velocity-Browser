#include "velocity/extensions/common/velocity_permission_message_provider.h"

#include "base/strings/utf_string_conversions.h"
#include "extensions/common/permissions/permission_set.h"
#include "extensions/common/permissions/permissions_info.h"
#include "velocity/extensions/common/permission_summary.h"

namespace velocity {

VelocityPermissionMessageProvider::VelocityPermissionMessageProvider() =
    default;
VelocityPermissionMessageProvider::~VelocityPermissionMessageProvider() =
    default;

// One message per permission. //extensions skips the user prompt when an
// extension asks for permissions that produce no messages (e.g.
// chrome.permissions.request()), so every permission must produce one: an
// empty list would mean "grant silently".
extensions::PermissionMessages
VelocityPermissionMessageProvider::GetPermissionMessages(
    const extensions::PermissionIDSet& permissions) const {
  extensions::PermissionMessages messages;
  for (const auto& permission : permissions) {
    extensions::PermissionIDSet one;
    one.insert(permission.id());
    const extensions::APIPermissionInfo* info =
        extensions::PermissionsInfo::GetInstance()->GetByID(permission.id());
    std::string text =
        permission.id() == extensions::mojom::APIPermissionID::kHostsAll
            ? "Read and change data on websites"
            : DescribeApiPermission(info ? info->name() : "unknown");
    messages.emplace_back(base::UTF8ToUTF16(text), one);
  }
  return messages;
}

bool VelocityPermissionMessageProvider::IsPrivilegeIncrease(
    const extensions::PermissionSet& granted,
    const extensions::PermissionSet& requested,
    extensions::Manifest::Type) const {
  if (!granted.apis().Contains(requested.apis())) return true;
  if (!granted.manifest_permissions().Contains(
          requested.manifest_permissions())) {
    return true;
  }
  // effective_hosts = explicit host permissions + content-script matches.
  return !granted.effective_hosts().Contains(requested.effective_hosts());
}

extensions::PermissionIDSet
VelocityPermissionMessageProvider::GetAllPermissionIDs(
    const extensions::PermissionSet& permissions,
    extensions::Manifest::Type) const {
  extensions::PermissionIDSet ids;
  for (const auto* api : permissions.apis()) {
    ids.insert(api->id());
  }
  // Site access counts too (asking for more sites must not be silent).
  if (!permissions.effective_hosts().is_empty()) {
    ids.insert(extensions::mojom::APIPermissionID::kHostsAll);
  }
  return ids;
}

}  // namespace velocity
