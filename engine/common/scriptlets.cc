#include "velocity/common/scriptlets.h"

#include <algorithm>
#include <utility>

#include "base/containers/fixed_flat_map.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"

namespace velocity {

namespace {

constexpr auto kNames = base::MakeFixedFlatMap<std::string_view,
                                               std::string_view>({
    {"abort-current-script", "abort-current-script"},
    {"abort-current-inline-script", "abort-current-script"},
    {"abort-on-property-read", "abort-on-property-read"},
    {"abort-on-property-write", "abort-on-property-write"},
    {"acis", "abort-current-script"},
    {"acs", "abort-current-script"},
    {"addEventListener-defuser", "addEventListener-defuser"},
    {"aeld", "addEventListener-defuser"},
    {"aopr", "abort-on-property-read"},
    {"aopw", "abort-on-property-write"},
    {"cookie-remover", "remove-cookie"},
    {"json-prune", "json-prune"},
    {"no-fetch-if", "no-fetch-if"},
    {"no-setInterval-if", "no-setInterval-if"},
    {"no-setTimeout-if", "no-setTimeout-if"},
    {"no-window-open-if", "no-window-open-if"},
    {"no-xhr-if", "no-xhr-if"},
    {"noeval", "noeval"},
    {"nosiif", "no-setInterval-if"},
    {"nostif", "no-setTimeout-if"},
    {"nowoif", "no-window-open-if"},
    {"prevent-addEventListener", "addEventListener-defuser"},
    {"prevent-fetch", "no-fetch-if"},
    {"prevent-setInterval", "no-setInterval-if"},
    {"prevent-setTimeout", "no-setTimeout-if"},
    {"prevent-window-open", "no-window-open-if"},
    {"prevent-xhr", "no-xhr-if"},
    {"ra", "remove-attr"},
    {"rc", "remove-class"},
    {"remove-attr", "remove-attr"},
    {"remove-class", "remove-class"},
    {"remove-cookie", "remove-cookie"},
    {"remove-node-text", "remove-node-text"},
    {"rmnt", "remove-node-text"},
    {"set", "set-constant"},
    {"set-constant", "set-constant"},
    {"set-local-storage-item", "set-local-storage-item"},
    {"setInterval-defuser", "no-setInterval-if"},
    {"setTimeout-defuser", "no-setTimeout-if"},
    {"window.open-defuser", "no-window-open-if"},
});

constexpr size_t kMaxArgs = 8;
constexpr size_t kMaxArgSize = 1024;

// "a, b\, c, 'd'" -> {"a", "b, c", "d"}.
std::optional<std::vector<std::string>> SplitArgs(std::string_view body) {
  std::vector<std::string> out;
  std::string current;
  for (size_t i = 0; i < body.size(); ++i) {
    const char c = body[i];
    if (c == '\\' && i + 1 < body.size() && body[i + 1] == ',') {
      current += ',';
      ++i;
    } else if (c == ',') {
      out.push_back(std::move(current));
      current.clear();
    } else {
      current += c;
    }
  }
  out.push_back(std::move(current));
  for (std::string& arg : out) {
    arg = std::string(base::TrimWhitespaceASCII(arg, base::TRIM_ALL));
    if (arg.size() >= 2 && (arg.front() == '\'' || arg.front() == '"' ||
                            arg.front() == '`') &&
        arg.back() == arg.front()) {
      arg = arg.substr(1, arg.size() - 2);
    }
    if (arg.size() > kMaxArgSize ||
        arg.find_first_of("\t\n\r") != std::string::npos) {
      return std::nullopt;
    }
  }
  if (out.size() > kMaxArgs + 1) return std::nullopt;
  return out;
}

// Splits "a.com,~b.com" into the rule's include / exclude lists.
bool ParseDomains(std::string_view text, ScriptletRule& rule) {
  for (std::string_view d : base::SplitStringPiece(
           text, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (d.find_first_of("/\t ") != std::string_view::npos) return false;
    if (d.starts_with('~')) {
      if (d.size() > 1) rule.exclude.emplace_back(d.substr(1));
    } else {
      rule.include.emplace_back(d);
    }
  }
  return true;
}

constexpr std::string_view kProceduralOps[] = {
    ":has-text(",   ":-abp-contains(", ":-abp-has(",       ":upward(",
    ":nth-ancestor(", ":remove(",      ":style(",          ":matches-css(",
    ":matches-css-before(", ":matches-css-after(", ":xpath(",
    ":min-text-length(", ":watch-attr(", ":matches-path(", ":matches-attr(",
    ":remove-attr(", ":remove-class(", ":matches-media(",  ":if(",
    ":if-not(",
    // Recognized but not supported (such rules are dropped):
    ":others(", ":matches-prop(", ":-abp-properties(", ":shadow("};
constexpr std::string_view kUnsupportedOps[] = {
    ":others(", ":matches-prop(", ":-abp-properties(", ":shadow("};

// "www.example.co.uk" -> "example" (for "example.*" entities).
std::string EntityOf(std::string_view host) {
  const std::string domain =
      net::registry_controlled_domains::GetDomainAndRegistry(
          host, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  const size_t dot = domain.find('.');
  return dot == std::string::npos ? std::string() : domain.substr(0, dot);
}

// Whether `pattern` ("example.com" or "example.*") covers `host`.
bool DomainMatches(std::string_view pattern, std::string_view host) {
  if (pattern.ends_with(".*")) {
    // "example.*" matches example.com, www.example.co.uk, ...
    std::string_view name = pattern.substr(0, pattern.size() - 2);
    const std::string entity = EntityOf(host);
    if (name.find('.') == std::string_view::npos) return entity == name;
    // "sub.example.*": compare everything before the public suffix.
    return false;
  }
  return host == pattern ||
         (host.size() > pattern.size() && host.ends_with(pattern) &&
          host[host.size() - pattern.size() - 1] == '.');
}

}  // namespace

std::optional<std::string> CanonicalScriptletName(std::string_view name) {
  if (name.ends_with(".js")) name.remove_suffix(3);
  if (name.starts_with("ubo-")) name.remove_prefix(4);
  const auto it = kNames.find(name);
  if (it == kNames.end()) return std::nullopt;
  return std::string(it->second);
}

std::optional<ScriptletRule> ParseScriptletRule(std::string_view line) {
  ScriptletRule rule;
  size_t sep = line.find("##+js(");
  size_t body_start;
  if (sep != std::string_view::npos) {
    body_start = sep + 6;
  } else {
    sep = line.find("#@#+js(");
    if (sep == std::string_view::npos) return std::nullopt;
    rule.exception = true;
    body_start = sep + 7;
  }
  if (!line.ends_with(')') || body_start > line.size() - 1) return std::nullopt;
  std::string_view body = line.substr(body_start, line.size() - 1 - body_start);

  if (!ParseDomains(line.substr(0, sep), rule)) return std::nullopt;
  // Scriptlets for every site are only accepted as exceptions.
  if (rule.include.empty() && !rule.exception) return std::nullopt;

  if (base::TrimWhitespaceASCII(body, base::TRIM_ALL).empty()) {
    if (!rule.exception) return std::nullopt;
    return rule;  // "#@#+js()": no scriptlets at all on those sites
  }
  std::optional<std::vector<std::string>> parts = SplitArgs(body);
  if (!parts || parts->empty()) return std::nullopt;
  std::optional<std::string> name = CanonicalScriptletName(parts->front());
  if (!name) return std::nullopt;  // unknown or trusted-*
  rule.name = std::move(*name);
  rule.args.assign(std::make_move_iterator(parts->begin() + 1),
                   std::make_move_iterator(parts->end()));
  return rule;
}

bool IsProceduralSelector(std::string_view selector) {
  for (std::string_view op : kProceduralOps) {
    if (selector.find(op) != std::string_view::npos) return true;
  }
  return false;
}

std::optional<ScriptletRule> ParseProceduralRule(std::string_view line) {
  const size_t hash = line.find('#');
  if (hash == std::string_view::npos) return std::nullopt;
  ScriptletRule rule;
  bool extended = false;  // "#?#": always procedural syntax
  size_t sep = hash, body_start;
  std::string_view rest = line.substr(hash);
  if (rest.starts_with("##")) {
    body_start = sep + 2;
  } else if (rest.starts_with("#?#")) {
    body_start = sep + 3;
    extended = true;
  } else if (rest.starts_with("#@#")) {
    body_start = sep + 3;
    rule.exception = true;
  } else if (rest.starts_with("#@?#")) {
    body_start = sep + 4;
    rule.exception = true;
    extended = true;
  } else {
    return std::nullopt;
  }
  std::string_view selector =
      base::TrimWhitespaceASCII(line.substr(body_start), base::TRIM_ALL);
  if (selector.empty() || selector.starts_with("+js(") ||
      selector.starts_with('^') ||
      (!extended && !IsProceduralSelector(selector)) ||
      selector.size() > kMaxArgSize ||
      selector.find_first_of("\t\n\r") != std::string_view::npos) {
    return std::nullopt;
  }
  for (std::string_view op : kUnsupportedOps) {
    if (selector.find(op) != std::string_view::npos) return std::nullopt;
  }
  // :style() may only set plain values: nothing that loads a resource or
  // escapes the declaration block.
  if (size_t style = selector.find(":style("); style != std::string_view::npos) {
    const std::string lower =
        base::ToLowerASCII(selector.substr(style + 7));
    for (std::string_view bad : {"url(", "image(", "image-set(", "expression(",
                                 "@", "\\", "{", "}", "/*", "<"}) {
      if (lower.find(bad) != std::string::npos) return std::nullopt;
    }
  }
  if (!ParseDomains(line.substr(0, sep), rule)) return std::nullopt;
  if (rule.include.empty() && !rule.exception) return std::nullopt;
  rule.name = kProceduralScriptlet;
  rule.args.emplace_back(selector);
  return rule;
}

std::string SerializeScriptlets(const std::vector<ScriptletRule>& rules) {
  std::string out;
  for (const ScriptletRule& r : rules) {
    out += r.exception ? '-' : '+';
    out += '\t';
    out += base::JoinString(r.include, ",");
    out += '\t';
    out += base::JoinString(r.exclude, ",");
    out += '\t';
    out += r.name;
    for (const std::string& a : r.args) {
      out += '\t';
      out += a;
    }
    out += '\n';
  }
  return out;
}

std::vector<ScriptletRule> DeserializeScriptlets(std::string_view text) {
  std::vector<ScriptletRule> rules;
  for (std::string_view line : base::SplitStringPiece(
           text, "\n", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    std::vector<std::string_view> f = base::SplitStringPiece(
        line, "\t", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
    if (f.size() < 4 || (f[0] != "+" && f[0] != "-")) continue;
    ScriptletRule r;
    r.exception = f[0] == "-";
    for (std::string_view d : base::SplitStringPiece(
             f[1], ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
      r.include.emplace_back(d);
    }
    for (std::string_view d : base::SplitStringPiece(
             f[2], ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
      r.exclude.emplace_back(d);
    }
    r.name = std::string(f[3]);
    if (!r.name.empty() && r.name != kProceduralScriptlet &&
        !CanonicalScriptletName(r.name)) {
      continue;
    }
    for (size_t i = 4; i < f.size(); ++i) r.args.emplace_back(f[i]);
    rules.push_back(std::move(r));
  }
  return rules;
}

ScriptletTable::ScriptletTable(std::vector<ScriptletRule> rules)
    : rules_(std::move(rules)) {
  for (size_t i = 0; i < rules_.size(); ++i) {
    const ScriptletRule& r = rules_[i];
    if (r.include.empty()) {
      by_domain_[""].push_back(i);  // generic (exceptions only)
      continue;
    }
    for (const std::string& d : r.include) {
      by_domain_[d.ends_with(".*") ? d.substr(0, d.size() - 2) : d]
          .push_back(i);
    }
  }
}

ScriptletTable::~ScriptletTable() = default;

bool ScriptletTable::Applies(const ScriptletRule& rule,
                             std::string_view host) const {
  for (const std::string& ex : rule.exclude) {
    if (DomainMatches(ex, host)) return false;
  }
  if (rule.include.empty()) return true;
  return std::ranges::any_of(rule.include, [&](const std::string& d) {
    return DomainMatches(d, host);
  });
}

std::vector<std::vector<std::string>> ScriptletTable::ForHost(
    std::string_view host) const {
  // Candidate rules: every parent domain of `host`, its entity, generic.
  std::vector<size_t> candidates;
  auto add = [&](const std::string& key) {
    auto it = by_domain_.find(key);
    if (it != by_domain_.end())
      candidates.insert(candidates.end(), it->second.begin(), it->second.end());
  };
  std::string_view h = host;
  while (!h.empty()) {
    add(std::string(h));
    const size_t dot = h.find('.');
    if (dot == std::string_view::npos) break;
    h.remove_prefix(dot + 1);
  }
  if (const std::string entity = EntityOf(host); !entity.empty()) add(entity);
  add("");
  std::ranges::sort(candidates);
  candidates.erase(std::unique(candidates.begin(), candidates.end()),
                   candidates.end());

  std::vector<const ScriptletRule*> apply;
  std::vector<const ScriptletRule*> exceptions;
  for (size_t i : candidates) {
    const ScriptletRule& r = rules_[i];
    if (!Applies(r, host)) continue;
    (r.exception ? exceptions : apply).push_back(&r);
  }
  std::vector<std::vector<std::string>> out;
  for (const ScriptletRule* r : apply) {
    const bool excepted =
        std::ranges::any_of(exceptions, [&](const ScriptletRule* e) {
          return e->name.empty() || (e->name == r->name && e->args == r->args);
        });
    if (excepted) continue;
    std::vector<std::string> call = {r->name};
    call.insert(call.end(), r->args.begin(), r->args.end());
    if (std::ranges::find(out, call) == out.end()) out.push_back(std::move(call));
  }
  return out;
}

}  // namespace velocity
