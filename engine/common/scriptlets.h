#ifndef VELOCITY_COMMON_SCRIPTLETS_H_
#define VELOCITY_COMMON_SCRIPTLETS_H_

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Scriptlets: uBlock Origin's "example.com##+js(name, args...)" rules,
// small page-script fixes that stop ad and anti-adblock code (e.g. make a
// property read throw, drop ad fields from parsed JSON). VELOCITY runs its
// own implementations (renderer/scriptlets_js.h) of the common, data-only
// scriptlets. "trusted-*" scriptlets, whose arguments are arbitrary code
// from the list, are never run: a filter list must not be able to execute
// script on every site.
namespace velocity {

struct ScriptletRule {
  std::vector<std::string> include;  // hosts / "name.*" entities
  std::vector<std::string> exclude;  // "~host"
  bool exception = false;            // "#@#+js(...)"
  std::string name;                  // canonical; empty = all (exceptions)
  std::vector<std::string> args;
};

// Canonical name for a supported scriptlet ("aopr" -> "abort-on-property-
// read"), or nullopt for unknown / trusted ones.
std::optional<std::string> CanonicalScriptletName(std::string_view name);

// Parses one list line; nullopt if it isn't a supported scriptlet rule.
std::optional<ScriptletRule> ParseScriptletRule(std::string_view line);

// Procedural cosmetic rules ("example.com##.card:has-text(Sponsored)",
// ":upward(2)", ":remove()", ":style(...)", ...) can't be plain CSS; they
// run as this internal scriptlet with the selector as its one argument
// (VELOCITY's own matcher in renderer/scriptlets_js.h). Lists can't name
// it in +js(...).
inline constexpr char kProceduralScriptlet[] = "velocity-procedural";

// Whether a cosmetic selector uses uBO / ABP procedural operators.
bool IsProceduralSelector(std::string_view selector);

// Parses a site-specific procedural rule ("##" / "#?#", or an exception
// "#@#" / "#@?#"); nullopt for anything else, generic procedural rules
// (too costly on every page), unsupported operators, or :style() values
// that could load something (url(), ...).
std::optional<ScriptletRule> ParseProceduralRule(std::string_view line);

// Compact text form stored in the ad index (one rule per line, fields
// separated by \t, values with \t / \n rejected when parsing).
std::string SerializeScriptlets(const std::vector<ScriptletRule>& rules);
std::vector<ScriptletRule> DeserializeScriptlets(std::string_view text);

// The scriptlets to run on `host`, as [name, args...], exceptions applied.
class ScriptletTable {
 public:
  explicit ScriptletTable(std::vector<ScriptletRule> rules);
  ~ScriptletTable();
  ScriptletTable(const ScriptletTable&) = delete;
  ScriptletTable& operator=(const ScriptletTable&) = delete;

  std::vector<std::vector<std::string>> ForHost(std::string_view host) const;
  size_t size() const { return rules_.size(); }

 private:
  bool Applies(const ScriptletRule& rule, std::string_view host) const;

  std::vector<ScriptletRule> rules_;
  // Domain label ("example.com", or "example" for entities) -> rules.
  std::unordered_map<std::string, std::vector<size_t>> by_domain_;
};

}  // namespace velocity

#endif  // VELOCITY_COMMON_SCRIPTLETS_H_
