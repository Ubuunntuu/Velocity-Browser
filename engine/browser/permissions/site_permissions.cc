#include "velocity/browser/permissions/site_permissions.h"

#include <utility>

#include "base/functional/bind.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/permissions/contexts/clipboard_permission_context_delegate.h"
#include "components/permissions/contexts/clipboard_read_write_permission_context.h"
#include "components/permissions/contexts/geolocation_permission_context.h"
#include "components/permissions/contexts/midi_permission_context.h"
#include "components/permissions/contexts/midi_sysex_permission_context.h"
#include "components/permissions/contexts/sensor_permission_context.h"
#include "components/permissions/origin_keyed_permission_action_service.h"
#include "components/permissions/permission_actions_history.h"
#include "components/permissions/permission_decision_auto_blocker.h"
#include "components/permissions/permission_manager.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "velocity/browser/permissions/media_permission_context.h"
#include "velocity/browser/velocity_browser_context.h"

namespace velocity {

namespace {

// No embedder-specific decisions: every request takes the normal path
// (stored setting, else prompt).
class GeolocationDelegate
    : public permissions::GeolocationPermissionContext::Delegate {
 public:
  bool DecidePermission(const permissions::PermissionRequestData&,
                        permissions::BrowserPermissionCallback*,
                        permissions::GeolocationPermissionContext*) override {
    return false;
  }
};

class ClipboardDelegate : public permissions::ClipboardPermissionContextDelegate {
 public:
  bool DecidePermission(const permissions::PermissionRequestData&,
                        permissions::BrowserPermissionCallback) override {
    return false;
  }
  std::optional<ContentSetting> GetPermissionStatusForWebview(
      content::RenderFrameHost*, const GURL&) const override {
    return std::nullopt;
  }
  std::optional<ContentSetting> GetPermissionStatusForWorker(
      content::BrowserContext*, const GURL&) const override {
    return std::nullopt;
  }
};

}  // namespace

SitePermissions::SitePermissions(content::BrowserContext* ctx,
                                 PrefService* prefs,
                                 bool off_the_record)
    : ctx_(ctx), off_the_record_(off_the_record) {
  settings_map_ = base::MakeRefCounted<HostContentSettingsMap>(
      prefs, off_the_record, /*store_last_modified=*/true,
      /*restore_session=*/false, /*should_record_metrics=*/false);
  cookie_settings_ = base::MakeRefCounted<content_settings::CookieSettings>(
      settings_map_.get(), prefs, off_the_record,
      // No FedCm (federated sign-in) in VELOCITY: nothing is shared.
      base::BindRepeating([] { return ContentSettingsForOneType(); }));
  auto_blocker_ = std::make_unique<permissions::PermissionDecisionAutoBlocker>(
      settings_map_.get());
  action_service_ =
      std::make_unique<permissions::OriginKeyedPermissionActionService>();
  actions_history_ = std::make_unique<permissions::PermissionActionsHistory>(
      prefs, settings_map_.get());
}

void SitePermissions::CreateManager() {
  content::BrowserContext* ctx = ctx_;
  permissions::PermissionManager::PermissionContextMap contexts;
  for (ContentSettingsType media : {ContentSettingsType::MEDIASTREAM_CAMERA,
                                    ContentSettingsType::MEDIASTREAM_MIC}) {
    contexts[media] = std::make_unique<MediaPermissionContext>(ctx, media);
  }
  contexts[ContentSettingsType::GEOLOCATION] =
      std::make_unique<permissions::GeolocationPermissionContext>(
          ctx, std::make_unique<GeolocationDelegate>());
  contexts[ContentSettingsType::CLIPBOARD_READ_WRITE] =
      std::make_unique<permissions::ClipboardReadWritePermissionContext>(
          ctx, std::make_unique<ClipboardDelegate>());
  contexts[ContentSettingsType::MIDI] =
      std::make_unique<permissions::MidiPermissionContext>(ctx);
  contexts[ContentSettingsType::MIDI_SYSEX] =
      std::make_unique<permissions::MidiSysexPermissionContext>(ctx);
  if (!off_the_record_) {
    contexts[ContentSettingsType::NOTIFICATIONS] =
        std::make_unique<NotificationPermissionContext>(ctx);
  }
  contexts[ContentSettingsType::SENSORS] =
      std::make_unique<permissions::SensorPermissionContext>(ctx);
  manager_ = std::make_unique<permissions::PermissionManager>(
      ctx, std::move(contexts));
}

SitePermissions::~SitePermissions() {
  Shutdown();
}

void SitePermissions::Shutdown() {
  if (shut_down_) return;
  shut_down_ = true;
  if (manager_) manager_->Shutdown();
  if (cookie_settings_) cookie_settings_->ShutdownOnUIThread();
  if (settings_map_) settings_map_->ShutdownOnUIThread();
}

// static
void SitePermissions::RegisterProfilePrefs(
    user_prefs::PrefRegistrySyncable* registry) {
  HostContentSettingsMap::RegisterProfilePrefs(registry);
  content_settings::CookieSettings::RegisterProfilePrefs(registry);
  permissions::PermissionActionsHistory::RegisterProfilePrefs(registry);
}

// static
SitePermissions* SitePermissions::For(content::BrowserContext* ctx) {
  return static_cast<VelocityBrowserContext*>(ctx)->site_permissions();
}

scoped_refptr<content_settings::CookieSettings>
SitePermissions::cookie_settings() {
  return cookie_settings_;
}

content::PermissionControllerDelegate* SitePermissions::controller_delegate() {
  return manager_.get();
}

}  // namespace velocity
