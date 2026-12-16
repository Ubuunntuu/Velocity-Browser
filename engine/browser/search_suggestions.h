#ifndef VELOCITY_BROWSER_SEARCH_SUGGESTIONS_H_
#define VELOCITY_BROWSER_SEARCH_SUGGESTIONS_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "url/gurl.h"

namespace network {
class SimpleURLLoader;
class SharedURLLoaderFactory;
}  // namespace network

// Search suggestions from the search engine while you type in the address
// bar ("velo" -> "velocity formula"). Shown in the list only; never typed
// into the box for you.
//
// Privacy: what you type is sent to your search engine, so this is a
// setting (Settings › General › Search engine; off under Strict and
// Maximum), never used in private windows, and never for text that looks
// like an address (only searches go out). Requests carry no cookies.
namespace velocity {

inline constexpr size_t kMaxSearchSuggestions = 4;

// Parses an OpenSearch suggestions reply, `["query", ["s1", "s2", ...]]`
// (every engine VELOCITY offers answers in this form). Drops entries that
// aren't plain text, repeat `query`, are empty or overlong; at most
// kMaxSearchSuggestions.
std::vector<std::u16string> ParseSearchSuggestions(const base::Value& reply,
                                                   const std::u16string& query);

// Whether `input` may be sent for suggestions: a search (not an address),
// not too long, no line breaks.
bool MaySendForSuggestions(const std::u16string& input, bool is_search);

class SearchSuggestionFetcher {
 public:
  using Callback = base::OnceCallback<void(std::vector<std::u16string>)>;

  SearchSuggestionFetcher();
  ~SearchSuggestionFetcher();

  // Fetches suggestions for `query` from `suggest_url` (the engine's
  // endpoint with the query already in it) after a short pause, so a
  // request goes out when typing pauses, not for every key. A newer call
  // (or Cancel) drops the older one.
  void Start(scoped_refptr<network::SharedURLLoaderFactory> factory,
             const GURL& suggest_url,
             const std::u16string& query,
             Callback done);
  void Cancel();

 private:
  void Send();
  void OnBody(std::optional<std::string> body);

  base::OneShotTimer debounce_;
  scoped_refptr<network::SharedURLLoaderFactory> factory_;
  GURL url_;
  std::u16string query_;
  Callback done_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::WeakPtrFactory<SearchSuggestionFetcher> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_SEARCH_SUGGESTIONS_H_
