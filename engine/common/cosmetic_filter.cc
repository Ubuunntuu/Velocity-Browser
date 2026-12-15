#include "velocity/common/cosmetic_filter.h"

#include <vector>

#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "url/gurl.h"

namespace velocity {

namespace {
namespace p = url_pattern_index::proto;

// A selector from a filter list must not be able to close the rule and
// inject other CSS ("a{} body{display:none}"), and must stay one line.
bool IsSafeSelector(std::string_view selector) {
  return !selector.empty() && selector.size() < 4096 && selector[0] != '@' &&
         selector.find_first_of("{}\n\r") == std::string_view::npos &&
         selector.find("/*") == std::string_view::npos;
}

}  // namespace

CosmeticFilter::CosmeticFilter(const AdIndexView& index,
                               const GURL& document_url,
                               const url::Origin& parent_origin)
    : matcher_(std::make_unique<subresource_filter::IndexedRulesetMatcher>(
          index.main)),
      origin_(url::Origin::Create(document_url)) {
  if (!index.hide_exceptions.empty()) {
    exceptions_ = std::make_unique<subresource_filter::IndexedRulesetMatcher>(
        index.hide_exceptions);
  }
  auto off = [&](const subresource_filter::IndexedRulesetMatcher* m,
                 p::ActivationType type) {
    return m && m->ShouldDisableFilteringForDocument(document_url,
                                                     parent_origin, type);
  };
  // @@...$document turns off everything; in `exceptions_`, DOCUMENT means
  // $elemhide and GENERICBLOCK means $generichide (ad_index.h).
  enabled_ = !off(matcher_.get(), p::ACTIVATION_TYPE_DOCUMENT) &&
             !off(exceptions_.get(), p::ACTIVATION_TYPE_DOCUMENT);
  generic_ =
      enabled_ && !off(exceptions_.get(), p::ACTIVATION_TYPE_GENERICBLOCK);
}

CosmeticFilter::~CosmeticFilter() = default;

void CosmeticFilter::Append(std::string_view selector, std::string& css) {
  if (!IsSafeSelector(selector) || emitted_.contains(selector)) return;
  emitted_.emplace(selector);
  css.append(selector);
  css.append("{display:none!important}\n");
}

std::string CosmeticFilter::SiteCss() {
  std::string css;
  if (!enabled_) return css;
  std::vector<std::string_view> selectors;
  matcher_->GetDomainSelectors(origin_, selectors);
  for (std::string_view s : selectors) Append(s, css);
  return css;
}

std::string CosmeticFilter::CssForNames(base::span<const std::string> classes,
                                        base::span<const std::string> ids) {
  std::string css;
  if (!generic_) return css;
  std::vector<std::string_view> selectors;
  auto look_up = [&](const std::string& name, char prefix, bool is_class) {
    if (name.empty() || name.size() > 256) return;
    std::string key = prefix + name;
    if (checked_.contains(key)) return;
    const uint32_t hash = subresource_filter::GetStyleRuleHash(name);
    if (matcher_->MaybeHasStyleRule(hash)) {
      if (is_class) {
        matcher_->GetSelectorsByClass(origin_, name, hash, selectors);
      } else {
        matcher_->GetSelectorsById(origin_, name, hash, selectors);
      }
    }
    checked_.insert(std::move(key));
  };
  for (const std::string& c : classes) look_up(c, '.', true);
  for (const std::string& i : ids) look_up(i, '#', false);
  for (std::string_view s : selectors) Append(s, css);
  return css;
}

}  // namespace velocity
