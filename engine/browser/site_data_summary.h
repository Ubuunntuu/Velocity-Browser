#ifndef VELOCITY_BROWSER_SITE_DATA_SUMMARY_H_
#define VELOCITY_BROWSER_SITE_DATA_SUMMARY_H_

#include <cstdint>
#include <string>
#include <vector>

// Groups per-host storage into per-site rows for velocity://site-data.
// Pure, so it's unit-tested without a browser.
namespace velocity {

struct HostData {
  std::string host;  // "www.news.com", "news.com", "192.168.1.1"
  uint64_t bytes = 0;
  uint64_t cookies = 0;
};

struct SiteData {
  std::string site;  // registrable domain ("news.com"), or the host itself
  uint64_t bytes = 0;
  uint64_t cookies = 0;
  std::vector<std::string> hosts;  // sorted, unique
};

// "a.news.com" and "news.com" become one "news.com" row. Sorted by bytes,
// then cookies (both descending), then name.
std::vector<SiteData> GroupBySite(const std::vector<HostData>& hosts);

// The site a host belongs to (same rule as above).
std::string SiteForHost(const std::string& host);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_SITE_DATA_SUMMARY_H_
