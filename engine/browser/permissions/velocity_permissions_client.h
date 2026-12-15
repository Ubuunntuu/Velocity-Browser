#ifndef VELOCITY_BROWSER_PERMISSIONS_VELOCITY_PERMISSIONS_CLIENT_H_
#define VELOCITY_BROWSER_PERMISSIONS_VELOCITY_PERMISSIONS_CLIENT_H_

#include "components/permissions/permissions_client.h"

// What //components/permissions needs from the embedder: per-profile
// services (from SitePermissions) and a few answers. One instance for the
// whole browser (created in BrowserMainParts).
namespace velocity {

class VelocityPermissionsClient : public permissions::PermissionsClient {
 public:
  VelocityPermissionsClient();
  ~VelocityPermissionsClient() override;

  HostContentSettingsMap* GetSettingsMap(
      content::BrowserContext* browser_context) override;
  scoped_refptr<content_settings::CookieSettings> GetCookieSettings(
      content::BrowserContext* browser_context) override;
  bool IsSubresourceFilterActivated(content::BrowserContext* browser_context,
                                    const GURL& url) override;
  permissions::OriginKeyedPermissionActionService*
  GetOriginKeyedPermissionActionService(
      content::BrowserContext* browser_context) override;
  permissions::PermissionActionsHistory* GetPermissionActionsHistory(
      content::BrowserContext* browser_context) override;
  permissions::PermissionDecisionAutoBlocker* GetPermissionDecisionAutoBlocker(
      content::BrowserContext* browser_context) override;
  permissions::ObjectPermissionContextBase* GetChooserContext(
      content::BrowserContext* browser_context,
      ContentSettingsType type) override;
  // The prompt bubble (permission_bubble.h).
  std::unique_ptr<permissions::PermissionPrompt> CreatePrompt(
      content::WebContents* web_contents,
      permissions::PermissionPrompt::Delegate* delegate) override;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERMISSIONS_VELOCITY_PERMISSIONS_CLIENT_H_
