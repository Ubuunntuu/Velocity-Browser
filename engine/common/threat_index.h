#ifndef VELOCITY_COMMON_THREAT_INDEX_H_
#define VELOCITY_COMMON_THREAT_INDEX_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class GURL;
namespace subresource_filter {
class IndexedRulesetMatcher;
}

// Dangerous-site lists (phishing, malware hosts, uBlock Origin's badware
// list) as an index over whole pages and downloads, matched with the same
// engine as ad blocking. Browser-only.
namespace velocity {

// One list line as a rule for whole documents, or nullopt to skip it.
// Bare hostnames ("evil.example") mean that host and its subdomains (uBO
// semantics; in plain Adblock syntax they'd match anywhere in a URL).
// `documents_only`: keep only rules marked $doc/$document/$all (badware
// lists also carry ordinary subresource rules, which ad blocking has).
// Rules with options that narrow where they apply ($domain=, types, ...)
// are skipped: a warning must not depend on which page links there. So
// are unanchored patterns (only "||host..." and "|https://..." count).
std::optional<std::string> ThreatRuleFrom(std::string_view line,
                                          bool documents_only);

struct ThreatIndex {
  std::vector<uint8_t> data;  // flat::IndexedRuleset
  size_t rules = 0;
};

// Null if the list has fewer than `min_rules` usable rules.
std::optional<ThreatIndex> BuildThreatIndex(std::string_view list_text,
                                            bool documents_only,
                                            size_t min_rules);

// Whether `url` (http/https only) matches the index.
bool IsThreatUrl(const subresource_filter::IndexedRulesetMatcher& matcher,
                 const GURL& url);

}  // namespace velocity

#endif  // VELOCITY_COMMON_THREAT_INDEX_H_
