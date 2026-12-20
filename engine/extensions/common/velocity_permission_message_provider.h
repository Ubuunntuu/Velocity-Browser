#ifndef VELOCITY_EXTENSIONS_COMMON_VELOCITY_PERMISSION_MESSAGE_PROVIDER_H_
#define VELOCITY_EXTENSIONS_COMMON_VELOCITY_PERMISSION_MESSAGE_PROVIDER_H_

#include "extensions/common/permissions/permission_message_provider.h"

namespace velocity {

// Decides whether an extension update asks for more than the user already
// granted. Chrome's provider (and its warning texts) lives in //chrome; this
// one compares the permission sets directly, which errs on the side of
// "more" (any new API or any site not already covered counts).
// Plain-language descriptions for the extensions page come in stage 2.
class VelocityPermissionMessageProvider
    : public extensions::PermissionMessageProvider {
 public:
  VelocityPermissionMessageProvider();
  ~VelocityPermissionMessageProvider() override;

  extensions::PermissionMessages GetPermissionMessages(
      const extensions::PermissionIDSet& permissions) const override;
  bool IsPrivilegeIncrease(
      const extensions::PermissionSet& granted_permissions,
      const extensions::PermissionSet& requested_permissions,
      extensions::Manifest::Type extension_type) const override;
  extensions::PermissionIDSet GetAllPermissionIDs(
      const extensions::PermissionSet& permissions,
      extensions::Manifest::Type extension_type) const override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_COMMON_VELOCITY_PERMISSION_MESSAGE_PROVIDER_H_
