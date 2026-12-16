#include "velocity/browser/privacy_level.h"

#include <optional>

#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_service.h"
#include "velocity/browser/permissions/site_permission_types.h"
#include "velocity/browser/permissions/site_permissions.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/secure_dns.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"

namespace velocity {

namespace {

// The settings a level covers (all on/off).
constexpr const char* kLevelPrefs[] = {
    prefs::kHttpsOnly,          prefs::kBlockThirdPartyCookies,
    prefs::kBlockTrackers,      prefs::kLearnTrackers,
    prefs::kBlockAds,           prefs::kReduceFingerprinting,
    prefs::kRandomizeFingerprints, prefs::kWarnDangerousSites,
    prefs::kClearHistoryOnExit, prefs::kClearCookiesOnExit,
    prefs::kClearCacheOnExit,   prefs::kClearDownloadsOnExit,
    prefs::kSearchSuggestions,
};
// Site permissions a level may block by default (the rest always ask).
constexpr const char* kLevelPermissions[] = {"location", "notifications",
                                             "sensors", "midi"};

}  // namespace

std::optional<PrivacySnapshot> PrivacyBundle(std::string_view level) {
  PrivacySnapshot s;
  for (const char* p : kLevelPrefs) s.prefs[p] = true;
  for (const char* p : {prefs::kClearHistoryOnExit, prefs::kClearCookiesOnExit,
                        prefs::kClearCacheOnExit, prefs::kClearDownloadsOnExit}) {
    s.prefs[p] = false;
  }
  s.dns_mode = "automatic";
  if (level == "standard") return s;
  // Strict: DNS always encrypted; sites can't ask for location,
  // notifications, motion sensors or MIDI (allow them per site); the cache
  // is cleared when VELOCITY closes.
  s.dns_mode = "strict";
  s.blocked_by_default = {"location", "notifications", "sensors", "midi"};
  s.prefs[prefs::kClearCacheOnExit] = true;
  s.prefs[prefs::kSearchSuggestions] = false;  // typing stays on this device
  if (level == "strict") return s;
  // Maximum: nothing of a session survives it — cookies and site data
  // (you're signed out everywhere), history and the download list are
  // cleared on close.
  s.prefs[prefs::kClearCookiesOnExit] = true;
  s.prefs[prefs::kClearHistoryOnExit] = true;
  s.prefs[prefs::kClearDownloadsOnExit] = true;
  if (level == "maximum") return s;
  return std::nullopt;
}

std::string PrivacyLevelOf(const PrivacySnapshot& snapshot) {
  for (std::string_view level : kPrivacyLevels) {
    if (PrivacyBundle(level) == snapshot) return std::string(level);
  }
  return "custom";
}

PrivacySnapshot CurrentPrivacySnapshot(VelocityBrowserContext* ctx) {
  PrivacySnapshot s;
  PrefService* p = ctx->prefs();
  for (const char* name : kLevelPrefs) s.prefs[name] = p->GetBoolean(name);
  if (ProfileManager* pm = ProfileManager::Get())
    s.dns_mode = pm->local_state()->GetString(kDnsModePref);
  if (SitePermissions* perms = SitePermissions::For(ctx->original())) {
    for (const char* name : kLevelPermissions) {
      const std::optional<ContentSettingsType> type =
          SitePermissionTypeByName(name);
      if (type && perms->settings_map()->GetDefaultContentSetting(*type) ==
                      CONTENT_SETTING_BLOCK) {
        s.blocked_by_default.insert(name);
      }
    }
  }
  return s;
}

bool ApplyPrivacyLevel(VelocityBrowserContext* ctx, std::string_view level) {
  const std::optional<PrivacySnapshot> bundle = PrivacyBundle(level);
  if (!bundle) return false;
  PrefService* p = ctx->prefs();
  for (const auto& [name, value] : bundle->prefs) p->SetBoolean(name, value);
  if (ProfileManager* pm = ProfileManager::Get()) {
    pm->local_state()->SetString(kDnsModePref, bundle->dns_mode);
    ApplySecureDns(pm->local_state());
  }
  if (SitePermissions* perms = SitePermissions::For(ctx->original())) {
    for (const char* name : kLevelPermissions) {
      const std::optional<ContentSettingsType> type =
          SitePermissionTypeByName(name);
      if (!type) continue;
      perms->settings_map()->SetDefaultContentSetting(
          *type, bundle->blocked_by_default.contains(name)
                     ? CONTENT_SETTING_BLOCK
                     : CONTENT_SETTING_ASK);
    }
  }
  p->CommitPendingWrite();
  return true;
}

}  // namespace velocity
