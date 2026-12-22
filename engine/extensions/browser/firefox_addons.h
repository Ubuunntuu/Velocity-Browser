#ifndef VELOCITY_EXTENSIONS_BROWSER_FIREFOX_ADDONS_H_
#define VELOCITY_EXTENSIONS_BROWSER_FIREFOX_ADDONS_H_

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"
#include "extensions/common/extension_id.h"
#include "url/gurl.h"

// Firefox add-ons (addons.mozilla.org, "AMO") as WebExtensions for
// Chromium's //extensions (stage 5). Pure helpers; the download, unzip and
// install steps are in web_store.* (a second source next to the Chrome
// Web Store).
//
// An add-on is a zip (.xpi) with a WebExtension manifest. Converting it:
//   - id: Firefox ids (browser_specific_settings.gecko.id) aren't Chrome
//     ids and there's no Chrome signing key, so VELOCITY derives one: the
//     manifest's "key" is SHA-256("velocity-firefox-addon:" + guid), its
//     Chrome id follows from that. Same add-on => same id across updates
//     and reinstalls; it can't be a Chrome Web Store extension's id.
//   - browser_specific_settings / applications are dropped; "menus" is
//     also granted as "contextMenus"; a version Chromium can't read
//     ("1.2.3b4") becomes "1.2.3" with "version_name" kept for display.
//   - Firefox's promise-based browser.* namespace: velocity_browser_shim.js
//     is added first to the background (scripts, page or service worker),
//     every content script and every HTML page of the add-on.
//   - Firefox MV3 background "scripts" become a generated service worker
//     that imports them (Chromium MV3 has no background pages).
// Compatibility is checked twice: before downloading, from AMO's
// permission list (what VELOCITY lacks), and after unpacking, from the
// manifest and a scan of its scripts for Firefox-only APIs. Things that
// can't work at all refuse the install; things that only lose a feature
// are shown before approval.
namespace velocity::firefox_addons {

inline constexpr char kSource[] = "firefox-add-ons";
inline constexpr char kShimFile[] = "velocity_browser_shim.js";
inline constexpr char kServiceWorkerFile[] = "velocity_service_worker.js";

// What AMO's API says about an add-on (only what VELOCITY uses).
struct Addon {
  Addon();
  Addon(const Addon&);
  Addon& operator=(const Addon&);
  ~Addon();

  std::string guid;
  std::string slug;
  std::string name;
  std::string summary;
  std::string version;
  int64_t file_id = 0;  // increases with every new version
  GURL file_url;
  std::string sha256;  // hex
  int64_t size = 0;
  std::vector<std::string> permissions;  // incl. host permissions
  int64_t users = 0;
  double rating = 0;
  std::string amo_url;
  bool recommended = false;
};

// One add-on object of AMO's v5 API (search results or detail). `lang`
// picks the name/summary when they're per-language dictionaries.
std::optional<Addon> ParseAddon(const base::DictValue& d,
                                std::string_view lang = "en-US");

// The Chrome id VELOCITY gives the add-on with Firefox id `guid`, and the
// manifest "key" it comes from.
std::string KeyForGuid(std::string_view guid);
extensions::ExtensionId IdForGuid(std::string_view guid);

// AMO API v5 addresses (`api` = https://addons.mozilla.org/api/v5/ or the
// test stand-in).
GURL SearchUrl(const GURL& api, std::string_view query, int page);
GURL DetailUrl(const GURL& api, std::string_view guid_or_slug);

// An add-on page: addons.mozilla.org/<lang>/firefox/addon/<slug>/ ->
// slug (or numeric id / guid as given).
std::optional<std::string> SlugFromAmoUrl(const GURL& url,
                                          const GURL& test_origin = GURL());

// Packages only from AMO over https (or the test stand-in).
bool IsAllowedPackageUrl(const GURL& url, const GURL& test_origin = GURL());

// Before downloading, from AMO's permission list: the permissions VELOCITY
// can't provide (`known(name)` says whether VELOCITY knows a permission;
// host patterns are always fine). "menus" counts as "contextMenus".
struct Verdict {
  std::vector<std::string> missing;   // permission names
  std::vector<std::string> notes;     // plain-language
  std::vector<std::string> blockers;  // why it can't work at all
};
Verdict CheckPermissions(const std::vector<std::string>& permissions,
                         bool (*known)(std::string_view name));

// Chromium wants 1-4 dot-separated numbers (each < 65536).
struct Version {
  std::string version;
  std::string version_name;  // set when `version` had to change
};
std::optional<Version> ChromiumVersion(std::string_view firefox_version);

// Converts the add-on's manifest (see the top comment). `files` = every
// file in the package (relative, '/'-separated), used to find background
// and content scripts. Blockers mean it can't work in VELOCITY at all.
struct Converted {
  Converted();
  Converted(Converted&&);
  Converted& operator=(Converted&&);
  ~Converted();

  base::DictValue manifest;
  int manifest_version = 0;
  std::vector<std::string> blockers;
  std::vector<std::string> notes;
  // Generated service worker for Firefox MV3 background scripts ("" = none).
  std::string service_worker;
};
Converted ConvertManifest(base::DictValue manifest, std::string_view guid);

// Whether a _locales/<lang>/messages.json uses only message names Chromium
// accepts ([A-Za-z0-9_]; Firefox also allows "-" and more, and Chromium
// refuses the whole package otherwise).
bool MessageNamesValid(const base::DictValue& messages);

// The add-on's Firefox id from its manifest ("" if none).
std::string GuidFromManifest(const base::DictValue& manifest);

// For add-ons that inject scripts into pages themselves
// (tabs.executeScript / scripting.executeScript): adds the shim as a
// content script on the hosts it already asks for (never more), so those
// scripts find browser.* too. No-op without host permissions.
void AddShimForInjectedScripts(base::DictValue& manifest);

// Puts the shim's <script> first in an HTML page.
std::string InjectShim(std::string_view html);

// Firefox-only APIs (browser.X / chrome.X) used in `script`, as
// plain-language names ("Firefox's sidebar", ...). Heuristic: names in
// code, not proof that it depends on them.
std::set<std::string> FirefoxOnlyApis(std::string_view script);

// The shim's source (velocity_browser_shim.js).
std::string_view ShimSource();

}  // namespace velocity::firefox_addons

#endif  // VELOCITY_EXTENSIONS_BROWSER_FIREFOX_ADDONS_H_
