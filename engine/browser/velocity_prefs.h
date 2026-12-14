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
// Privacy (both on by default).
inline constexpr char kHttpsOnly[] = "velocity.https_only";
inline constexpr char kBlockThirdPartyCookies[] =
    "velocity.block_third_party_cookies";
inline constexpr char kBlockTrackers[] = "velocity.block_trackers";
// Sites (registrable domains) where the user turned tracker blocking off.
// Changed only through TrackerBlocker::SetAllowedOn, never from pages.
inline constexpr char kTrackerAllowedSites[] = "velocity.tracker_allowed_sites";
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
};

// Built-in engines; the first one is the default.
base::span<const SearchEngine> SearchEngines();
// Unknown ids fall back to the default engine.
const SearchEngine& SearchEngineById(std::string_view id);
GURL SearchURL(const SearchEngine& engine, std::string_view query);

// The only gate for writes coming from chrome://settings: returns the value
// to store if `key` is a user setting and `value` is allowed for it,
// otherwise nullopt (unknown keys and out-of-range values are refused).
std::optional<base::Value> ValidateSetting(std::string_view key,
                                           const base::Value& value);

}  // namespace velocity::prefs

#endif  // VELOCITY_BROWSER_VELOCITY_PREFS_H_
