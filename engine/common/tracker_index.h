#ifndef VELOCITY_COMMON_TRACKER_INDEX_H_
#define VELOCITY_COMMON_TRACKER_INDEX_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/memory/raw_span.h"

class GURL;

// Tracker blocking data, shared by the browser (which builds it) and page
// processes (which match requests against it).
//
// Only domain rules are used ("||tracker.example^", optionally with
// resource-type or $third-party options, and "@@" exceptions): they cover
// almost all of EasyPrivacy and match with a hash lookup per domain label.
// Requests are only ever blocked when third-party (see IsThirdParty).
namespace velocity {

struct TrackerRules {
  std::vector<std::string> block;  // domains, lower case
  std::vector<std::string> allow;  // exception domains (win over block)
};

// Adblock Plus filter-list text -> domain rules. Rules this can't honour
// exactly (paths, $domain=, ~third-party, redirect=, ...) are skipped.
TrackerRules ParseFilterList(std::string_view text);

// Compact, position-independent index (sorted 64-bit hashes) suitable for
// read-only shared memory.
std::vector<uint8_t> BuildTrackerIndex(const TrackerRules& rules);

// A validated view over index bytes (which must outlive it).
class TrackerIndex {
 public:
  // nullopt if `bytes` isn't a well-formed index.
  static std::optional<TrackerIndex> FromBytes(base::span<const uint8_t> bytes);

  // True if `host` or any parent domain is blocked and none is excepted.
  bool BlocksHost(std::string_view host) const;
  size_t block_count() const { return block_count_; }

 private:
  TrackerIndex(base::span<const uint8_t> block,
               size_t block_count,
               base::span<const uint8_t> allow,
               size_t allow_count);
  static bool Contains(base::span<const uint8_t> hashes,
                       size_t count,
                       uint64_t hash);

  base::raw_span<const uint8_t> block_;
  size_t block_count_;
  base::raw_span<const uint8_t> allow_;
  size_t allow_count_;
};

// True if `url` belongs to a different site (registrable domain) than
// `top_level` — the page the user is on. Only such requests are blocked.
bool IsThirdParty(const GURL& url, const GURL& top_level);

}  // namespace velocity

#endif  // VELOCITY_COMMON_TRACKER_INDEX_H_
