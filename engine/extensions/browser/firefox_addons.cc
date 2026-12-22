#include "velocity/extensions/browser/firefox_addons.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

#include "base/base64.h"
#include "base/strings/escape.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "components/crx_file/id_util.h"
#include "crypto/hash.h"
#include "net/base/url_util.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace velocity::firefox_addons {

namespace {

constexpr char kAmoHost[] = "addons.mozilla.org";

bool SameOrigin(const GURL& a, const GURL& b) {
  return a.is_valid() && b.is_valid() &&
         url::Origin::Create(a).IsSameOriginWith(url::Origin::Create(b));
}

// AMO gives localized strings either as {"en-US": "..."} or as a string.
std::string Localized(const base::Value* v, std::string_view lang) {
  if (!v) return "";
  if (v->is_string()) return v->GetString();
  if (!v->is_dict()) return "";
  const base::DictValue& d = v->GetDict();
  if (const std::string* s = d.FindString(lang)) return *s;
  if (const std::string* s = d.FindString("en-US")) return *s;
  for (const auto [key, value] : d) {
    if (value.is_string()) return value.GetString();
  }
  return "";
}

int64_t Int(const base::DictValue& d, std::string_view key) {
  if (std::optional<int> i = d.FindInt(key)) return *i;
  if (std::optional<double> f = d.FindDouble(key)) {
    return *f >= 0 && *f < 9e15 ? static_cast<int64_t>(*f) : 0;
  }
  return 0;
}

void AppendStrings(const base::ListValue* list, std::vector<std::string>* out) {
  if (!list) return;
  for (const base::Value& v : *list) {
    if (v.is_string()) out->push_back(v.GetString());
  }
}

bool IsHostPattern(std::string_view p) {
  return p == "<all_urls>" || p.find("://") != std::string_view::npos;
}

// "./a/b.js", "/a/b.js" -> "a/b.js".
std::string Relative(std::string_view path) {
  while (base::StartsWith(path, "./")) path.remove_prefix(2);
  while (base::StartsWith(path, "/")) path.remove_prefix(1);
  return std::string(path);
}

std::string JsString(std::string_view s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'' || c == '\\') out += '\\';
    if (c == '\n' || c == '\r') continue;
    out += c;
  }
  return out + "'";
}

void Note(std::vector<std::string>* notes, std::string note) {
  if (!std::ranges::contains(*notes, note)) notes->push_back(std::move(note));
}

// Prepends the shim to a list of scripts (once).
void PrependShim(base::ListValue* scripts) {
  if (!scripts) return;
  for (const base::Value& v : *scripts) {
    if (v.is_string() && Relative(v.GetString()) == kShimFile) return;
  }
  base::ListValue updated;
  updated.Append(kShimFile);
  for (base::Value& v : *scripts) updated.Append(std::move(v));
  *scripts = std::move(updated);
}

constexpr char kContainersPermission[] = "contextualIdentities";
constexpr char kContainersBlocker[] =
    "it needs Firefox containers, which VELOCITY doesn't have";

// Keys only Firefox reads: dropped, with what the user loses.
struct FirefoxKey {
  const char* key;
  const char* note;  // nullptr = nothing visible is lost
};
constexpr FirefoxKey kFirefoxKeys[] = {
    {"browser_specific_settings", nullptr},
    {"applications", nullptr},
    {"developer", nullptr},
    {"hidden", nullptr},
    {"l10n_resources", nullptr},
    {"theme_experiment", nullptr},
    {"sidebar_action", "its sidebar (a Firefox feature) won't show"},
    {"protocol_handlers",
     "it can't open its own kinds of links (protocol handlers)"},
    {"user_scripts", "Firefox's user-script support isn't available"},
    {"chrome_settings_overrides",
     "it can't change the home page or search engine in VELOCITY"},
    {"chrome_url_overrides", "it can't replace VELOCITY's own pages"},
    {"omnibox", "it can't add suggestions to the address bar"},
};

