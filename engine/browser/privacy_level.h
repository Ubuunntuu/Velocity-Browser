#ifndef VELOCITY_BROWSER_PRIVACY_LEVEL_H_
#define VELOCITY_BROWSER_PRIVACY_LEVEL_H_

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

class PrefService;

// Privacy levels (spec §5): Standard, Strict, Maximum, and Custom. A level
// is just a bundle of ordinary settings, applied together; the level shown
// is whichever bundle the current settings match (anything else is
// Custom), so changing one setting by hand never leaves a stale label.
// Each level says what it changes and what may stop working (Settings).
namespace velocity {

class VelocityBrowserContext;

struct PrivacySnapshot {
  std::map<std::string, bool> prefs;     // pref name -> value
  std::string dns_mode;                  // off / automatic / strict
  std::set<std::string> blocked_by_default;  // site permission names
  friend bool operator==(const PrivacySnapshot&,
                         const PrivacySnapshot&) = default;
};

inline constexpr std::string_view kPrivacyLevels[] = {"standard", "strict",
                                                      "maximum"};

// The bundle for "standard" / "strict" / "maximum" (anything else: none).
std::optional<PrivacySnapshot> PrivacyBundle(std::string_view level);
// The level `snapshot` matches, or "custom".
std::string PrivacyLevelOf(const PrivacySnapshot& snapshot);

// Reads / applies the settings a level covers for `ctx` (profile prefs,
// its default site permissions, and the browser-wide secure DNS mode).
PrivacySnapshot CurrentPrivacySnapshot(VelocityBrowserContext* ctx);
bool ApplyPrivacyLevel(VelocityBrowserContext* ctx, std::string_view level);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PRIVACY_LEVEL_H_
