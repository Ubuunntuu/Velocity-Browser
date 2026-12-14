#include "velocity/browser/https_only_policy.h"

#include <string_view>

#include "net/base/ip_address.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/base/url_util.h"
#include "url/url_constants.h"

namespace velocity {

bool IsHttpsOnlyExempt(const GURL& url) {
  if (net::IsLocalhost(url)) return true;  // incl. *.localhost and ::1
  net::IPAddress ip;
  if (ip.AssignFromIPLiteral(url.HostNoBracketsPiece()))
    return !ip.IsPubliclyRoutable();  // 10/8, 192.168/16, link-local, ...
  std::string_view host = url.host();
  if (host.ends_with('.')) host.remove_suffix(1);
  if (host.find('.') == std::string_view::npos) return true;  // single label
  for (std::string_view suffix :
       {".local", ".lan", ".home.arpa", ".internal", ".test"}) {
    if (host.ends_with(suffix)) return true;
  }
  return false;
}

std::string HttpsOnlyAllowKey(const GURL& url) {
  std::string site = net::registry_controlled_domains::GetDomainAndRegistry(
      url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return site.empty() ? std::string(url.host()) : site;
}

GURL HttpsVersion(const GURL& url) {
  GURL::Replacements r;
  r.SetSchemeStr(url::kHttpsScheme);
  r.ClearPort();  // only port-80 URLs are upgraded (see DecideHttpsOnly)
  return url.ReplaceComponents(r);
}

HttpsOnlyAction DecideHttpsOnly(const GURL& url) {
  if (!url.SchemeIs(url::kHttpScheme) || IsHttpsOnlyExempt(url))
    return HttpsOnlyAction::kAllow;
  // A custom port (http://site:8080/) usually has no https twin on the same
  // port, and guessing another port could reach a different service.
  if (url.has_port() && url.EffectiveIntPort() != 80)
    return HttpsOnlyAction::kWarn;
  return HttpsOnlyAction::kUpgrade;
}

}  // namespace velocity