// Firefox-only properties inside otherwise shared keys.
void DropBrowserStyle(base::DictValue* d) {
  if (!d) return;
  for (const char* key : {"browser_style", "theme_icons", "default_area",
                          "show_matches", "hide_matches", "pinned"}) {
    d->Remove(key);
  }
}

}  // namespace

Addon::Addon() = default;
Addon::Addon(const Addon&) = default;
Addon& Addon::operator=(const Addon&) = default;
Addon::~Addon() = default;
Converted::Converted() = default;
Converted::Converted(Converted&&) = default;
Converted& Converted::operator=(Converted&&) = default;
Converted::~Converted() = default;

std::optional<Addon> ParseAddon(const base::DictValue& d,
                                std::string_view lang) {
  Addon a;
  if (const std::string* s = d.FindString("guid")) a.guid = *s;
  if (const std::string* s = d.FindString("slug")) a.slug = *s;
  if (a.guid.empty() || a.guid.size() > 255) return std::nullopt;
  if (const std::string* type = d.FindString("type");
      type && *type != "extension") {
    return std::nullopt;
  }
  a.name = Localized(d.Find("name"), lang);
  a.summary = Localized(d.Find("summary"), lang);
  if (a.name.empty()) a.name = a.slug;
  a.users = Int(d, "average_daily_users");
  if (const base::DictValue* r = d.FindDict("ratings")) {
    a.rating = r->FindDouble("average").value_or(0);
  }
  // Shown as a link on velocity://store: only AMO's own https pages.
  if (const std::string* s = d.FindString("url")) {
    const GURL url(*s);
    if (url.is_valid() && url.SchemeIs(url::kHttpsScheme) &&
        url.host() == "addons.mozilla.org") {
      a.amo_url = url.spec();
    }
  }
  if (const base::DictValue* p = d.FindDict("promoted")) {
    const std::string* c = p->FindString("category");
    a.recommended = c && (*c == "recommended" || *c == "line");
  } else if (const base::ListValue* list = d.FindList("promoted")) {
    for (const base::Value& v : *list) {
      const std::string* c = v.is_dict() ? v.GetDict().FindString("category")
                                         : nullptr;
      if (c && (*c == "recommended" || *c == "line")) a.recommended = true;
    }
  }
  const base::DictValue* version = d.FindDict("current_version");
  const base::DictValue* file = version ? version->FindDict("file") : nullptr;
  if (!file) return std::nullopt;
  if (const std::string* s = version->FindString("version")) a.version = *s;
  a.file_id = Int(*file, "id");
  if (const std::string* s = file->FindString("url")) a.file_url = GURL(*s);
  if (const std::string* s = file->FindString("hash")) {
    std::string_view h = *s;
    if (base::StartsWith(h, "sha256:")) a.sha256 = base::ToLowerASCII(h.substr(7));
  }
  a.size = Int(*file, "size");
  AppendStrings(file->FindList("permissions"), &a.permissions);
  AppendStrings(file->FindList("host_permissions"), &a.permissions);
  return a;
}

std::string KeyForGuid(std::string_view guid) {
  const auto digest = crypto::hash::Sha256(
      std::string("velocity-firefox-addon:") + std::string(guid));
  return base::Base64Encode(digest);
}

extensions::ExtensionId IdForGuid(std::string_view guid) {
  std::string key_bytes;
  base::Base64Decode(KeyForGuid(guid), &key_bytes);
  return crx_file::id_util::GenerateId(key_bytes);
}

GURL SearchUrl(const GURL& api, std::string_view query, int page) {
  GURL url = api.Resolve("addons/search/");
  url = net::AppendQueryParameter(url, "q", std::string(query));
  url = net::AppendQueryParameter(url, "type", "extension");
  url = net::AppendQueryParameter(url, "app", "firefox");
  url = net::AppendQueryParameter(url, "sort", "relevance,users");
  url = net::AppendQueryParameter(url, "page_size", "20");
  url = net::AppendQueryParameter(url, "page", base::NumberToString(page));
  return net::AppendQueryParameter(url, "lang", "en-US");
}

