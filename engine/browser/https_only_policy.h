#ifndef VELOCITY_BROWSER_HTTPS_ONLY_POLICY_H_
#define VELOCITY_BROWSER_HTTPS_ONLY_POLICY_H_

#include <string>

#include "url/gurl.h"

// HTTPS-only mode decisions. Pure; HttpsOnlyThrottle applies them.
namespace velocity {

enum class HttpsOnlyAction {
  kAllow,    // not plain http, or exempt (local network, dev hosts)
  kUpgrade,  // try the https:// version first
  kWarn,     // can't be upgraded automatically: ask the user first
};

// What to do with a top-level navigation to `url`.
HttpsOnlyAction DecideHttpsOnly(const GURL& url);

// What "Continue to site" allows: the whole site (registrable domain), so
// a site that hops between its own subdomains over http (common for
// http-only sites) isn't stopped again on every hop. IPs and single-label
// hosts stand for themselves.
std::string HttpsOnlyAllowKey(const GURL& url);

// http://host[:80]/path -> https://host/path (same path, query, fragment).
GURL HttpsVersion(const GURL& url);

// Hosts that can't have a public certificate, so upgrading would only break
// them: localhost and *.localhost, loopback and private-network IPs,
// single-label names (http://router/), and the reserved local suffixes
// .local, .lan, .home.arpa, .internal, .test.
bool IsHttpsOnlyExempt(const GURL& url);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_HTTPS_ONLY_POLICY_H_
