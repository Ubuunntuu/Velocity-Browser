#include "velocity/common/threat_index.h"

#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "components/subresource_filter/core/common/first_party_origin.h"
#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "components/subresource_filter/core/common/load_policy.h"
#include "components/subresource_filter/tools/rule_parser/rule_parser.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "velocity/common/ad_index.h"

namespace velocity {

namespace {

bool IsBareHostname(std::string_view line) {
  if (line.find('.') == std::string_view::npos || line.starts_with('.') ||
      line.ends_with('.')) {
    return false;
  }
  for (char c : line) {
    if (!base::IsAsciiAlphaNumeric(c) && c != '.' && c != '-' && c != '_')
      return false;
  }
  return true;
}

}  // namespace

std::optional<std::string> ThreatRuleFrom(std::string_view line,
                                          bool documents_only) {
  line = base::TrimWhitespaceASCII(line, base::TRIM_ALL);
  if (line.empty() || line.starts_with('!') || line.starts_with('[') ||
      line.starts_with('#') || line.find("##") != std::string_view::npos ||
      line.find("#@#") != std::string_view::npos ||
      line.find("#?#") != std::string_view::npos ||
      line.find("#$#") != std::string_view::npos) {
    return std::nullopt;
  }
  if (IsBareHostname(line)) {
    if (documents_only) return std::nullopt;
    return "||" + base::ToLowerASCII(line) + "^$subdocument";
  }
  std::string_view pattern = line;
  std::string_view options;
  if (const size_t dollar = line.rfind('$'); dollar != std::string_view::npos &&
                                             line.substr(dollar).find('/') ==
                                                 std::string_view::npos) {
    pattern = line.substr(0, dollar);
    options = line.substr(dollar + 1);
  }
  // Only anchored rules ("||host...", "|https://..."): an unanchored
  // substring from a list ("login", "localhost") could flag ordinary sites.
  std::string_view body =
      pattern.starts_with("@@") ? pattern.substr(2) : pattern;
  if (!body.starts_with('|') || body == "|" || body == "||" ||
      body.starts_with("||*") || body.starts_with("||^")) {
    return std::nullopt;
  }
  bool documents = false;
  bool match_case = false;
  for (std::string_view opt : base::SplitStringPiece(
           options, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (opt == "doc" || opt == "document" || opt == "all") {
      documents = true;
    } else if (opt == "match-case") {
      match_case = true;
    } else if (opt == "important") {
      // Ordinary rule here.
    } else {
      return std::nullopt;  // narrowed or unsupported: skip
    }
  }
  if (documents_only && !documents) return std::nullopt;
  std::string rule(pattern);
  rule += match_case ? "$subdocument,match-case" : "$subdocument";
  return rule;
}

std::optional<ThreatIndex> BuildThreatIndex(std::string_view list_text,
                                            bool documents_only,
                                            size_t min_rules) {
  subresource_filter::RulesetIndexer indexer(/*ruleset_id=*/3);
  subresource_filter::RuleParser parser;
  FilterListPreprocessor preprocessor;
  size_t added = 0;
  size_t start = 0;
  while (start < list_text.size()) {
    size_t end = list_text.find('\n', start);
    if (end == std::string_view::npos) end = list_text.size();
    std::string_view raw = list_text.substr(start, end - start);
    start = end + 1;
    if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
    if (raw.empty() || !preprocessor.Accept(raw)) continue;
    std::optional<std::string> rule = ThreatRuleFrom(raw, documents_only);
    if (!rule) continue;
    if (parser.Parse(*rule) == url_pattern_index::proto::RULE_TYPE_URL &&
        indexer.AddUrlRule(parser.url_rule().ToProtobuf())) {
      ++added;
    }
  }
  if (added < min_rules) return std::nullopt;
  indexer.Finish();
  ThreatIndex index;
  index.data.assign(indexer.data().begin(), indexer.data().end());
  index.rules = added;
  return index;
}

bool IsThreatUrl(const subresource_filter::IndexedRulesetMatcher& matcher,
                 const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) return false;
  return matcher.GetLoadPolicyForResourceLoad(
             url, subresource_filter::FirstPartyOrigin(url::Origin()),
             url_pattern_index::proto::ELEMENT_TYPE_SUBDOCUMENT,
             /*disable_generic_rules=*/false,
             /*out_rule=*/nullptr) == subresource_filter::LoadPolicy::DISALLOW;
}

}  // namespace velocity