GURL DetailUrl(const GURL& api, std::string_view guid_or_slug) {
  std::string escaped;
  for (char c : guid_or_slug) {
    if (base::IsAsciiAlphaNumeric(c) || c == '-' || c == '_' || c == '.' ||
        c == '@') {
      escaped += c;
    } else {
      escaped += base::StringPrintf("%%%02X", static_cast<unsigned char>(c));
    }
  }
  return net::AppendQueryParameter(
      api.Resolve("addons/addon/" + escaped + "/"), "lang", "en-US");
}

std::optional<std::string> SlugFromAmoUrl(const GURL& url,
                                          const GURL& test_origin) {
  if (!url.is_valid()) return std::nullopt;
  const bool real = url.SchemeIs(url::kHttpsScheme) && url.host() == kAmoHost;
  if (!real && !SameOrigin(url, test_origin)) return std::nullopt;
  // /<lang>/firefox/addon/<slug>/ or /firefox/addon/<slug>/
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      url.path(), "/", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  for (size_t i = 0; i + 2 < parts.size() && i < 3; ++i) {
    if (parts[i] == "firefox" && parts[i + 1] == "addon") {
      std::string slug = base::UnescapeURLComponent(
          parts[i + 2], base::UnescapeRule::NORMAL);
      if (slug.empty() || slug.size() > 255) return std::nullopt;
      return slug;
    }
  }
  return std::nullopt;
}

bool IsAllowedPackageUrl(const GURL& url, const GURL& test_origin) {
  if (SameOrigin(url, test_origin)) return true;
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme)) return false;
  return url.host() == kAmoHost || url.DomainIs("addons.mozilla.net") ||
         url.host() == "addons.cdn.mozilla.net";
}

Verdict CheckPermissions(const std::vector<std::string>& permissions,
                         bool (*known)(std::string_view name)) {
  Verdict v;
  for (const std::string& p : permissions) {
    if (IsHostPattern(p)) continue;
    std::string_view name = p;
    if (name == kContainersPermission) {
      Note(&v.blockers, kContainersBlocker);
      continue;
    }
    if (name == "menus") name = "contextMenus";
    // Firefox-only spellings of permissions Chromium has under one name.
    if (name == "webRequestFilterResponse" ||
        name == "webRequestFilterResponse.serviceWorkerScript") {
      Note(&v.notes, "rewriting pages as they download (Firefox only)");
      continue;
    }
    if (name == "menus.overrideContext") {
      Note(&v.notes, "Firefox's right-click menu extras");
      continue;
    }
    if (!known(name) && !std::ranges::contains(v.missing, std::string(name)))
      v.missing.push_back(std::string(name));
  }
  return v;
}

std::optional<Version> ChromiumVersion(std::string_view firefox_version) {
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      firefox_version, ".", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  std::vector<std::string> numbers;
  bool changed = false;
  for (std::string_view part : parts) {
    if (numbers.size() == 4) {
      changed = true;
      break;
    }
    size_t digits = 0;
    while (digits < part.size() && base::IsAsciiDigit(part[digits])) ++digits;
    if (digits == 0) {
      changed = true;
      break;
    }
    if (digits != part.size()) changed = true;
    uint64_t n = 0;
    if (!base::StringToUint64(part.substr(0, digits), &n) || n > 65535) {
      n = 65535;
      changed = true;
    }
    numbers.push_back(base::NumberToString(n));
    if (digits != part.size()) break;  // "0a1": stop after the 0
  }
  if (numbers.empty()) return std::nullopt;
  Version v;
  v.version = base::JoinString(numbers, ".");
  if (changed) v.version_name = std::string(firefox_version);
  return v;
}

