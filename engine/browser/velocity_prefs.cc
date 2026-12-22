#include "velocity/browser/velocity_prefs.h"

#include <array>

#include "base/strings/escape.h"
#include "components/prefs/pref_registry_simple.h"

namespace velocity::prefs {

namespace {

constexpr std::array<SearchEngine, 5> kEngines = {{
    {"duckduckgo", u"DuckDuckGo", "https://duckduckgo.com/?q=",
     "https://duckduckgo.com/ac/?type=list&q="},
    {"brave", u"Brave Search", "https://search.brave.com/search?q=",
     "https://search.brave.com/api/suggest?q="},
    {"startpage", u"Startpage", "https://www.startpage.com/do/search?q=",
     "https://www.startpage.com/osuggestions?q="},
    {"google", u"Google", "https://www.google.com/search?q=",
     "https://www.google.com/complete/search?client=firefox&q="},
    // Bing has no working public suggestions endpoint.
    {"bing", u"Bing", "https://www.bing.com/search?q=", nullptr},
}};

bool IsOneOf(const std::string& v, std::initializer_list<const char*> allowed) {
  for (const char* a : allowed) {
    if (v == a) return true;
  }
  return false;
}

}  // namespace

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterStringPref(kSearchEngine, kEngines[0].id);
  // language::prefs::kAcceptLanguages: //extensions' i18n.getAcceptLanguages
  // reads it (unregistered, it CHECK-failed when Google Translate called
  // it). The same list every site gets (GetAcceptLangs), so extensions see
  // nothing more identifying.
  registry->RegisterStringPref("intl.accept_languages", "en-US,en");
  registry->RegisterStringPref(kStartup, "restore");
  registry->RegisterStringPref(kWebsiteAppearance, "dark");
  registry->RegisterBooleanPref(kShowBookmarksBar, true);
  registry->RegisterStringPref(kNewTabPage, "velocity");
  registry->RegisterInt64Pref(kNextPersistentNotificationId, 0);
  registry->RegisterStringPref(kNtpBackground, "default");
  registry->RegisterStringPref(kNtpBackgroundImage, "");  // "png", "jpg"...
  registry->RegisterIntegerPref(kNtpBackgroundVersion, 0);
  registry->RegisterIntegerPref(kNtpBackgroundDim, 30);   // percent
  registry->RegisterStringPref(kNtpShortcuts, "most_visited");
  registry->RegisterIntegerPref(kNtpMaxTiles, 8);
  registry->RegisterListPref(kNtpCustomShortcuts);
  registry->RegisterListPref(kNtpHiddenSites);
  registry->RegisterBooleanPref(kNtpShowSearch, true);
  registry->RegisterBooleanPref(kNtpShowClock, true);
  registry->RegisterBooleanPref(kHttpsOnly, true);
  registry->RegisterBooleanPref(kBlockThirdPartyCookies, true);
  registry->RegisterBooleanPref(kBlockTrackers, true);
  registry->RegisterBooleanPref(kBlockAds, true);
  registry->RegisterBooleanPref(kWarnDangerousSites, true);
  registry->RegisterBooleanPref(kClearHistoryOnExit, false);
  registry->RegisterBooleanPref(kClearCookiesOnExit, false);
  registry->RegisterBooleanPref(kClearCacheOnExit, false);
  registry->RegisterBooleanPref(kClearDownloadsOnExit, false);
  registry->RegisterIntegerPref(kHistoryDays, 0);
  registry->RegisterBooleanPref(kCleanupPending, false);
  registry->RegisterBooleanPref(kReduceFingerprinting, true);
  registry->RegisterBooleanPref(kRandomizeFingerprints, true);
  registry->RegisterListPref(kTrackerAllowedSites);
  registry->RegisterBooleanPref(kLearnTrackers, true);
  registry->RegisterBooleanPref(kSearchSuggestions, true);
  registry->RegisterDictionaryPref(kTrackerSightings);
  registry->RegisterListPref(kLearnedTrackers);
  registry->RegisterListPref(kUnlearnedTrackers);
  registry->RegisterStringPref(kPerformanceProfile, "auto");
  registry->RegisterIntegerPref(kFreezeAfterMinutes, 5);
  registry->RegisterIntegerPref(kSuspendAfterMinutes, 30);
}

base::span<const SearchEngine> SearchEngines() {
  return kEngines;
}

const SearchEngine& SearchEngineById(std::string_view id) {
  for (const SearchEngine& e : kEngines) {
    if (id == e.id) return e;
  }
  return kEngines[0];
}

GURL SuggestURL(const SearchEngine& engine, std::string_view query) {
  if (!engine.suggest_prefix) return GURL();
  return GURL(std::string(engine.suggest_prefix) +
              base::EscapeQueryParamValue(query, /*use_plus=*/true));
}

GURL SearchURL(const SearchEngine& engine, std::string_view query) {
  return GURL(std::string(engine.url_prefix) +
              base::EscapeQueryParamValue(query, /*use_plus=*/true));
}

std::optional<base::Value> ValidateSetting(std::string_view key,
                                           const base::Value& value) {
  if (key == kShowBookmarksBar || key == kHttpsOnly ||
      key == kBlockThirdPartyCookies || key == kBlockTrackers ||
      key == kBlockAds || key == kWarnDangerousSites ||
      key == kClearHistoryOnExit || key == kClearCookiesOnExit ||
      key == kClearCacheOnExit || key == kClearDownloadsOnExit ||
      key == kReduceFingerprinting || key == kRandomizeFingerprints ||
      key == kLearnTrackers || key == kSearchSuggestions) {
    if (value.is_bool()) return value.Clone();
    return std::nullopt;
  }
  if (key == kHistoryDays) {
    if (!value.is_int()) return std::nullopt;
    const int v = value.GetInt();
    return (v == 0 || v == 1 || v == 7 || v == 30)
               ? std::optional<base::Value>(value.Clone())
               : std::nullopt;
  }
  if (key == kSuspendAfterMinutes || key == kFreezeAfterMinutes) {
    if (!value.is_int()) return std::nullopt;
    const int v = value.GetInt();
    const bool ok = key == kSuspendAfterMinutes
                        ? (v == 0 || v == 10 || v == 30 || v == 60)
                        : (v == 0 || v == 1 || v == 5 || v == 15);
    return ok ? std::optional<base::Value>(value.Clone()) : std::nullopt;
  }
  if (!value.is_string()) return std::nullopt;
  const std::string& v = value.GetString();
  if (key == kSearchEngine) {
    for (const SearchEngine& e : kEngines) {
      if (v == e.id) return value.Clone();
    }
    return std::nullopt;
  }
  if (key == kNewTabPage && IsOneOf(v, {"velocity", "blank"}))
    return value.Clone();
  if (key == kStartup && IsOneOf(v, {"restore", "new_tab"}))
    return value.Clone();
  if (key == kPerformanceProfile &&
      IsOneOf(v, {"auto", "balanced", "maximum", "gaming", "battery",
                  "custom"})) {
    return value.Clone();
  }
  if (key == kWebsiteAppearance && IsOneOf(v, {"dark", "light"}))
    return value.Clone();
  return std::nullopt;
}

}  // namespace velocity::prefs
