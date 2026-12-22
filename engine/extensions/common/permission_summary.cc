#include "velocity/extensions/common/permission_summary.h"

#include <algorithm>
#include <utility>

#include "base/containers/fixed_flat_map.h"
#include "extensions/common/install_warning.h"
#include "extensions/common/permissions/api_permission.h"
#include "extensions/common/permissions/permission_set.h"
#include "extensions/common/url_pattern.h"
#include "extensions/common/url_pattern_set.h"

namespace velocity {

namespace {

using extensions::PermissionSet;
using ::URLPattern;
using extensions::URLPatternSet;

constexpr auto kDescriptions = base::MakeFixedFlatMap<std::string_view,
                                                      std::string_view>({
    {"activeTab",
     "Read and change the current page, but only after you click the "
     "extension or its menu item"},
    {"alarms", "Run on a schedule"},
    {"clipboardRead", "Read what you copy"},
    {"clipboardWrite", "Change what's on your clipboard"},
    {"contextMenus", "Add items to the menu you get when you right-click a "
                     "page"},
    {"cookies", "Read and change cookies on the sites it can access"},
    {"declarativeNetRequest",
     "Block or redirect web requests (for example, to block ads)"},
    {"declarativeNetRequestWithHostAccess",
     "Block or redirect web requests on the sites it can access"},
    {"declarativeNetRequestFeedback",
     "See which of its blocking rules matched your browsing"},
    {"dns", "Look up website addresses"},
    {"hid", "Use HID devices connected to your computer"},
    {"idle", "Know when you're away from the computer"},
    {"management", "See and manage your other extensions"},
    {"nativeMessaging",
     "Talk to programs on your computer (VELOCITY doesn't allow this)"},
    {"notifications", "Show notifications on your desktop"},
    {"offscreen", "Run hidden pages in the background"},
    {"power", "Keep your computer awake"},
    {"proxy", "Change how VELOCITY connects to the internet (proxy)"},
    {"scripting", "Insert scripts into the sites it can access"},
    {"serial", "Use serial devices connected to your computer"},
    {"storage", "Store its own data on this computer"},
    {"tabs", "See the address and title of every open tab"},
    {"unlimitedStorage", "Store unlimited data on this computer"},
    {"usb", "Use USB devices connected to your computer"},
    {"userScripts", "Run scripts you add, on the sites it can access"},
    {"webNavigation", "See the address of every page you visit"},
    {"webRequest", "See the web requests made on the sites it can access"},
    {"webRequestBlocking",
     "Block or change web requests on the sites it can access"},
});

// Host access of `hosts` into `summary` (all_sites / sites). file://
// patterns are left out: extensions only get file access through a per-
// extension "allow file access" switch, which VELOCITY doesn't have, so
// they never read local files.
void AddSites(const URLPatternSet& hosts, PermissionSummary* summary) {
  std::set<std::string> sites;
  for (const URLPattern& pattern : hosts) {
    if (pattern.match_all_urls()) {
      summary->all_sites = true;
      continue;
    }
    if (pattern.scheme() == "file") continue;
    if (pattern.host().empty()) {  // http://*/* and the like
      summary->all_sites = true;
      continue;
    }
    sites.insert((pattern.match_subdomains() ? "*." : "") + pattern.host());
  }
  if (!summary->all_sites) {
    summary->sites.assign(sites.begin(), sites.end());
  }
}

URLPatternSet ParsePatterns(const std::set<std::string>& patterns) {
  URLPatternSet set;
  for (const std::string& p : patterns) {
    URLPattern pattern(URLPattern::SCHEME_ALL);
    if (pattern.Parse(p) == URLPattern::ParseResult::kSuccess) {
      set.AddPattern(pattern);
    }
  }
  return set;
}

}  // namespace

base::DictValue PermissionSummary::ToValue() const {
  base::ListValue abilities_list, sites_list, unsupported_list;
  for (const auto& a : abilities) abilities_list.Append(a);
  for (const auto& s : sites) sites_list.Append(s);
  for (const auto& u : unsupported) unsupported_list.Append(u);
  base::DictValue d;
  d.Set("abilities", std::move(abilities_list));
  d.Set("allSites", all_sites);
  d.Set("sites", std::move(sites_list));
  d.Set("unsupported", std::move(unsupported_list));
  return d;
}

std::string DescribeApiPermission(std::string_view name) {
  if (auto it = kDescriptions.find(name); it != kDescriptions.end()) {
    return std::string(it->second);
  }
  return "Use the \"" + std::string(name) + "\" feature";
}

PermissionSummary Summarize(
    const PermissionSet& permissions,
    const std::vector<extensions::InstallWarning>& warnings) {
  PermissionSummary summary;
  for (const auto* api : permissions.apis()) {
    summary.abilities.push_back(DescribeApiPermission(api->name()));
  }
  AddSites(permissions.effective_hosts(), &summary);
  std::set<std::string> unsupported;
  for (const auto& warning : warnings) {
    if ((warning.key == "permissions" || warning.key == "optional_permissions")
        && !warning.specific.empty()) {
      unsupported.insert(warning.specific);
    }
  }
  summary.unsupported.assign(unsupported.begin(), unsupported.end());
  return summary;
}

// static
ApprovedAccess ApprovedAccess::From(const PermissionSet& permissions) {
  ApprovedAccess access;
  for (const auto* api : permissions.apis()) access.apis.insert(api->name());
  for (const auto& p : permissions.effective_hosts().ToStringVector()) {
    access.hosts.insert(p);
  }
  return access;
}

// static
ApprovedAccess ApprovedAccess::FromValue(const base::DictValue* value) {
  ApprovedAccess access;
  if (!value) return access;
  if (const auto* apis = value->FindList("apis")) {
    for (const auto& v : *apis) {
      if (v.is_string()) access.apis.insert(v.GetString());
    }
  }
  if (const auto* hosts = value->FindList("hosts")) {
    for (const auto& v : *hosts) {
      if (v.is_string()) access.hosts.insert(v.GetString());
    }
  }
  return access;
}

base::DictValue ApprovedAccess::ToValue() const {
  base::ListValue apis_list, hosts_list;
  for (const auto& a : apis) apis_list.Append(a);
  for (const auto& h : hosts) hosts_list.Append(h);
  base::DictValue d;
  d.Set("apis", std::move(apis_list));
  d.Set("hosts", std::move(hosts_list));
  return d;
}

bool Covers(const ApprovedAccess& approved, const PermissionSet& requested) {
  return Additional(approved, requested).empty();
}

PermissionSummary Additional(const ApprovedAccess& approved,
                             const PermissionSet& requested) {
  PermissionSummary more;
  for (const auto* api : requested.apis()) {
    if (!approved.apis.contains(api->name())) {
      more.abilities.push_back(DescribeApiPermission(api->name()));
    }
  }
  const URLPatternSet approved_hosts = ParsePatterns(approved.hosts);
  URLPatternSet new_hosts;
  for (const URLPattern& pattern : requested.effective_hosts()) {
    if (!approved_hosts.ContainsPattern(pattern)) new_hosts.AddPattern(pattern);
  }
  AddSites(new_hosts, &more);
  return more;
}

}  // namespace velocity
