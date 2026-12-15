#ifndef VELOCITY_COMMON_VELOCITY_URLS_H_
#define VELOCITY_COMMON_VELOCITY_URLS_H_

#include <string_view>

#include "url/gurl.h"

// VELOCITY's internal pages are addressed as velocity://<page>.
//
// They run on Chromium's WebUI machinery under chrome://<page> (isolated
// WebUI processes; web pages can never load them). velocity:// is the
// user-facing name: typing it opens the page, and the address bar always
// shows it. Only the pages listed in IsVelocityPage() are mapped.
namespace velocity {

inline constexpr char kVelocityScheme[] = "velocity";

// history, bookmarks, downloads, settings, profiles, performance, gpu,
// not-secure, site-data, newtab.
bool IsVelocityPage(std::string_view host);

// "velocity://settings/x" -> "chrome://settings/x" (in place; velocity://gpu
// is chrome://velocity-gpu, as Chromium owns chrome://gpu). Returns false,
// leaving `url` untouched, for anything else.
bool VelocityToInternalURL(GURL* url);

// The reverse, for display: "chrome://settings/" -> "velocity://settings/".
bool InternalToVelocityURL(GURL* url);

// velocity://<host>/
GURL VelocityPageURL(std::string_view host);

}  // namespace velocity

#endif  // VELOCITY_COMMON_VELOCITY_URLS_H_
