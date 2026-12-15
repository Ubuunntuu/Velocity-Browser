#include "velocity/browser/permissions/velocity_permissions_client.h"

#include "components/content_settings/core/browser/cookie_settings.h"
#include "velocity/browser/permissions/permission_bubble.h"
#include "velocity/browser/permissions/site_permissions.h"

namespace velocity {

VelocityPermissionsClient::VelocityPermissionsClient() = default;
VelocityPermissionsClient::~VelocityPermissionsClient() = default;

HostContentSettingsMap* VelocityPermissionsClient::GetSettingsMap(
    content::BrowserContext* ctx) {
  SitePermissions* p = SitePermissions::For(ctx);
  return p ? p->settings_map() : nullptr;
}

scoped_refptr<content_settings::CookieSettings>
VelocityPermissionsClient::GetCookieSettings(content::BrowserContext* ctx) {
  SitePermissions* p = SitePermissions::For(ctx);
  return p ? p->cookie_settings() : nullptr;
}

bool VelocityPermissionsClient::IsSubresourceFilterActivated(
    content::BrowserContext*,
    const GURL&) {
  return false;  // no ad filter (yet)
}

permissions::OriginKeyedPermissionActionService*
VelocityPermissionsClient::GetOriginKeyedPermissionActionService(
    content::BrowserContext* ctx) {
  SitePermissions* p = SitePermissions::For(ctx);
  return p ? p->action_service() : nullptr;
}

permissions::PermissionActionsHistory*
VelocityPermissionsClient::GetPermissionActionsHistory(
    content::BrowserContext* ctx) {
  SitePermissions* p = SitePermissions::For(ctx);
  return p ? p->actions_history() : nullptr;
}

permissions::PermissionDecisionAutoBlocker*
VelocityPermissionsClient::GetPermissionDecisionAutoBlocker(
    content::BrowserContext* ctx) {
  SitePermissions* p = SitePermissions::For(ctx);
  return p ? p->auto_blocker() : nullptr;
}

permissions::ObjectPermissionContextBase*
VelocityPermissionsClient::GetChooserContext(content::BrowserContext*,
                                             ContentSettingsType) {
  return nullptr;  // no USB/Bluetooth/serial device choosers
}

std::unique_ptr<permissions::PermissionPrompt>
VelocityPermissionsClient::CreatePrompt(
    content::WebContents* web_contents,
    permissions::PermissionPrompt::Delegate* delegate) {
  return std::make_unique<PermissionBubble>(web_contents, delegate);
}

}  // namespace velocity
