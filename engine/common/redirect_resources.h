#ifndef VELOCITY_COMMON_REDIRECT_RESOURCES_H_
#define VELOCITY_COMMON_REDIRECT_RESOURCES_H_

#include <optional>
#include <string>
#include <string_view>

// Stand-ins for blocked ad resources: uBlock Origin's "$redirect=name" /
// "$redirect-rule=name" rules serve one of these instead of failing the
// request, so pages that expect an ad script or pixel keep working (and
// can't tell the request was blocked). The contents are VELOCITY's own
// minimal no-op versions, fixed at build time; lists only pick a name.
namespace velocity {

// Canonical name for a resource VELOCITY has ("noopjs" -> "noop.js",
// "googletagservices.com/gpt.js" -> "googletagservices_gpt.js"), or
// nullopt for an unknown one (such rules are dropped, as in uBO).
std::optional<std::string_view> CanonicalRedirectResource(std::string_view name);

// The resource as a data: URL (built once per name). Null for unknown
// names.
const std::string* RedirectResourceDataUrl(std::string_view canonical_name);

}  // namespace velocity

#endif  // VELOCITY_COMMON_REDIRECT_RESOURCES_H_