std::string GuidFromManifest(const base::DictValue& manifest) {
  for (const char* key : {"browser_specific_settings", "applications"}) {
    if (const std::string* id =
            manifest.FindStringByDottedPath(std::string(key) + ".gecko.id")) {
      return *id;
    }
  }
  return "";
}

bool MessageNamesValid(const base::DictValue& messages) {
  for (const auto [name, value] : messages) {
    if (name.empty()) return false;
    for (char ch : name) {
      if (!base::IsAsciiAlphaNumeric(ch) && ch != '_') return false;
    }
  }
  return true;
}

namespace {

bool IsSvg(std::string_view path) {
  return base::EndsWith(base::ToLowerASCII(path), ".svg");
}

// Chromium can't decode SVG icons (the install fails: "Could not decode
// image"). Drops them; returns whether any were dropped.
bool DropSvgIcons(base::DictValue& manifest) {
  bool dropped = false;
  auto clean_dict = [&](base::DictValue* icons) {
    if (!icons) return;
    std::vector<std::string> svg;
    for (const auto [size, path] : *icons) {
      if (!path.is_string() || IsSvg(path.GetString())) svg.push_back(size);
    }
    for (const std::string& size : svg) icons->Remove(size);
    dropped |= !svg.empty();
  };
  if (base::DictValue* icons = manifest.FindDict("icons")) {
    clean_dict(icons);
    if (icons->empty()) manifest.Remove("icons");
  }
  for (const char* key : {"browser_action", "page_action", "action"}) {
    base::DictValue* action = manifest.FindDict(key);
    if (!action) continue;
    if (const std::string* icon = action->FindString("default_icon")) {
      if (IsSvg(*icon)) {
        action->Remove("default_icon");
        dropped = true;
      }
    } else if (base::DictValue* icons = action->FindDict("default_icon")) {
      clean_dict(icons);
      if (icons->empty()) action->Remove("default_icon");
    }
  }
  return dropped;
}

// Keyboard shortcuts: Chromium accepts fewer than Firefox (at most 4,
// always with a modifier: Tree Style Tab's "F1" refused the whole
// install). VELOCITY doesn't bind extension shortcuts yet, so the
// suggestions are dropped; the commands stay (commands.getAll).
bool DropSuggestedKeys(base::DictValue& manifest) {
  base::DictValue* commands = manifest.FindDict("commands");
  if (!commands) return false;
  bool dropped = false;
  for (auto [name, command] : *commands) {
    if (command.is_dict() && command.GetDict().Remove("suggested_key"))
      dropped = true;
  }
  return dropped;
}

}  // namespace

