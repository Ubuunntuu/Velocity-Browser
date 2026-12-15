#include "velocity/common/ad_index.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/containers/span_reader.h"
#include "base/containers/span_writer.h"
#include "base/strings/string_view_util.h"
#include "base/numerics/byte_conversions.h"
#include "components/subresource_filter/core/common/first_party_origin.h"
#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "components/subresource_filter/core/common/load_policy.h"
#include "components/subresource_filter/tools/rule_parser/rule_parser.h"
#include "crypto/hash.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "velocity/common/scriptlets.h"

namespace velocity {

namespace {

constexpr uint32_t kMagic = 0x33444156;  // "VAD3"


}  // namespace

namespace {

// Cosmetic selectors Blink can't use as plain CSS: uBlock Origin's
// procedural operators and scriptlets (+js(...), handled separately).
bool IsPlainCssSelector(std::string_view selector) {
  static constexpr std::string_view kProcedural[] = {
      ":has-text(",   ":-abp-",          ":upward(",      ":remove(",
      ":style(",      ":matches-css",    ":xpath(",       ":min-text-length(",
      ":watch-attr(", ":others(",        ":matches-path(", ":matches-attr(",
      ":matches-prop(", ":remove-attr(", ":remove-class(", ":matches-media(",
      ":if(",         ":if-not(",        ":nth-ancestor("};
  if (selector.starts_with("+js(") || selector.starts_with("^")) return false;
  for (std::string_view op : kProcedural) {
    if (selector.find(op) != std::string_view::npos) return false;
  }
  return true;
}

// uBlock Origin list syntax -> what Chromium's parser understands.
// Returns the line to parse (possibly rewritten), or nullopt to skip it.
// Aliases are translated; options VELOCITY can't honour (redirects,
// parameter removal, response rewriting, ...) drop the whole rule rather
// than applying it in a different, possibly page-breaking, way.
std::optional<std::string> NormalizeRule(std::string_view line) {
  const size_t dollar = line.rfind('$');
  // Cosmetic rules and rules without options pass through.
  if (dollar == std::string_view::npos || line.find("##") != std::string_view::npos ||
      line.find("#@#") != std::string_view::npos) {
    return std::string(line);
  }
  std::string_view options = line.substr(dollar + 1);
  if (options.empty() || options.find('/') != std::string_view::npos)
    return std::string(line);  // a "$" inside a regex, not options
  std::string out(line.substr(0, dollar));
  std::string kept;
  size_t start = 0;
  while (start <= options.size()) {
    size_t end = options.find(',', start);
    if (end == std::string_view::npos) end = options.size();
    std::string_view opt = options.substr(start, end - start);
    start = end + 1;
    if (opt.empty()) continue;
    const bool negated = opt[0] == '~';
    std::string_view name = negated ? opt.substr(1) : opt;
    std::string_view value;
    if (size_t eq = name.find('='); eq != std::string_view::npos) {
      value = name.substr(eq + 1);
      name = name.substr(0, eq);
    }
    static constexpr std::pair<std::string_view, std::string_view> kAliases[] = {
        {"3p", "third-party"},    {"xhr", "xmlhttprequest"},
        {"frame", "subdocument"}, {"css", "stylesheet"},
        {"ghide", "generichide"}, {"ehide", "elemhide"},
        {"doc", "document"},      {"from", "domain"}};
    static constexpr std::string_view kSkipRule[] = {
        "redirect", "redirect-rule", "removeparam", "urlskip", "replace",
        "csp",      "header",        "permissions", "method",  "to",
        "denyallow", "ipaddress",    "popup",       "popunder", "uritransform",
        "urltransform", "strict1p",  "strict3p",    "badfilter", "empty",
        "mp4",      "inline-script", "inline-font", "cname",   "specifichide",
        "shide",    "reason"};
    std::string translated;
    if (name == "1p" || name == "first-party") {
      translated = negated ? "third-party" : "~third-party";
    } else if (name == "important" || name == "all") {
      continue;  // block as an ordinary rule / any resource type
    } else if (std::ranges::find(kSkipRule, name) != std::end(kSkipRule)) {
      return std::nullopt;
    } else {
      std::string_view canonical = name;
      for (const auto& [alias, real] : kAliases) {
        if (name == alias) canonical = real;
      }
      translated = std::string(negated ? "~" : "") + std::string(canonical);
      if (!value.empty()) translated += "=" + std::string(value);
    }
    if (!kept.empty()) kept += ',';
    kept += translated;
  }
  if (!kept.empty()) out += "$" + kept;
  return out;
}

}  // namespace

FilterListPreprocessor::FilterListPreprocessor() = default;
FilterListPreprocessor::~FilterListPreprocessor() = default;

bool FilterListPreprocessor::Accept(std::string_view line) {
  if (line.starts_with("!#if ")) {
    std::string_view cond = line.substr(5);
    while (!cond.empty() && cond.back() == ' ') cond.remove_suffix(1);
    stack_.push_back(Active() && Eval(cond));
    return false;
  }
  if (line.starts_with("!#else")) {
    if (!stack_.empty()) {
      const bool was = stack_.back();
      stack_.pop_back();
      stack_.push_back(Active() && !was);
    }
    return false;
  }
  if (line.starts_with("!#endif")) {
    if (!stack_.empty()) stack_.pop_back();
    return false;
  }
  return Active();
}

bool FilterListPreprocessor::Active() const {
  return std::ranges::all_of(stack_, [](bool b) { return b; });
}

// static
bool FilterListPreprocessor::Eval(std::string_view cond) {
  const bool negated = cond.starts_with('!');
  if (negated) cond.remove_prefix(1);
  // Compound conditions (&&, ||) are rare: treated as false.
  const bool value = cond == "env_chromium";
  return negated ? !value : value;
}

std::optional<AdIndex> BuildAdIndex(std::string_view list_text,
                                    size_t min_rules) {
  const std::string_view lists[] = {list_text};
  return BuildAdIndex(lists, min_rules);
}

std::optional<AdIndex> BuildAdIndex(base::span<const std::string_view> lists,
                                    size_t min_rules) {
  namespace p = url_pattern_index::proto;
  subresource_filter::RulesetIndexer indexer(/*ruleset_id=*/1);
  // $elemhide / $generichide exceptions, which the main index can't hold
  // (see AdIndex::hide_exceptions).
  subresource_filter::RulesetIndexer hide_indexer(/*ruleset_id=*/2);
  subresource_filter::RuleParser parser;
  // The style indexer needs site-specific rules before generic ones.
  std::vector<url_pattern_index::proto::StyleRule> specific_styles;
  std::vector<url_pattern_index::proto::StyleRule> generic_styles;
  std::vector<ScriptletRule> scriptlets;
  size_t added = 0;
  for (std::string_view list_text : lists) {
    FilterListPreprocessor preprocessor;
    size_t start = 0;
    while (start < list_text.size()) {
      size_t end = list_text.find('\n', start);
      if (end == std::string_view::npos) end = list_text.size();
      std::string_view raw = list_text.substr(start, end - start);
      start = end + 1;
      if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
      if (raw.empty() || !preprocessor.Accept(raw) || raw[0] == '!' ||
          raw[0] == '[') {
        continue;
      }
      if (raw.find("+js(") != std::string_view::npos) {
        if (std::optional<ScriptletRule> rule = ParseScriptletRule(raw))
          scriptlets.push_back(std::move(*rule));
        continue;  // never as CSS
      }
      std::optional<std::string> line = NormalizeRule(raw);
      if (!line) continue;
      switch (parser.Parse(*line)) {
        case url_pattern_index::proto::RULE_TYPE_URL: {
          p::UrlRule rule = parser.url_rule().ToProtobuf();
          const int hide = rule.activation_types() &
                           (p::ACTIVATION_TYPE_ELEMHIDE |
                            p::ACTIVATION_TYPE_GENERICHIDE);
          if (hide && rule.semantics() == p::RULE_SEMANTICS_ALLOWLIST) {
            p::UrlRule mapped = rule;
            mapped.set_activation_types(
                ((hide & p::ACTIVATION_TYPE_ELEMHIDE)
                     ? p::ACTIVATION_TYPE_DOCUMENT : 0) |
                ((hide & p::ACTIVATION_TYPE_GENERICHIDE)
                     ? p::ACTIVATION_TYPE_GENERICBLOCK : 0));
            hide_indexer.AddUrlRule(mapped);
          }
          if (indexer.AddUrlRule(rule)) ++added;
          break;
        }
        case url_pattern_index::proto::RULE_TYPE_STYLE: {
          const subresource_filter::StyleRule& rule = parser.style_rule();
          if (!IsPlainCssSelector(rule.selector)) break;
          const bool site_specific = !rule.domains.empty();
          std::vector<std::string> classes, ids;
          if (!rule.is_allowlist &&
              !subresource_filter::GetAnchorsIfSupported(
                  rule.selector, site_specific, classes, ids)) {
            break;  // too expensive to apply everywhere
          }
          url_pattern_index::proto::StyleRule proto = rule.ToProtobuf();
          for (std::string& c : classes) proto.add_classes(std::move(c));
          for (std::string& i : ids) proto.add_ids(std::move(i));
          (site_specific ? specific_styles : generic_styles)
              .push_back(std::move(proto));
          break;
        }
        default:
          break;
      }
    }
  }
  if (added < min_rules) return std::nullopt;
  size_t styles = 0;
  for (auto* group : {&specific_styles, &generic_styles}) {
    for (const auto& rule : *group) {
      if (indexer.AddStyleRuleFromProto(rule)) ++styles;
    }
  }
  indexer.Finish();
  hide_indexer.Finish();
  AdIndex index;
  index.data.assign(indexer.data().begin(), indexer.data().end());
  index.checksum = indexer.GetChecksum();
  index.hide_exceptions.assign(hide_indexer.data().begin(),
                               hide_indexer.data().end());
  index.hide_checksum = hide_indexer.GetChecksum();
  index.scriptlets = SerializeScriptlets(scriptlets);
  index.scriptlet_rules = scriptlets.size();
  index.url_rules = added;
  index.style_rules = styles;
  return index;
}

std::vector<uint8_t> PackAdIndex(const AdIndex& index) {
  std::vector<uint8_t> out(8 + 8 + index.data.size() +
                           index.hide_exceptions.size() +
                           index.scriptlets.size());
  base::SpanWriter<uint8_t> w{base::span<uint8_t>(out)};
  w.WriteU64LittleEndian(index.data.size());
  w.WriteU64LittleEndian(index.hide_exceptions.size());
  w.Write(base::span(index.data));
  w.Write(base::span(index.hide_exceptions));
  w.Write(base::as_byte_span(index.scriptlets));
  return out;
}

std::optional<AdIndexView> UnpackAdIndex(base::span<const uint8_t> packed) {
  base::SpanReader r(packed);
  uint64_t main_size = 0, hide_size = 0;
  if (!r.ReadU64LittleEndian(main_size) || !r.ReadU64LittleEndian(hide_size) ||
      main_size > r.remaining() || hide_size > r.remaining() - main_size) {
    return std::nullopt;
  }
  AdIndexView view;
  view.main = *r.Read(static_cast<size_t>(main_size));
  view.hide_exceptions = *r.Read(static_cast<size_t>(hide_size));
  view.scriptlets = base::as_string_view(r.remaining_span());
  return view;
}

uint64_t HashAdLists(base::span<const std::string_view> lists) {
  crypto::hash::Hasher hasher(crypto::hash::kSha256);
  for (std::string_view list : lists) {
    const uint64_t size = list.size();  // so "ab"+"c" != "a"+"bc"
    hasher.Update(base::byte_span_from_ref(size));
    hasher.Update(base::as_byte_span(list));
  }
  std::array<uint8_t, crypto::hash::kSha256Size> digest;
  hasher.Finish(digest);
  return base::U64FromLittleEndian(base::span(digest).first<8>());
}

std::vector<uint8_t> SerializeAdIndexCache(const AdIndex& index,
                                           uint64_t lists_hash) {
  const std::vector<uint8_t> packed = PackAdIndex(index);
  std::vector<uint8_t> out(4 + 4 + 4 + 4 + 8 + 8 + 8 + packed.size());
  base::SpanWriter<uint8_t> w{base::span<uint8_t>(out)};
  w.WriteU32LittleEndian(kMagic);
  w.WriteU32LittleEndian(static_cast<uint32_t>(
      subresource_filter::RulesetIndexer::kIndexedFormatVersion));
  w.WriteU32LittleEndian(static_cast<uint32_t>(index.checksum));
  w.WriteU32LittleEndian(static_cast<uint32_t>(index.hide_checksum));
  w.WriteU64LittleEndian(lists_hash);
  w.WriteU64LittleEndian(index.url_rules);
  w.WriteU64LittleEndian(index.style_rules);
  w.Write(base::span(packed));
  return out;
}

std::optional<AdIndex> ParseAdIndexCache(base::span<const uint8_t> file,
                                         uint64_t lists_hash) {
  base::SpanReader r(file);
  uint32_t magic = 0, version = 0, checksum = 0, hide_checksum = 0;
  uint64_t hash = 0, rules = 0, styles = 0;
  if (!r.ReadU32LittleEndian(magic) || magic != kMagic ||
      !r.ReadU32LittleEndian(version) ||
      version != static_cast<uint32_t>(
                     subresource_filter::RulesetIndexer::kIndexedFormatVersion) ||
      !r.ReadU32LittleEndian(checksum) ||
      !r.ReadU32LittleEndian(hide_checksum) || !r.ReadU64LittleEndian(hash) ||
      hash != lists_hash || !r.ReadU64LittleEndian(rules) ||
      !r.ReadU64LittleEndian(styles)) {
    return std::nullopt;
  }
  std::optional<AdIndexView> view = UnpackAdIndex(r.remaining_span());
  if (!view || view->main.empty() ||
      !subresource_filter::IndexedRulesetMatcher::Verify(
          view->main, static_cast<int>(checksum), "Velocity") ||
      !subresource_filter::IndexedRulesetMatcher::Verify(
          view->hide_exceptions, static_cast<int>(hide_checksum),
          "Velocity")) {
    return std::nullopt;
  }
  AdIndex index;
  index.data.assign(view->main.begin(), view->main.end());
  index.checksum = static_cast<int>(checksum);
  index.hide_exceptions.assign(view->hide_exceptions.begin(),
                               view->hide_exceptions.end());
  index.hide_checksum = static_cast<int>(hide_checksum);
  index.scriptlets = std::string(view->scriptlets);
  index.scriptlet_rules = static_cast<size_t>(
      std::ranges::count(index.scriptlets, '\n'));
  index.url_rules = rules;
  index.style_rules = styles;
  return index;
}

url_pattern_index::proto::ElementType AdElementTypeFor(
    network::mojom::RequestDestination d) {
  using network::mojom::RequestDestination;
  namespace p = url_pattern_index::proto;
  switch (d) {
    case RequestDestination::kScript:
    case RequestDestination::kWorker:
    case RequestDestination::kSharedWorker:
    case RequestDestination::kServiceWorker:
      return p::ELEMENT_TYPE_SCRIPT;
    case RequestDestination::kImage:
      return p::ELEMENT_TYPE_IMAGE;
    case RequestDestination::kStyle:
      return p::ELEMENT_TYPE_STYLESHEET;
    case RequestDestination::kFont:
      return p::ELEMENT_TYPE_FONT;
    case RequestDestination::kAudio:
    case RequestDestination::kVideo:
    case RequestDestination::kTrack:
      return p::ELEMENT_TYPE_MEDIA;
    case RequestDestination::kIframe:
    case RequestDestination::kFrame:
    case RequestDestination::kFencedframe:
      return p::ELEMENT_TYPE_SUBDOCUMENT;
    case RequestDestination::kEmpty:  // fetch(), XHR, sendBeacon
      return p::ELEMENT_TYPE_XMLHTTPREQUEST;
    case RequestDestination::kObject:
    case RequestDestination::kEmbed:
      return p::ELEMENT_TYPE_OBJECT;
    default:
      return p::ELEMENT_TYPE_OTHER;
  }
}

bool IsAdRequest(const subresource_filter::IndexedRulesetMatcher& matcher,
                 const GURL& url,
                 const url::Origin& document_origin,
                 url_pattern_index::proto::ElementType type) {
  return matcher.GetLoadPolicyForResourceLoad(
             url, subresource_filter::FirstPartyOrigin(document_origin), type,
             /*disable_generic_rules=*/false,
             /*out_rule=*/nullptr) == subresource_filter::LoadPolicy::DISALLOW;
}

}  // namespace velocity
