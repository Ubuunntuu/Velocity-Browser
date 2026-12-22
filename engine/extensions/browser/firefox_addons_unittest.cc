#include "velocity/extensions/browser/firefox_addons.h"

#include <string>
#include <string_view>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "components/crx_file/id_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity::firefox_addons {
namespace {

base::DictValue Json(std::string_view json) {
  std::optional<base::Value> v = base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  CHECK(v && v->is_dict()) << json;
  return std::move(*v).TakeDict();
}

std::vector<std::string> Strings(const base::ListValue* list) {
  std::vector<std::string> out;
  if (!list) return out;
  for (const base::Value& v : *list) out.push_back(v.GetString());
  return out;
}

constexpr char kAddon[] = R"({
  "guid": "addon@darkreader.org", "slug": "darkreader", "type": "extension",
  "name": {"en-US": "Dark Reader", "de": "Dunkler Leser"},
  "summary": {"en-US": "Dark mode for every website."},
  "average_daily_users": 1000000, "ratings": {"average": 4.53},
  "url": "https://addons.mozilla.org/en-US/firefox/addon/darkreader/",
  "promoted": [{"category": "recommended", "apps": ["firefox"]}],
  "current_version": {"version": "4.9.99", "file": {
    "id": 4400000, "size": 750000,
    "url": "https://addons.mozilla.org/firefox/downloads/file/4400000/darkreader-4.9.99.xpi",
    "hash": "sha256:ABCDEF0123",
    "permissions": ["storage", "tabs", "menus", "<all_urls>"],
    "host_permissions": ["*://*.example.com/*"]}}})";

TEST(FirefoxAddonsTest, ParseAddon) {
  std::optional<Addon> a = ParseAddon(Json(kAddon));
  ASSERT_TRUE(a);
  EXPECT_EQ("addon@darkreader.org", a->guid);
  EXPECT_EQ("Dark Reader", a->name);
  EXPECT_EQ("Dark mode for every website.", a->summary);
  EXPECT_EQ("4.9.99", a->version);
  EXPECT_EQ(4400000, a->file_id);
  EXPECT_EQ("abcdef0123", a->sha256);
  EXPECT_EQ(1000000, a->users);
  EXPECT_TRUE(a->recommended);
  EXPECT_EQ(5u, a->permissions.size());
  EXPECT_EQ("https://addons.mozilla.org/en-US/firefox/addon/darkreader/",
            a->amo_url);
  EXPECT_EQ("Dunkler Leser", ParseAddon(Json(kAddon), "de")->name);

  // Themes, no guid, no file: not add-ons VELOCITY can use.
  base::DictValue theme = Json(kAddon);
  theme.Set("type", "statictheme");
  EXPECT_FALSE(ParseAddon(theme));
  base::DictValue no_guid = Json(kAddon);
  no_guid.Remove("guid");
  EXPECT_FALSE(ParseAddon(no_guid));
  base::DictValue no_file = Json(kAddon);
  no_file.Remove("current_version");
  EXPECT_FALSE(ParseAddon(no_file));
  // A checksum that isn't sha256 is dropped (the install then refuses).
  base::DictValue md5 = Json(kAddon);
  md5.SetByDottedPath("current_version.file.hash", "md5:abc");
  EXPECT_EQ("", ParseAddon(md5)->sha256);
  // The store page only links to AMO's own https pages.
  base::DictValue link = Json(kAddon);
  link.Set("url", "javascript:alert(1)");
  EXPECT_EQ("", ParseAddon(link)->amo_url);
  link.Set("url", "https://evil.example/firefox/addon/x/");
  EXPECT_EQ("", ParseAddon(link)->amo_url);
}

TEST(FirefoxAddonsTest, IdIsStableAndNotGuessable) {
  const std::string id = IdForGuid("addon@darkreader.org");
  EXPECT_TRUE(crx_file::id_util::IdIsValid(id));
  EXPECT_EQ(id, IdForGuid("addon@darkreader.org"));
  EXPECT_NE(id, IdForGuid("uBlock0@raymondhill.net"));
  EXPECT_FALSE(KeyForGuid("x").empty());
}

