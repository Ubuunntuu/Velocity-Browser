#include "velocity/common/tracker_index.h"

#include <algorithm>
#include <array>

#include "base/hash/hash.h"
#include "base/numerics/byte_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"

namespace velocity {

namespace {

constexpr uint32_t kMagic = 0x56545249;  // "VTRI"
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderBytes = 24;  // magic, version, block n, allow n
constexpr size_t kMaxRules = 2'000'000;

// Must give the same value in every process: the browser builds the index,
// page processes look things up. (base::FastHash is salted per process in
// builds with DCHECKs, so it can't be used.) Two independent 32-bit
// persistent hashes make a 64-bit one; with ~50k rules a false match is
// about 1 in 10^14 per lookup.
uint64_t HashDomain(std::string_view domain) {
  const uint64_t hi = base::PersistentHash(domain);
  // Same bytes with a one-byte prefix: an unrelated second hash.
  std::array<char, 256> buf;
  const size_t n = std::min(domain.size(), buf.size() - 1);
  buf[0] = '\x01';
  base::span(buf).subspan(1u, n).copy_from(base::span(domain).first(n));
  const uint64_t lo =
      base::PersistentHash(std::string_view(buf.data(), n + 1));
  return (hi << 32) | lo;
}

bool IsDomainChar(char c) {
  return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '.' || c == '-';
}

// Options we can honour by blocking the whole domain for third parties:
// resource types (we block every type) and $third-party itself.
bool OptionsSupported(std::string_view options) {
  for (std::string_view opt : base::SplitStringPiece(
           options, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    static constexpr std::string_view kOk[] = {
        "third-party", "3p",     "script", "image",     "stylesheet",
        "xmlhttprequest", "ping", "subdocument", "media", "font",
        "websocket",   "other",  "beacon"};
    if (std::find(std::begin(kOk), std::end(kOk), opt) == std::end(kOk))
      return false;
  }
  return true;
}

// "||domain^" or "||domain^$opts" -> "domain"; nullopt otherwise.
std::optional<std::string> DomainRule(std::string_view rule) {
  if (!rule.starts_with("||")) return std::nullopt;
  rule.remove_prefix(2);
  const size_t caret = rule.find('^');
  if (caret == std::string_view::npos || caret == 0) return std::nullopt;
  std::string_view domain = rule.substr(0, caret);
  std::string_view rest = rule.substr(caret + 1);
  if (!rest.empty()) {
    if (!rest.starts_with('$') || !OptionsSupported(rest.substr(1)))
      return std::nullopt;
  }
  if (!std::all_of(domain.begin(), domain.end(), IsDomainChar) ||
      domain.find('.') == std::string_view::npos || domain.starts_with('.') ||
      domain.ends_with('.')) {
    return std::nullopt;
  }
  return std::string(domain);
}

std::vector<uint64_t> SortedHashes(const std::vector<std::string>& domains) {
  std::vector<uint64_t> out;
  out.reserve(domains.size());
  for (const std::string& d : domains) out.push_back(HashDomain(d));
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

void AppendU64(std::vector<uint8_t>& out, uint64_t v) {
  const auto bytes = base::U64ToNativeEndian(v);
  out.insert(out.end(), bytes.begin(), bytes.end());
}

void AppendU32(std::vector<uint8_t>& out, uint32_t v) {
  const auto bytes = base::U32ToNativeEndian(v);
  out.insert(out.end(), bytes.begin(), bytes.end());
}

}  // namespace

TrackerRules ParseFilterList(std::string_view text) {
  TrackerRules rules;
  for (std::string_view line : base::SplitStringPiece(
           text, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (rules.block.size() + rules.allow.size() >= kMaxRules) break;
    if (line.starts_with('!') || line.starts_with('[')) continue;  // comments
    const bool exception = line.starts_with("@@");
    if (exception) line.remove_prefix(2);
    std::optional<std::string> domain = DomainRule(line);
    if (!domain) continue;
    (exception ? rules.allow : rules.block).push_back(std::move(*domain));
  }
  return rules;
}

std::vector<uint8_t> BuildTrackerIndex(const TrackerRules& rules) {
  const std::vector<uint64_t> block = SortedHashes(rules.block);
  const std::vector<uint64_t> allow = SortedHashes(rules.allow);
  std::vector<uint8_t> out;
  out.reserve(kHeaderBytes + 8 * (block.size() + allow.size()));
  AppendU32(out, kMagic);
  AppendU32(out, kVersion);
  AppendU64(out, block.size());
  AppendU64(out, allow.size());
  for (uint64_t h : block) AppendU64(out, h);
  for (uint64_t h : allow) AppendU64(out, h);
  return out;
}

// static
std::optional<TrackerIndex> TrackerIndex::FromBytes(
    base::span<const uint8_t> bytes) {
  if (bytes.size() < kHeaderBytes) return std::nullopt;
  if (base::U32FromNativeEndian(bytes.subspan<0, 4>()) != kMagic ||
      base::U32FromNativeEndian(bytes.subspan<4, 4>()) != kVersion) {
    return std::nullopt;
  }
  const uint64_t block_n = base::U64FromNativeEndian(bytes.subspan<8, 8>());
  const uint64_t allow_n = base::U64FromNativeEndian(bytes.subspan<16, 8>());
  if (block_n > kMaxRules || allow_n > kMaxRules ||
      bytes.size() != kHeaderBytes + 8 * (block_n + allow_n)) {
    return std::nullopt;
  }
  base::span<const uint8_t> body = bytes.subspan(kHeaderBytes);
  return TrackerIndex(body.first(8 * block_n), block_n,
                      body.subspan(8 * block_n), allow_n);
}

TrackerIndex::TrackerIndex(base::span<const uint8_t> block,
                           size_t block_count,
                           base::span<const uint8_t> allow,
                           size_t allow_count)
    : block_(block),
      block_count_(block_count),
      allow_(allow),
      allow_count_(allow_count) {}

// static
bool TrackerIndex::Contains(base::span<const uint8_t> hashes,
                            size_t count,
                            uint64_t hash) {
  size_t lo = 0, hi = count;
  while (lo < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    const uint64_t v =
        base::U64FromNativeEndian(hashes.subspan(8 * mid).first<8>());
    if (v == hash) return true;
    if (v < hash) lo = mid + 1;
    else hi = mid;
  }
  return false;
}

bool TrackerIndex::BlocksHost(std::string_view host) const {
  if (host.ends_with('.')) host.remove_suffix(1);
  bool blocked = false;
  // a.b.tracker.com, b.tracker.com, tracker.com (not the bare TLD).
  while (host.find('.') != std::string_view::npos) {
    const uint64_t h = HashDomain(host);
    if (Contains(allow_, allow_count_, h)) return false;
    blocked = blocked || Contains(block_, block_count_, h);
    host.remove_prefix(host.find('.') + 1);
  }
  return blocked;
}

bool IsThirdParty(const GURL& url, const GURL& top_level) {
  if (!url.is_valid() || !top_level.is_valid()) return false;
  if (!url.SchemeIsHTTPOrHTTPS() && !url.SchemeIsWSOrWSS()) return false;
  return !net::registry_controlled_domains::SameDomainOrHost(
      url, top_level,
      net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
}

}  // namespace velocity
