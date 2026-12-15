#ifndef VELOCITY_BROWSER_PERMISSIONS_MEDIA_PERMISSION_CONTEXT_H_
#define VELOCITY_BROWSER_PERMISSIONS_MEDIA_PERMISSION_CONTEXT_H_

#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/content_setting_permission_context_base.h"

namespace velocity {

// Camera or microphone (Chrome's equivalent lives in //chrome). Secure
// origins only (the base class's default); the decision itself is the
// usual prompt / stored setting.
class MediaPermissionContext
    : public permissions::ContentSettingPermissionContextBase {
 public:
  MediaPermissionContext(content::BrowserContext* ctx, ContentSettingsType type);
  ~MediaPermissionContext() override;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERMISSIONS_MEDIA_PERMISSION_CONTEXT_H_