TEST(FirefoxAddonsTest, Urls) {
  const GURL api("https://addons.mozilla.org/api/v5/");
  const GURL search = SearchUrl(api, "dark mode&x=1", 2);
  EXPECT_EQ("addons.mozilla.org", search.host());
  EXPECT_EQ("/api/v5/addons/search/", search.path());
  EXPECT_NE(std::string::npos, search.query().find("q=dark+mode%26x%3D1"));
  EXPECT_NE(std::string::npos, search.query().find("page=2"));
  EXPECT_NE(std::string::npos, search.query().find("type=extension"));
  // Ids with '{' or '/' can't escape the path.
  EXPECT_EQ("/api/v5/addons/addon/%7Babc%7D%2F..%2Fx/",
            DetailUrl(api, "{abc}/../x").path());
  EXPECT_EQ("/api/v5/addons/addon/uBlock0@raymondhill.net/",
            DetailUrl(api, "uBlock0@raymondhill.net").path());
}

TEST(FirefoxAddonsTest, SlugFromAmoUrl) {
  EXPECT_EQ("darkreader",
            SlugFromAmoUrl(GURL(
                "https://addons.mozilla.org/en-US/firefox/addon/darkreader/")));
  EXPECT_EQ("ublock-origin",
            SlugFromAmoUrl(GURL("https://addons.mozilla.org/firefox/addon/"
                                "ublock-origin/reviews/")));
  EXPECT_FALSE(SlugFromAmoUrl(
      GURL("http://addons.mozilla.org/en-US/firefox/addon/darkreader/")));
  EXPECT_FALSE(SlugFromAmoUrl(
      GURL("https://addons.mozilla.org.evil.com/en-US/firefox/addon/x/")));
  EXPECT_FALSE(
      SlugFromAmoUrl(GURL("https://addons.mozilla.org/en-US/firefox/")));
  const GURL test("http://127.0.0.1:8123/");
  EXPECT_EQ("x", SlugFromAmoUrl(GURL("http://127.0.0.1:8123/firefox/addon/x/"),
                                test));
  EXPECT_FALSE(SlugFromAmoUrl(GURL("http://127.0.0.1:8123/firefox/addon/x/")));
}

TEST(FirefoxAddonsTest, PackageHosts) {
  EXPECT_TRUE(IsAllowedPackageUrl(GURL(
      "https://addons.mozilla.org/firefox/downloads/file/1/x.xpi")));
  EXPECT_TRUE(IsAllowedPackageUrl(GURL("https://addons.cdn.mozilla.net/x.xpi")));
  EXPECT_TRUE(
      IsAllowedPackageUrl(GURL("https://cdn.addons.mozilla.net/x.xpi")));
  EXPECT_FALSE(IsAllowedPackageUrl(GURL("http://addons.mozilla.org/x.xpi")));
  EXPECT_FALSE(IsAllowedPackageUrl(GURL("https://example.com/x.xpi")));
  EXPECT_FALSE(
      IsAllowedPackageUrl(GURL("https://addons.mozilla.org.evil.com/x.xpi")));
  EXPECT_TRUE(IsAllowedPackageUrl(GURL("http://127.0.0.1:1/x.xpi"),
                                  GURL("http://127.0.0.1:1/")));
}

bool Known(std::string_view name) {
  return name == "storage" || name == "tabs" || name == "contextMenus";
}

TEST(FirefoxAddonsTest, CheckPermissions) {
  const Verdict v = CheckPermissions(
      {"storage", "menus", "<all_urls>", "*://*.example.com/*", "dns",
       "webRequestFilterResponse", "dns"},
      &Known);
  EXPECT_EQ(std::vector<std::string>{"dns"}, v.missing);
  ASSERT_EQ(1u, v.notes.size());
}