Converted ConvertManifest(base::DictValue manifest, std::string_view guid) {
  Converted c;
  c.manifest_version = manifest.FindInt("manifest_version").value_or(0);
  if (c.manifest_version != 2 && c.manifest_version != 3) {
    c.blockers.push_back(
        "it isn't a WebExtension VELOCITY can read (manifest version " +
        base::NumberToString(c.manifest_version) + ")");
    c.manifest = std::move(manifest);
    return c;
  }
  if (manifest.Find("theme") || manifest.Find("dictionaries") ||
      manifest.Find("langpack_id")) {
    c.blockers.push_back(
        "it's a Firefox theme, dictionary or language pack, not an extension");
  }
  if (c.manifest_version == 2) {
    Note(&c.notes,
         "It's built for Manifest V2, the older extension format Chrome no "
         "longer runs. VELOCITY's Chromium still runs it, but that part of "
         "Chromium gets no new work, so it may stop working in a later "
         "version.");
  }

  for (const FirefoxKey& k : kFirefoxKeys) {
    if (manifest.Remove(k.key) && k.note) Note(&c.notes, std::string(k.note));
  }
  for (const char* key : {"browser_action", "page_action", "action",
                          "options_ui"}) {
    DropBrowserStyle(manifest.FindDict(key));
  }
  // A required "contextualIdentities": built on Firefox containers, which
  // nothing in Chromium resembles (Firefox Multi-Account Containers).
  if (const base::ListValue* perms = manifest.FindList("permissions");
      perms && std::ranges::contains(*perms, base::Value(kContainersPermission))) {
    c.blockers.push_back(kContainersBlocker);
  }
  // Chromium allows one of the two buttons; the toolbar one stays.
  if (manifest.Find("browser_action") && manifest.Remove("page_action")) {
    Note(&c.notes, "its address-bar button won't show (its toolbar button "
                   "does)");
  }
  if (DropSvgIcons(manifest)) {
    Note(&c.notes,
         "Its icon is an SVG image, which VELOCITY can't show, so it gets a "
         "plain icon.");
  }
  DropSuggestedKeys(manifest);

  // Version.
  const std::string* version = manifest.FindString("version");
  std::optional<Version> v =
      version ? ChromiumVersion(*version) : std::nullopt;
  if (!v) {
    c.blockers.push_back("its version number can't be read");
  } else {
    if (!v->version_name.empty() && !manifest.FindString("version_name"))
      manifest.Set("version_name", v->version_name);
    manifest.Set("version", v->version);
  }

  // "menus" is Firefox's name for contextMenus.
  for (const char* key : {"permissions", "optional_permissions"}) {
    base::ListValue* list = manifest.FindList(key);
    if (!list) continue;
    base::ListValue updated;
    bool menus = false, context_menus = false;
    for (base::Value& p : *list) {
      if (p.is_string() && p.GetString() == "menus") {
        menus = true;
        continue;
      }
      if (p.is_string() && (p.GetString() == "menus.overrideContext" ||
                            p.GetString() == "webRequestFilterResponse" ||
                            p.GetString() ==
                                "webRequestFilterResponse.serviceWorkerScript")) {
        continue;
      }
      if (p.is_string() && p.GetString() == "contextMenus")
        context_menus = true;
      updated.Append(std::move(p));
    }
    if (menus && !context_menus) updated.Append("contextMenus");
    *list = std::move(updated);
  }

  // Background.
  if (base::DictValue* bg = manifest.FindDict("background")) {
    const bool module = bg->FindString("type") &&
                        *bg->FindString("type") == "module";
    bg->Remove("preferred_environment");
    if (c.manifest_version == 2) {
      PrependShim(bg->FindList("scripts"));  // a page gets it via its HTML
    } else {
      std::vector<std::string> scripts;
      if (const std::string* sw = bg->FindString("service_worker")) {
        scripts.push_back(Relative(*sw));
      } else if (const base::ListValue* list = bg->FindList("scripts")) {
        for (const base::Value& s : *list) {
          if (s.is_string()) scripts.push_back(Relative(s.GetString()));
        }
        Note(&c.notes,
             "Its background code runs as a service worker in VELOCITY "
             "(Chromium's Manifest V3 has no background pages), so anything "
             "that needs a page in the background may not work.");
      } else if (bg->Find("page")) {
        c.blockers.push_back(
            "it needs a background page, which only Firefox has in Manifest "
            "V3");
      }
      if (!scripts.empty()) {
        std::string sw =
            "// Generated by VELOCITY: Firefox's browser.* namespace first,\n"
            "// then the add-on's background scripts.\n";
        scripts.insert(scripts.begin(), kShimFile);
        if (module) {
          for (const std::string& s : scripts)
            sw += "import " + JsString("/" + s) + ";\n";
        } else {
          sw += "importScripts(";
          for (size_t i = 0; i < scripts.size(); ++i)
            sw += (i ? ", " : "") + JsString("/" + scripts[i]);
          sw += ");\n";
        }
        c.service_worker = std::move(sw);
        bg->Remove("scripts");
        bg->Remove("page");
        bg->Remove("persistent");
        bg->Set("service_worker", kServiceWorkerFile);
      }
    }
  }

  // Content scripts.
  if (base::ListValue* scripts = manifest.FindList("content_scripts")) {
    for (base::Value& entry : *scripts) {
      if (entry.is_dict()) PrependShim(entry.GetDict().FindList("js"));
    }
  }
  if (guid.empty()) {
    c.blockers.push_back("it has no Firefox add-on id");
  }
  c.manifest = std::move(manifest);
  return c;
}

