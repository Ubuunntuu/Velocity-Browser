#include "velocity/browser/omnibox_suggestions.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"

namespace velocity {

namespace {

std::u16string Lower(std::u16string_view s) {
  return base::ToLowerASCII(s);
}

// Host without "www.".
std::u16string BareHost(const GURL& url) {
  std::u16string host = base::UTF8ToUTF16(url.host());
  if (host.starts_with(u"www.")) host = host.substr(4);
  return Lower(host);
}

// Every whitespace-separated term of `input` appears in the URL or title.
bool MatchesAllTerms(const std::vector<std::u16string>& terms,
                     const std::u16string& url,
                     const std::u16string& title) {
  return std::ranges::all_of(terms, [&](const std::u16string& t) {
    return url.find(t) != std::u16string::npos ||
           title.find(t) != std::u16string::npos;
  });
}

// Whether `text` has a word that starts with `term` (word = run of
// letters/digits).
bool HasWordStartingWith(const std::u16string& text, const std::u16string& term) {
  for (size_t pos = text.find(term); pos != std::u16string::npos;
       pos = text.find(term, pos + 1)) {
    if (pos == 0 || !base::IsAsciiAlphaNumeric(text[pos - 1])) return true;
  }
  return false;
}

double Score(const SuggestionCandidate& c,
             const std::vector<std::u16string>& terms,
             const std::u16string& lower_input,
             base::Time now) {
  double score = std::log2(1.0 + c.visit_count) * 10 + c.typed_count * 20;
  const base::TimeDelta age = now - c.last_visit;
  if (!c.last_visit.is_null()) {
    if (age < base::Days(1)) score += 30;
    else if (age < base::Days(7)) score += 20;
    else if (age < base::Days(30)) score += 10;
  }
  if (c.bookmarked) score += 40;
  const std::u16string host = BareHost(c.url);
  const std::u16string display = Lower(DisplayUrl(c.url));
  const std::u16string title = Lower(c.title);
  if (display.starts_with(lower_input)) {
    score += 100;  // "gith" -> github.com
    if (c.url.path() == "/") score += 20;  // prefer the site over a deep page
  } else if (std::ranges::all_of(terms, [&](const std::u16string& t) {
               return HasWordStartingWith(host, t) ||
                      HasWordStartingWith(display, t) ||
                      HasWordStartingWith(title, t);
             })) {
    score += 30;
  }
  return score;
}

}  // namespace

std::u16string DisplayUrl(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) return base::UTF8ToUTF16(url.spec());
  std::string_view host = url.host();
  if (host.starts_with("www.")) host.remove_prefix(4);
  std::string out(host);
  if (url.has_port()) out.append(":").append(url.port());
  std::string rest(url.path());
  if (url.has_query()) rest.append("?").append(url.query());
  if (rest != "/") out += rest;
  return base::UTF8ToUTF16(out);
}

SuggestionResult RankSuggestions(const std::u16string& input,
                                 std::vector<SuggestionCandidate> candidates,
                                 const GURL& typed_url,
                                 bool is_search,
                                 bool allow_inline,
                                 base::Time now) {
  SuggestionResult result;
  const std::u16string trimmed(
      base::TrimWhitespace(input, base::TRIM_ALL));
  if (trimmed.empty()) return result;
  const std::u16string lower_input = Lower(trimmed);
  std::vector<std::u16string> terms = base::SplitString(
      lower_input, u" ", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);

  // Merge duplicates (the same URL from history and bookmarks).
  std::map<GURL, SuggestionCandidate> merged;
  for (SuggestionCandidate& c : candidates) {
    if (!c.url.is_valid() || !c.url.SchemeIsHTTPOrHTTPS()) continue;
    if (!MatchesAllTerms(terms, Lower(DisplayUrl(c.url)), Lower(c.title)))
      continue;
    auto [it, inserted] = merged.try_emplace(c.url, c);
    if (!inserted) {
      SuggestionCandidate& m = it->second;
      m.visit_count = std::max(m.visit_count, c.visit_count);
      m.typed_count = std::max(m.typed_count, c.typed_count);
      m.last_visit = std::max(m.last_visit, c.last_visit);
      m.bookmarked |= c.bookmarked;
      if (m.title.empty()) m.title = c.title;
    }
  }
  std::vector<std::pair<double, const SuggestionCandidate*>> ranked;
  for (const auto& [url, c] : merged)
    ranked.emplace_back(Score(c, terms, lower_input, now), &c);
  std::ranges::stable_sort(ranked, [](const auto& a, const auto& b) {
    return a.first > b.first;
  });

  // Inline completion: a site you've typed or visited repeatedly whose
  // address starts with the input. Never for searches with spaces.
  GURL first_url = typed_url;
  bool completed = false;
  if (allow_inline && terms.size() == 1 && !ranked.empty()) {
    for (const auto& [score, c] : ranked) {
      if (c->typed_count == 0 && c->visit_count < 2 && !c->bookmarked) continue;
      const std::u16string display = DisplayUrl(c->url);
      if (!Lower(display).starts_with(lower_input)) continue;
      // Typed a host (no "/"): complete to the site, not a deep page.
      const bool host_only = trimmed.find(u'/') == std::u16string::npos;
      std::u16string target = display;
      GURL target_url = c->url;
      if (host_only) {
        const size_t slash = display.find(u'/');
        if (slash != std::u16string::npos) {
          target = display.substr(0, slash);
          target_url = c->url.GetWithEmptyPath();
        }
      }
      if (target.size() > trimmed.size() &&
          Lower(target).starts_with(lower_input)) {
        result.inline_completion = target.substr(trimmed.size());
        first_url = target_url;
        completed = true;
      }
      break;
    }
  }

  Suggestion first;
  first.kind = completed || !is_search ? Suggestion::Kind::kWhatYouTyped
                                       : Suggestion::Kind::kSearch;
  first.url = first_url;
  first.display_url =
      completed ? trimmed + result.inline_completion
                : (is_search ? trimmed : DisplayUrl(first_url));
  result.rows.push_back(std::move(first));

  for (const auto& [score, c] : ranked) {
    if (result.rows.size() >= kMaxSuggestions) break;
    if (c->url == result.rows.front().url ||
        (completed && c->url.GetWithEmptyPath() == result.rows.front().url &&
         c->url.path() == "/")) {
      // Already the first row: give it the title.
      if (result.rows.front().title.empty())
        result.rows.front().title = c->title;
      continue;
    }
    Suggestion s;
    s.kind = c->bookmarked ? Suggestion::Kind::kBookmark
                           : Suggestion::Kind::kHistory;
    s.url = c->url;
    s.title = c->title;
    s.display_url = DisplayUrl(c->url);
    result.rows.push_back(std::move(s));
  }
  return result;
}

}  // namespace velocity
