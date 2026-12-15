#ifndef VELOCITY_BROWSER_PERMISSIONS_SITE_PERMISSIONS_H_
#define VELOCITY_BROWSER_PERMISSIONS_SITE_PERMISSIONS_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"

class HostContentSettingsMap;
class PrefService;

namespace content {
class BrowserContext;
class PermissionControllerDelegate;
}  // namespace content
namespace content_settings {
class CookieSettings;
}
namespace permissions {
class OriginKeyedPermissionActionService;
class PermissionActionsHistory;
class PermissionDecisionAutoBlocker;
class PermissionManager;
}  // namespace permissions
namespace user_prefs {
class PrefRegistrySyncable;
}

// Site permissions for one profile, on Chromium's own machinery
// (//components/permissions + //components/content_settings): what each
// site may use (camera, microphone, location, clipboard, MIDI, sensors),
// prompts via permissions::PermissionRequestManager (one per tab), embargo
// after repeated dismissals. Anything without a context here stays denied.
//
// Private profiles get an off-the-record settings map layered on the
// parent's preferences: they see the parent's blocks, and their own
// choices live only in memory.
namespace velocity {

class SitePermissions {
 public:
  // `prefs` is the profile's (for private profiles, the parent's).
  SitePermissions(content::BrowserContext* ctx,
                  PrefService* prefs,
                  bool off_the_record);
  ~SitePermissions();

  SitePermissions(const SitePermissions&) = delete;
  SitePermissions& operator=(const SitePermissions&) = delete;

  static void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

  // Owned by the profile; null when the profile has none yet.
  static SitePermissions* For(content::BrowserContext* ctx);

  HostContentSettingsMap* settings_map() { return settings_map_.get(); }
  scoped_refptr<content_settings::CookieSettings> cookie_settings();
  permissions::PermissionDecisionAutoBlocker* auto_blocker() {
    return auto_blocker_.get();
  }
  permissions::OriginKeyedPermissionActionService* action_service() {
    return action_service_.get();
  }
  permissions::PermissionActionsHistory* actions_history() {
    return actions_history_.get();
  }
  content::PermissionControllerDelegate* controller_delegate();

  // Second step of construction, once the profile can return this object:
  // the manager and its contexts look the profile's services up through
  // PermissionsClient while they are being built.
  void CreateManager();

  // Before the profile goes away (the settings map is refcounted).
  void Shutdown();

 private:
  raw_ptr<content::BrowserContext> ctx_;
  bool off_the_record_;
  bool shut_down_ = false;
  scoped_refptr<HostContentSettingsMap> settings_map_;
  scoped_refptr<content_settings::CookieSettings> cookie_settings_;
  std::unique_ptr<permissions::PermissionDecisionAutoBlocker> auto_blocker_;
  std::unique_ptr<permissions::OriginKeyedPermissionActionService>
      action_service_;
  std::unique_ptr<permissions::PermissionActionsHistory> actions_history_;
  std::unique_ptr<permissions::PermissionManager> manager_;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERMISSIONS_SITE_PERMISSIONS_H_
