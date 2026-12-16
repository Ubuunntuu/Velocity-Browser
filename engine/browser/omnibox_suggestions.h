#ifndef VELOCITY_BROWSER_OMNIBOX_SUGGESTIONS_H_
#define VELOCITY_BROWSER_OMNIBOX_SUGGESTIONS_H_

#include <string>
#include <vector>

#include "base/time/time.h"
#include "url/gurl.h"

// Address-bar suggestions: ranking of history and bookmark matches for what
// the user is typing, plus inline completion ("gith" -> "github.com/").
// Pure functions (no I/O, no UI), so they are unit-tested on their own; the
// window queries history/bookmarks and shows the result.
namespace velocity {

struct SuggestionCandidate {
  GURL url;
  std::u16string title;
  int visit_count = 0;
  int typed_count = 0;  // visits from typing the URL
  base::Time last_visit;
  bool bookmarked = false;
};

struct Suggestion {
  enum class Kind {
    kWhatYouTyped,  // first row: what Enter does (go to it, or search)
    kSearch,        // first row when the input is a search
    kHistory,
    kBookmark,
    kSearchSuggestion,  // from the search engine; display_url = the text
  };
  Kind kind = Kind::kHistory;
  GURL url;
  std::u16string title;
  // URL as shown and put in the address bar ("github.com/anthropics"):
  // no scheme, no "www.", no trailing "/" on a bare host.
  std::u16string display_url;
};

struct SuggestionResult {
  std::vector<Suggestion> rows;  // at most kMaxSuggestions
  // Appended (selected) after the input for inline completion; empty when
  // there's nothing to complete.
  std::u16string inline_completion;
};

inline constexpr size_t kMaxSuggestions = 6;

// "https://www.github.com/x" -> "github.com/x"; "https://a.com/" -> "a.com".
std::u16string DisplayUrl(const GURL& url);

// `input`: the text typed (not including any inline completion).
// `typed_url`: where Enter would go for `input` (OmniboxTextToURL);
// `is_search`: whether that is a search. `allow_inline`: false right after
// a delete/backspace, so completion doesn't fight the user.
SuggestionResult RankSuggestions(const std::u16string& input,
                                 std::vector<SuggestionCandidate> candidates,
                                 const GURL& typed_url,
                                 bool is_search,
                                 bool allow_inline,
                                 base::Time now);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_OMNIBOX_SUGGESTIONS_H_
