#ifndef VELOCITY_COMMON_AD_INDEX_H_
#define VELOCITY_COMMON_AD_INDEX_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/memory/raw_span.h"
#include "components/url_pattern_index/proto/rules.pb.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"

class GURL;
namespace subresource_filter {
class IndexedRulesetMatcher;
}
namespace url {
class Origin;
}

// Ad blocking: EasyList, parsed with Chromium's filter-list parser and
// indexed/matched with //components/subresource_filter's core (the same
// engine Chrome uses for its ad filtering), so full Adblock syntax works:
// paths, wildcards, $third-party, $script/$image/..., $domain=, @@
// exceptions. Pure functions; the browser builds, renderers match.
namespace velocity {

struct AdIndex {
  std::vector<uint8_t> data;  // flat::IndexedRuleset
  int checksum = 0;
  // A second IndexedRuleset with only the $elemhide / $generichide
  // exceptions, which the main one drops. Stored there as $document /
  // $genericblock activations (the types the index does keep); read it
  // only through CosmeticFilter.
  std::vector<uint8_t> hide_exceptions;
  int hide_checksum = 0;
  // Scriptlet rules (scriptlets.h), serialized.
  std::string scriptlets;
  size_t url_rules = 0;
  size_t style_rules = 0;  // element hiding (##) rules
  size_t scriptlet_rules = 0;
};

// uBlock Origin's "!#if cond" / "!#else" / "!#endif" blocks. VELOCITY
// counts as desktop Chromium (not an extension); other conditions are
// false. Feed it every line in order.
class FilterListPreprocessor {
 public:
  FilterListPreprocessor();
  ~FilterListPreprocessor();
  // Whether `line` is content to use (false for directives and for lines
  // in a block whose condition doesn't hold).
  bool Accept(std::string_view line);

 private:
  bool Active() const;
  static bool Eval(std::string_view cond);
  std::vector<bool> stack_;
};

// Parses and indexes filter lists: URL rules, and element-hiding rules
// (##, #@#) that are plain CSS and cheap enough to apply (anchored on a
// class or id unless site-specific). Null if there are fewer than
// `min_rules` usable URL rules in total (a broken or truncated download).
std::optional<AdIndex> BuildAdIndex(base::span<const std::string_view> lists,
                                    size_t min_rules);
std::optional<AdIndex> BuildAdIndex(std::string_view list_text,
                                    size_t min_rules);

// Everything in one buffer (what is shared with page processes):
// [u64 size of main][u64 size of hide][main][hide][scriptlets].
struct AdIndexView {
  base::raw_span<const uint8_t> main;
  base::raw_span<const uint8_t> hide_exceptions;
  std::string_view scriptlets;
};
std::vector<uint8_t> PackAdIndex(const AdIndex& index);
std::optional<AdIndexView> UnpackAdIndex(base::span<const uint8_t> packed);

// The on-disk cache of an index, so a launch doesn't re-parse the lists:
// header (magic, format version, checksum, `lists_hash`, rule counts) +
// data. Parse returns null for anything stale, foreign or corrupt.
uint64_t HashAdLists(base::span<const std::string_view> lists);
std::vector<uint8_t> SerializeAdIndexCache(const AdIndex& index,
                                           uint64_t lists_hash);
std::optional<AdIndex> ParseAdIndexCache(base::span<const uint8_t> file,
                                         uint64_t lists_hash);

url_pattern_index::proto::ElementType AdElementTypeFor(
    network::mojom::RequestDestination destination);

// Whether a request for `url` of `type` made by a document from
// `document_origin` is an ad (and not exempted by an @@ rule).
bool IsAdRequest(const subresource_filter::IndexedRulesetMatcher& matcher,
                 const GURL& url,
                 const url::Origin& document_origin,
                 url_pattern_index::proto::ElementType type);

}  // namespace velocity

#endif  // VELOCITY_COMMON_AD_INDEX_H_
