#include "velocity/browser/site_data_summary.h"

#include <algorithm>
#include <map>
#include <tuple>

#include "net/base/registry_controlled_domains/registry_controlled_domain.h"

namespace velocity {

std::string SiteForHost(const std::string& host) {
  std::string site = net::registry_controlled_domains::GetDomainAndRegistry(
      host, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return site.empty() ? host : site;  // IPs, localhost, single labels
}

std::vector<SiteData> GroupBySite(const std::vector<HostData>& hosts) {
  std::map<std::string, SiteData> by_site;
  for (const HostData& h : hosts) {
    if (h.host.empty()) continue;
    const std::string site = SiteForHost(h.host);
    SiteData& row = by_site[site];
    row.site = site;
    row.bytes += h.bytes;
    row.cookies += h.cookies;
    row.hosts.push_back(h.host);
  }
  std::vector<SiteData> out;
  for (auto& [site, row] : by_site) {
    std::sort(row.hosts.begin(), row.hosts.end());
    row.hosts.erase(std::unique(row.hosts.begin(), row.hosts.end()),
                    row.hosts.end());
    out.push_back(std::move(row));
  }
  std::sort(out.begin(), out.end(), [](const SiteData& a, const SiteData& b) {
    return std::tie(b.bytes, b.cookies, a.site) <
           std::tie(a.bytes, a.cookies, b.site);
  });
  return out;
}

}  // namespace velocity
