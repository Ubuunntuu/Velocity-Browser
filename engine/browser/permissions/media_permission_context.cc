#include "velocity/browser/permissions/media_permission_context.h"

#include "base/check.h"
#include "services/network/public/mojom/permissions_policy/permissions_policy_feature.mojom.h"

namespace velocity {

namespace {

network::mojom::PermissionsPolicyFeature FeatureFor(ContentSettingsType type) {
  CHECK(type == ContentSettingsType::MEDIASTREAM_CAMERA ||
        type == ContentSettingsType::MEDIASTREAM_MIC);
  return type == ContentSettingsType::MEDIASTREAM_MIC
             ? network::mojom::PermissionsPolicyFeature::kMicrophone
             : network::mojom::PermissionsPolicyFeature::kCamera;
}

}  // namespace

MediaPermissionContext::MediaPermissionContext(content::BrowserContext* ctx,
                                               ContentSettingsType type)
    : permissions::ContentSettingPermissionContextBase(ctx, type,
                                                       FeatureFor(type)) {}

MediaPermissionContext::~MediaPermissionContext() = default;

NotificationPermissionContext::NotificationPermissionContext(
    content::BrowserContext* ctx)
    : permissions::ContentSettingPermissionContextBase(
          ctx,
          ContentSettingsType::NOTIFICATIONS,
          network::mojom::PermissionsPolicyFeature::kNotFound) {}

NotificationPermissionContext::~NotificationPermissionContext() = default;

}  // namespace velocity
