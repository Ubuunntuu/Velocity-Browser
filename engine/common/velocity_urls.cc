#include "velocity/common/velocity_urls.h"

#include <string>

namespace velocity {

namespace {

constexpr char kInternalScheme[] = "chrome";

bool SwapScheme(GURL* url, std::string_view from, std::string_view to) {
  if (!url->is_valid() || !url->SchemeIs(from) ||
      !IsVelocityPage(url->host())) {
    return false;
  }
  GURL::Replacements r;
  r.SetSchemeStr(to);
  *url = url->ReplaceComponents(r);
  return url->is_valid();
}

}  // namespace

bool IsVelocityPage(std::string_view host) {
  return host == "history" || host == "bookmarks" || host == "downloads" ||
         host == "settings" || host == "profiles" || host == "performance";
}

bool VelocityToInternalURL(GURL* url) {
  return SwapScheme(url, kVelocityScheme, kInternalScheme);
}

bool InternalToVelocityURL(GURL* url) {
  return SwapScheme(url, kInternalScheme, kVelocityScheme);
}

GURL VelocityPageURL(std::string_view host) {
  return GURL(std::string(kVelocityScheme) + "://" + std::string(host) + "/");
}

}  // namespace velocity
