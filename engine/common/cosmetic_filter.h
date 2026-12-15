#ifndef VELOCITY_COMMON_COSMETIC_FILTER_H_
#define VELOCITY_COMMON_COSMETIC_FILTER_H_

#include <memory>
#include <string>
#include <string_view>

#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "url/origin.h"

#include "velocity/common/ad_index.h"

class GURL;
namespace subresource_filter {
class IndexedRulesetMatcher;
}

namespace velocity {

// Element hiding (EasyList "##" rules) for one document. Like uBlock
// Origin, it never applies the whole generic list: the site's own rules go
// in at once, and generic rules only for the classes and ids the page
// actually uses (fed in as the page is scanned). Output is CSS that hides
// the matched elements; every selector is its own rule, so one selector
// Blink can't parse never disables the others.
// Single-threaded (one per document); `index` must outlive it.
class CosmeticFilter {
 public:
  // `document_url`/`parent_origin` (the embedding frame's origin, or the
  // document's own for a top-level page) decide $elemhide/$generichide/
  // $document exceptions.
  CosmeticFilter(const AdIndexView& index,
                 const GURL& document_url,
                 const url::Origin& parent_origin);
  ~CosmeticFilter();
  CosmeticFilter(const CosmeticFilter&) = delete;
  CosmeticFilter& operator=(const CosmeticFilter&) = delete;

  // False when an exception turns element hiding off for this document.
  bool enabled() const { return enabled_; }
  // False when generic rules are off ($generichide), so scanning the page
  // for names is pointless.
  bool generic_enabled() const { return generic_; }

  // CSS for the site-specific rules (empty if none). Call once.
  std::string SiteCss();

  // CSS for generic rules anchored on these class / id names that haven't
  // been returned before (empty if none).
  std::string CssForNames(base::span<const std::string> classes,
                          base::span<const std::string> ids);

  // Names already looked up (so callers can skip them cheaply).
  bool AlreadyChecked(std::string_view name_with_prefix) const {
    return checked_.contains(name_with_prefix);
  }

 private:
  void Append(std::string_view selector, std::string& css);

  std::unique_ptr<subresource_filter::IndexedRulesetMatcher> matcher_;
  std::unique_ptr<subresource_filter::IndexedRulesetMatcher> exceptions_;
  url::Origin origin_;
  bool enabled_ = true;
  bool generic_ = true;
  base::flat_set<std::string, std::less<>> checked_;  // ".ad", "#banner"
  base::flat_set<std::string, std::less<>> emitted_;  // selectors
};

}  // namespace velocity

#endif  // VELOCITY_COMMON_COSMETIC_FILTER_H_
