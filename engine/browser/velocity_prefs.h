#ifndef VELOCITY_BROWSER_VELOCITY_PREFS_H_
#define VELOCITY_BROWSER_VELOCITY_PREFS_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "base/values.h"
#include "url/gurl.h"

class PrefRegistrySimple;

// User settings, stored per profile in "<profile>/Preferences".
namespace velocity::prefs {

inline constexpr char kSearchEngine[] = "velocity.search_engine";
inline constexpr char kStartup[] = "velocity.startup";  // "restore"|"new_tab"
inline constexpr char kWebsiteAppearance[] =
    "velocity.website_appearance";  // "dark"|"light"
inline constexpr char kShowBookmarksBar[] = "velocity.show_bookmarks_bar";
// New tabs: "velocity" (velocity://newtab) or "blank".
inline constexpr char kNewTabPage[] = "velocity.new_tab_page";
// Last id handed to a service worker notification (unique across restarts).
inline constexpr char kNextPersistentNotificationId[] =
    "velocity.next_persistent_notification_id";
// velocity://newtab customization (new_tab_page.h). Written only by that
// page's handler, which validates every value.
inline constexpr char kNtpBackground[] = "velocity.ntp.background";
inline constexpr char kNtpBackgroundImage[] = "velocity.ntp.background_image";
inline constexpr char kNtpBackgroundVersion[] =
    "velocity.ntp.background_version";
inline constexpr char kNtpBackgroundDim[] = "velocity.ntp.background_dim";
inline constexpr char kNtpShortcuts[] = "velocity.ntp.shortcuts";
inline constexpr char kNtpMaxTiles[] = "velocity.ntp.max_tiles";
inline constexpr char kNtpCustomShortcuts[] = "velocity.ntp.custom_shortcuts";
inline constexpr char kNtpHiddenSites[] = "velocity.ntp.hidden_sites";
inline constexpr char kNtpShowSearch[] = "velocity.ntp.show_search";
inline constexpr char kNtpShowClock[] = "velocity.ntp.show_clock";
// Privacy (both on by default).
inline constexpr char kHttpsOnly[] = "velocity.https_only";
inline constexpr char kBlockThirdPartyCookies[] =
    "velocity.block_third_party_cookies";
inline constexpr char kBlockTrackers[] = "velocity.block_trackers";
// Automatic cleanup (privacy_cleanup.h): what's cleared when VELOCITY
// closes, and how many days of history to keep (0 = Chromium's 90).
inline constexpr char kClearHistoryOnExit[] = "velocity.clear_history_on_exit";
inline constexpr char kClearCookiesOnExit[] = "velocity.clear_cookies_on_exit";
inline constexpr char kClearCacheOnExit[] = "velocity.clear_cache_on_exit";
inline constexpr char kClearDownloadsOnExit[] =
    "velocity.clear_downloads_on_exit";
inline constexpr char kHistoryDays[] = "velocity.history_days";
// Internal (never settable from Settings): an exit cleanup was due and
// hasn't finished yet — VELOCITY crashed or was killed; done at next start.
inline constexpr char kCleanupPending[] = "velocity.cleanup_pending";
// Full-page warning before known phishing/malware/scam sites and dangerous
// marks on their downloads (threat_protection.h). On by default.
inline constexpr char kWarnDangerousSites[] = "velocity.warn_dangerous_sites";
// Ad blocking with EasyList (ad_index.h). On by default.
inline constexpr char kBlockAds[] = "velocity.block_ads";
// WebRTC limited to the default route (fingerprinting.h). On by default.
inline constexpr char kReduceFingerprinting[] =
    "velocity.reduce_fingerprinting";
// Canvas/WebGL/audio noise per site and session (fingerprinting.h). On.
inline constexpr char kRandomizeFingerprints[] =
    "velocity.randomize_fingerprints";
// Sites (registrable domains) where the user turned tracker blocking off.
// Changed only through TrackerBlocker::SetAllowedOn, never from pages.
inline constexpr char kTrackerAllowedSites[] = "velocity.tracker_allowed_sites";
// Learned tracker blocking (tracker_learning.h). kLearnTrackers is the
// switch (Settings); the rest is written only by TrackerBlocker:
// sightings (tracker -> hashed sites, cleared with history), learned
// trackers, and trackers the user unblocked (never learned again).
inline constexpr char kLearnTrackers[] = "velocity.learn_trackers";
// Ask the search engine for suggestions while typing a search.
inline constexpr char kSearchSuggestions[] = "velocity.search_suggestions";
inline constexpr char kTrackerSightings[] = "velocity.tracker_sightings";
inline constexpr char kLearnedTrackers[] = "velocity.learned_trackers";
inline constexpr char kUnlearnedTrackers[] = "velocity.unlearned_trackers";
// "auto"|"balanced"|"maximum"|"gaming"|"battery"|"custom" (performance_profile.h)
inline constexpr char kPerformanceProfile[] = "velocity.performance_profile";
// Custom profile: freeze / suspend tabs not shown for this many minutes;
// 0 = never.
inline constexpr char kFreezeAfterMinutes[] = "velocity.freeze_after_minutes";
inline constexpr char kSuspendAfterMinutes[] = "velocity.suspend_after_minutes";

void RegisterProfilePrefs(PrefRegistrySimple* registry);

struct SearchEngine {
  const char* id;
  const char16_t* name;
  const char* url_prefix;  // query is appended, escaped (always https)
  // Suggestions endpoint answering OpenSearch JSON; query appended. Null
  // when the engine has no public one.
  const char* suggest_prefix;
};

// Built-in engines; the first one is the default.
base::span<const SearchEngine> SearchEngines();
// Unknown ids fall back to the default engine.
const SearchEngine& SearchEngineById(std::string_view id);
GURL SearchURL(const SearchEngine& engine, std::string_view query);
// Empty when the engine offers no suggestions.
GURL SuggestURL(const SearchEngine& engine, std::string_view query);

// The only gate for writes coming from chrome://settings: returns the value
// to store if `key` is a user setting and `value` is allowed for it,
// otherwise nullopt (unknown keys and out-of-range values are refused).
std::optional<base::Value> ValidateSetting(std::string_view key,
                                           const base::Value& value);

}  // namespace velocity::prefs

#endif  // VELOCITY_BROWSER_VELOCITY_PREFS_H_