void AddShimForInjectedScripts(base::DictValue& manifest) {
  const int mv = manifest.FindInt("manifest_version").value_or(0);
  base::ListValue matches;
  if (const base::ListValue* list =
          manifest.FindList(mv >= 3 ? "host_permissions" : "permissions")) {
    for (const base::Value& p : *list) {
      if (p.is_string() && IsHostPattern(p.GetString()))
        matches.Append(p.GetString());
    }
  }
  // Manifest V2's tabs.executeScript runs through chrome.scripting in
  // VELOCITY (the shim maps it), which needs this permission. It's no more
  // access than tabs.executeScript had, and it's listed before approval.
  if (mv < 3) {
    base::ListValue* perms = manifest.EnsureList("permissions");
    if (!std::ranges::contains(*perms, base::Value("scripting")))
      perms->Append("scripting");
  }
  if (matches.empty()) return;
  base::DictValue entry;
  entry.Set("matches", std::move(matches));
  base::ListValue js;
  js.Append(kShimFile);
  entry.Set("js", std::move(js));
  entry.Set("run_at", "document_start");
  entry.Set("all_frames", true);
  base::ListValue* scripts = manifest.EnsureList("content_scripts");
  scripts->Append(std::move(entry));
}

std::string InjectShim(std::string_view html) {
  const std::string tag =
      std::string("<script src=\"/") + kShimFile + "\"></script>";
  const std::string lower = base::ToLowerASCII(html);
  for (const char* open : {"<head", "<html"}) {
    size_t at = lower.find(open);
    while (at != std::string::npos) {
      const char next = at + strlen(open) < lower.size()
                            ? lower[at + strlen(open)]
                            : '\0';
      if (next == '>' || next == ' ' || next == '\t' || next == '\n' ||
          next == '\r') {
        break;
      }
      at = lower.find(open, at + 1);
    }
    if (at == std::string::npos) continue;
    const size_t end = lower.find('>', at);
    if (end == std::string::npos) break;
    std::string out(html);
    out.insert(end + 1, tag);
    return out;
  }
  return tag + std::string(html);
}

std::set<std::string> FirefoxOnlyApis(std::string_view script) {
  struct Api {
    const char* needle;
    const char* name;
  };
  static constexpr Api kApis[] = {
      {"sidebarAction", "Firefox's sidebar"},
      {"contextualIdentities", "Firefox containers"},
      {"dns.resolve", "looking up web addresses (DNS)"},
      {"pkcs11", "security devices (PKCS #11)"},
      {"captivePortal", "Wi-Fi sign-in page detection"},
      {"browserSettings", "changing browser settings"},
      {"filterResponseData", "rewriting pages as they download"},
      {"getSecurityInfo", "reading connections' certificate details"},
      {"toggleReaderMode", "Reader view"},
      {"saveAsPDF", "saving pages as PDF"},
      {"theme.update", "changing the browser's theme"},
      {"theme.getCurrent", "reading the browser's theme"},
      {"overrideContext", "Firefox's right-click menu extras"},
      {"getTargetElement", "Firefox's right-click menu extras"},
      {"userScripts.register", "Firefox's user scripts"},
  };
  std::set<std::string> found;
  for (const Api& api : kApis) {
    if (script.find(api.needle) != std::string_view::npos)
      found.insert(api.name);
  }
  return found;
}

