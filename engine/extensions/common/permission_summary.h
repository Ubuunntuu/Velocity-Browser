#ifndef VELOCITY_EXTENSIONS_COMMON_PERMISSION_SUMMARY_H_
#define VELOCITY_EXTENSIONS_COMMON_PERMISSION_SUMMARY_H_

#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"

namespace extensions {
struct InstallWarning;
class PermissionSet;
}  // namespace extensions

// What an extension may do, in plain language, and what the user approved.
// Pure logic (no browser state): used by velocity://extensions and by the
// extension system's deny-by-default rule.
namespace velocity {

struct PermissionSummary {
  // One sentence per capability ("Run on a schedule", ...).
  std::vector<std::string> abilities;
  // Site access: true if every website.
  bool all_sites = false;
  // Otherwise the sites it may read and change (sorted, "*.example.com"
  // for a domain and its subdomains).
  std::vector<std::string> sites;
  // Permissions VELOCITY doesn't know (Chrome-only APIs such as "tabs"):
  // shown so the user knows parts of the extension won't work.
  std::vector<std::string> unsupported;

  bool empty() const { return abilities.empty() && !all_sites && sites.empty(); }
  base::DictValue ToValue() const;
};

// Plain-language description of one API permission ("alarms" -> "Run on a
// schedule"). Unknown names get a generic sentence naming the feature.
std::string DescribeApiPermission(std::string_view name);

// Summary of `permissions` (an extension's required permissions: API
// permissions plus host access, content-script sites included).
PermissionSummary Summarize(
    const extensions::PermissionSet& permissions,
    const std::vector<extensions::InstallWarning>& warnings);

// What the user approved when turning an extension on: API permission
// names and site patterns. Stored per extension in its prefs.
struct ApprovedAccess {
  std::set<std::string> apis;
  std::set<std::string> hosts;  // URL patterns, as written in the manifest

  static ApprovedAccess From(const extensions::PermissionSet& permissions);
  static ApprovedAccess FromValue(const base::DictValue* value);  // null = none
  base::DictValue ToValue() const;
};

// Whether `approved` covers everything `requested` asks for (each API, and
// each site, also through broader approved patterns).
bool Covers(const ApprovedAccess& approved,
            const extensions::PermissionSet& requested);

// What `requested` asks for beyond `approved`, in plain language (empty if
// covered). Shown when an update asks for more.
PermissionSummary Additional(const ApprovedAccess& approved,
                             const extensions::PermissionSet& requested);

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_COMMON_PERMISSION_SUMMARY_H_