TEST(FirefoxAddonsTest, ContainersAndMessageNames) {
  EXPECT_EQ(1u, CheckPermissions({"contextualIdentities", "storage"}, &Known)
                    .blockers.size());
  EXPECT_FALSE(ConvertManifest(Json(R"({"manifest_version": 2, "version": "1",
    "permissions": ["contextualIdentities"]})"), "x").blockers.empty());
  // Optional containers access doesn't block.
  EXPECT_TRUE(ConvertManifest(Json(R"({"manifest_version": 2, "version": "1",
    "optional_permissions": ["contextualIdentities"]})"), "x").blockers.empty());
  EXPECT_TRUE(MessageNamesValid(Json(R"({"ok_Name1": {"message": "x"}})")));
  EXPECT_FALSE(MessageNamesValid(Json(R"({"bad-name": {"message": "x"}})")));
  // Both buttons: Chromium allows one; the toolbar one stays.
  Converted both = ConvertManifest(Json(R"({"manifest_version": 2,
    "version": "1", "browser_action": {}, "page_action": {}})"), "x");
  EXPECT_TRUE(both.manifest.Find("browser_action"));
  EXPECT_FALSE(both.manifest.Find("page_action"));
}

TEST(FirefoxAddonsTest, ChromiumVersion) {
  EXPECT_EQ("1.2.3", ChromiumVersion("1.2.3")->version);
  EXPECT_EQ("", ChromiumVersion("1.2.3")->version_name);
  EXPECT_EQ("1.2.3", ChromiumVersion("1.2.3b4")->version);
  EXPECT_EQ("1.2.3b4", ChromiumVersion("1.2.3b4")->version_name);
  EXPECT_EQ("1.2.3.4", ChromiumVersion("1.2.3.4.5")->version);
  EXPECT_EQ("65535", ChromiumVersion("70000")->version);
  EXPECT_EQ("1", ChromiumVersion("1.x")->version);
  EXPECT_FALSE(ChromiumVersion("beta"));
  EXPECT_FALSE(ChromiumVersion(""));
}

TEST(FirefoxAddonsTest, ConvertMv2) {
  Converted c = ConvertManifest(Json(R"({
    "manifest_version": 2, "name": "X", "version": "2.0a1",
    "browser_specific_settings": {"gecko": {"id": "x@example.org"}},
    "permissions": ["menus", "storage", "menus.overrideContext"],
    "background": {"scripts": ["bg.js"]},
    "browser_action": {"default_popup": "p.html", "browser_style": true},
    "sidebar_action": {"default_panel": "s.html"},
    "content_scripts": [{"matches": ["<all_urls>"], "js": ["cs.js"]}]})"),
                                "x@example.org");
  EXPECT_TRUE(c.blockers.empty());
  EXPECT_EQ(2, c.manifest_version);
  const base::DictValue& m = c.manifest;
  EXPECT_FALSE(m.Find("browser_specific_settings"));
  EXPECT_FALSE(m.Find("sidebar_action"));
  EXPECT_FALSE(m.FindByDottedPath("browser_action.browser_style"));
  EXPECT_EQ("2.0", *m.FindString("version"));
  EXPECT_EQ("2.0a1", *m.FindString("version_name"));
  EXPECT_EQ((std::vector<std::string>{"storage", "contextMenus"}),
            Strings(m.FindList("permissions")));
  EXPECT_EQ((std::vector<std::string>{kShimFile, "bg.js"}),
            Strings(m.FindListByDottedPath("background.scripts")));
  EXPECT_EQ((std::vector<std::string>{kShimFile, "cs.js"}),
            Strings(m.FindList("content_scripts")->front().GetDict().FindList(
                "js")));
  EXPECT_EQ(2u, c.notes.size());  // Manifest V2, sidebar
  EXPECT_EQ("", c.service_worker);
  EXPECT_EQ("x@example.org", GuidFromManifest(Json(R"({
    "applications": {"gecko": {"id": "x@example.org"}}})")));
}

TEST(FirefoxAddonsTest, ConvertMv3BackgroundScripts) {
  Converted c = ConvertManifest(Json(R"({
    "manifest_version": 3, "name": "X", "version": "1",
    "background": {"scripts": ["a.js", "./lib/b.js"], "type": "module"}})"),
                                "x@example.org");
  EXPECT_TRUE(c.blockers.empty());
  EXPECT_EQ(kServiceWorkerFile,
            *c.manifest.FindStringByDottedPath("background.service_worker"));
  EXPECT_FALSE(c.manifest.FindByDottedPath("background.scripts"));
  EXPECT_NE(std::string::npos,
            c.service_worker.find("import '/velocity_browser_shim.js';"));
  EXPECT_NE(std::string::npos, c.service_worker.find("import '/lib/b.js';"));
  EXPECT_EQ(1u, c.notes.size());

  Converted classic = ConvertManifest(Json(R"({
    "manifest_version": 3, "name": "X", "version": "1",
    "background": {"service_worker": "sw.js"}})"),
                                      "x@example.org");
  EXPECT_NE(std::string::npos,
            classic.service_worker.find(
                "importScripts('/velocity_browser_shim.js', '/sw.js');"));
}

