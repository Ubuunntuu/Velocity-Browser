#include "velocity/common/velocity_urls.h"

#include <string>

namespace velocity {

namespace {

constexpr char kInternalScheme[] = "chrome";

// velocity://<page> <-> chrome://<internal host>. Usually the same name; a
// different one where Chromium already owns the chrome:// name (its own
// chrome://gpu technical dump stays separate from velocity://gpu).
struct Page {
  std::string_view velocity_host;
  std::string_view internal_host;
};
constexpr Page kPages[] = {
    {"history", "history"},         {"bookmarks", "bookmarks"},
    {"downloads", "downloads"},     {"settings", "settings"},
    {"profiles", "profiles"},       {"performance", "performance"},
    {"gpu", "velocity-gpu"},
    {"not-secure", "velocity-not-secure"},
    {"dangerous", "velocity-dangerous"},
    {"security", "velocity-security"},
    {"site-data", "site-data"},
    {"extensions", "extensions"},
    {"store", "store"},
    {"newtab", "newtab"},
};

bool Swap(GURL* url, std::string_view from_scheme, std::string_view to_scheme,
          bool to_internal) {
  if (!url->is_valid() || !url->SchemeIs(from_scheme)) return false;
  for (const Page& page : kPages) {
    const std::string_view from =
        to_internal ? page.velocity_host : page.internal_host;
    const std::string_view to =
        to_internal ? page.internal_host : page.velocity_host;
    if (url->host() != from) continue;
    GURL::Replacements r;
    r.SetSchemeStr(to_scheme);
    r.SetHostStr(to);
    GURL swapped = url->ReplaceComponents(r);
    if (!swapped.is_valid()) return false;
    *url = std::move(swapped);
    return true;
  }
  return false;
}

}  // namespace

bool IsVelocityPage(std::string_view host) {
  for (const Page& page : kPages) {
    if (host == page.velocity_host) return true;
  }
  return false;
}

bool VelocityToInternalURL(GURL* url) {
  return Swap(url, kVelocityScheme, kInternalScheme, /*to_internal=*/true);
}

bool InternalToVelocityURL(GURL* url) {
  return Swap(url, kInternalScheme, kVelocityScheme, /*to_internal=*/false);
}

GURL VelocityPageURL(std::string_view host) {
  return GURL(std::string(kVelocityScheme) + "://" + std::string(host) + "/");
}

}  // namespace velocity