std::string_view ShimSource() {
  // Firefox add-ons use browser.*: promise-based in Manifest V2 too, and
  // runtime.onMessage listeners may answer by returning a promise. This
  // maps it onto chrome.* without changing chrome.* itself.
  static constexpr char kShim[] = R"JS(// Added by VELOCITY to this Firefox add-on: Firefox's browser.* API
// over Chromium's chrome.* (promises, onMessage replies, Firefox names).
(() => {
  'use strict';
  const g = globalThis;
  // Chromium has its own browser.* now, but it's chrome.* under another
  // name (callbacks in Manifest V2, no Firefox names): replaced by this one.
  const MARK = Symbol.for('velocity.browserShim');
  if (g[MARK]) return;
  const c = g.chrome;
  if (!c || !c.runtime || !c.runtime.id) return;
  const mv2 = (c.runtime.getManifest ? c.runtime.getManifest().manifest_version : 3) < 3;
  // Answer at once; never take a callback.
  const SYNC = new Set(['runtime.getURL', 'runtime.getManifest', 'runtime.connect',
    'runtime.connectNative', 'runtime.reload', 'runtime.getFrameId', 'extension.getURL',
    'extension.getBackgroundPage', 'extension.getViews', 'i18n.getMessage',
    'i18n.getUILanguage', 'tabs.connect', 'contextMenus.create']);
  const ALIAS = {menus: 'contextMenus', browserAction: 'action', pageAction: 'action'};
  const B = () => g.browser;
  // Manifest V2's tabs.executeScript / insertCSS / removeCSS, through
  // chrome.scripting (files and CSS; Chromium never runs code strings).
  async function scriptTarget(tabId, details) {
    if (tabId !== null && typeof tabId === 'object') {
      details = tabId;
      tabId = undefined;
    }
    details = details || {};
    if (tabId === undefined || tabId === null) {
      const [tab] = await B().tabs.query({active: true, currentWindow: true});
      tabId = tab && tab.id;
    }
    const target = {tabId};
    if (details.allFrames) target.allFrames = true;
    else if (details.frameId !== undefined) target.frameIds = [details.frameId];
    return {target, details};
  }
  function css(details) {
    const out = details.file !== undefined ? {files: [details.file]} : {css: details.code};
    if (details.cssOrigin === 'user') out.origin = 'USER';
    return out;
  }
  const EXTRA = {
    'runtime.getBrowserInfo': async () => ({name: 'VELOCITY', vendor: 'VELOCITY',
      version: ((navigator.userAgent.match(/Chrome\/([\d.]+)/) || [])[1]) || '', buildID: ''}),
    'extension.getURL': (p) => c.runtime.getURL(p),
    'tabs.executeScript': async (tabId, details) => {
      const t = await scriptTarget(tabId, details);
      if (t.details.file === undefined) {
        throw new Error('VELOCITY can\'t run code given as text in pages ' +
                        '(tabs.executeScript with "code").');
      }
      const r = await B().scripting.executeScript({target: t.target, files: [t.details.file],
          injectImmediately: t.details.runAt === 'document_start'});
      return (r || []).map((x) => x.result);
    },
    'tabs.insertCSS': async (tabId, details) => {
      const t = await scriptTarget(tabId, details);
      await B().scripting.insertCSS({target: t.target, ...css(t.details)});
    },
    'tabs.removeCSS': async (tabId, details) => {
      const t = await scriptTarget(tabId, details);
      await B().scripting.removeCSS({target: t.target, ...css(t.details)});
    },
  };
  const fns = new Map();
  const objects = new WeakMap();
  const replies = new WeakMap();

  function call(fn, self, path, args) {
    if (!mv2 || SYNC.has(path) ||
        (args.length && typeof args[args.length - 1] === 'function')) {
      return fn.apply(self, args);
    }
    let ok, fail;
    const done = new Promise((a, b) => { ok = a; fail = b; });
    try {
      fn.apply(self, [...args, (...r) => {
        const e = c.runtime.lastError;
        if (e) fail(new Error(e.message));
        else ok(r.length > 1 ? r : r[0]);
      }]);
    } catch (e) {
      // No callback form: it answers at once.
      if (/signature|invocation/i.test(String(e && e.message))) return fn.apply(self, args);
      throw e;
    }
    return done;
  }

  // runtime.onMessage: a listener may reply by returning a promise.
  function messageEvent(ev) {
    const wrapped = (l) => {
      let w = replies.get(l);
      if (!w) {
        w = (msg, sender, respond) => {
          const r = l(msg, sender, respond);
          if (r && typeof r.then === 'function') {
            r.then((v) => respond(v), (e) => {
              console.error(e);
              respond();
            });
            return true;
          }
          return r === true ? true : undefined;
        };
        replies.set(l, w);
      }
      return w;
    };
    return {
      addListener: (l) => ev.addListener(wrapped(l)),
      removeListener: (l) => replies.has(l) && ev.removeListener(replies.get(l)),
      hasListener: (l) => replies.has(l) && ev.hasListener(replies.get(l)),
      hasListeners: () => ev.hasListeners(),
    };
  }

  function wrap(target, path) {
    if (objects.has(target)) return objects.get(target);
    // A proxy over a fresh object: no invariants tied to chrome.*'s own
    // (possibly non-configurable) properties.
    const p = new Proxy(Object.create(null), {
      get(_, prop) {
        if (typeof prop !== 'string') return undefined;
        let name = prop;
        let v = target[prop];
        if (v === undefined && path === '' && ALIAS[prop]) {
          name = ALIAS[prop];
          v = target[name];
        }
        const sub = path ? path + '.' + name : name;
        if (v === undefined && EXTRA[sub]) return EXTRA[sub];
        if (sub === 'runtime.onMessage' || sub === 'runtime.onMessageExternal') {
          if (!v) return v;
          if (!objects.has(v)) objects.set(v, messageEvent(v));
          return objects.get(v);
        }
        if (typeof v === 'function') {
          const key = sub;
          let f = fns.get(key);
          if (!f || f.raw !== v) {
            f = {raw: v, fn: (...args) => call(v, target, sub, args)};
            fns.set(key, f);
          }
          return f.fn;
        }
        if (v && typeof v === 'object') return wrap(v, sub);
        return v;
      },
      has(_, prop) {
        return prop in target || (path === '' && prop in ALIAS);
      },
      ownKeys() {
        return Reflect.ownKeys(target).filter((k) => typeof k === 'string');
      },
      getOwnPropertyDescriptor(_, prop) {
        return prop in target
            ? {configurable: true, enumerable: true, writable: false, value: this.get(_, prop)}
            : undefined;
      },
    });
    objects.set(target, p);
    return p;
  }

  Object.defineProperty(g, MARK, {value: true});
  Object.defineProperty(g, 'browser', {value: wrap(c, ''), configurable: true, writable: true});

  // Firefox add-ons call some of these on chrome.* directly too
  // (chrome.browserAction.setIcon, chrome.tabs.executeScript): fill in
  // the ones Chromium lacks, never replacing anything that exists.
  const fill = (obj, name, value) => {
    if (!obj || obj[name] !== undefined) return;
    try {
      Object.defineProperty(obj, name, {value, configurable: true, writable: true});
    } catch (e) {}
  };
  if (c.action) {
    fill(c, 'browserAction', c.action);
    fill(c, 'pageAction', c.action);
  }
  if (c.contextMenus) fill(c, 'menus', c.contextMenus);
  if (mv2 && c.tabs && c.scripting) {
    for (const name of ['executeScript', 'insertCSS', 'removeCSS']) {
      fill(c.tabs, name, (tabId, details, done) => {
        if (typeof details === 'function') {
          done = details;
          details = undefined;
        }
        EXTRA['tabs.' + name](tabId, details).then(
            (r) => done && done(r),
            (e) => {
              console.error(e);
              if (done) done();
            });
      });
    }
  }
})();
)JS";
  return kShim;
}

}  // namespace velocity::firefox_addons