TEST(FirefoxAddonsTest, SvgIconsAndShortcutsChromiumRefuses) {
  Converted c = ConvertManifest(Json(R"({
    "manifest_version": 2, "name": "X", "version": "1",
    "icons": {"16": "a.svg", "48": "a.png"},
    "browser_action": {"default_icon": "a.SVG"},
    "page_action": {"default_icon": {"16": "b.svg"}},
    "commands": {"x": {"suggested_key": {"default": "F1"},
                       "description": "X"}}})"),
                                "x@example.org");
  EXPECT_TRUE(c.blockers.empty());
  EXPECT_EQ(std::vector<std::string>{"48"},
            [&] {
              std::vector<std::string> keys;
              for (const auto [k, v] : *c.manifest.FindDict("icons"))
                keys.push_back(k);
              return keys;
            }());
  EXPECT_FALSE(c.manifest.FindByDottedPath("browser_action.default_icon"));
  EXPECT_FALSE(c.manifest.FindByDottedPath("page_action.default_icon"));
  EXPECT_FALSE(c.manifest.FindByDottedPath("commands.x.suggested_key"));
  EXPECT_EQ("X", *c.manifest.FindStringByDottedPath("commands.x.description"));
}

TEST(FirefoxAddonsTest, Blockers) {
  EXPECT_FALSE(ConvertManifest(Json(R"({"manifest_version": 3, "version": "1",
    "background": {"page": "bg.html"}})"), "x").blockers.empty());
  EXPECT_FALSE(ConvertManifest(Json(R"({"manifest_version": 1,
    "version": "1"})"), "x").blockers.empty());
  EXPECT_FALSE(ConvertManifest(Json(R"({"manifest_version": 2,
    "version": "1", "theme": {}})"), "x").blockers.empty());
  EXPECT_FALSE(ConvertManifest(Json(R"({"manifest_version": 2,
    "version": "one"})"), "x").blockers.empty());
  EXPECT_FALSE(ConvertManifest(Json(R"({"manifest_version": 2,
    "version": "1"})"), "").blockers.empty());
}

TEST(FirefoxAddonsTest, ShimForInjectedScriptsOnlyOnItsOwnHosts) {
  base::DictValue m = Json(R"({"manifest_version": 2,
    "permissions": ["tabs", "*://*.example.com/*", "storage"]})");
  AddShimForInjectedScripts(m);
  EXPECT_EQ((std::vector<std::string>{"tabs", "*://*.example.com/*",
                                      "storage", "scripting"}),
            Strings(m.FindList("permissions")));
  const base::DictValue& cs =
      m.FindList("content_scripts")->front().GetDict();
  EXPECT_EQ(std::vector<std::string>{"*://*.example.com/*"},
            Strings(cs.FindList("matches")));

  base::DictValue none = Json(R"({"manifest_version": 3,
    "permissions": ["tabs"]})");
  AddShimForInjectedScripts(none);
  EXPECT_FALSE(none.Find("content_scripts"));
  EXPECT_EQ(std::vector<std::string>{"tabs"},
            Strings(none.FindList("permissions")));
}

TEST(FirefoxAddonsTest, InjectShim) {
  const std::string tag = "<script src=\"/velocity_browser_shim.js\"></script>";
  EXPECT_EQ("<html><HEAD lang=x>" + tag + "<title>t</title></head>",
            InjectShim("<html><HEAD lang=x><title>t</title></head>"));
  EXPECT_EQ("<html>" + tag + "<header>x</header></html>",
            InjectShim("<html><header>x</header></html>"));
  EXPECT_EQ(tag + "<p>x</p>", InjectShim("<p>x</p>"));
}

TEST(FirefoxAddonsTest, FirefoxOnlyApis) {
  EXPECT_EQ(std::set<std::string>{"Firefox's sidebar"},
            FirefoxOnlyApis("browser.sidebarAction.open()"));
  EXPECT_TRUE(FirefoxOnlyApis("chrome.tabs.query({})").empty());
}

}  // namespace
}  // namespace velocity::firefox_addons
