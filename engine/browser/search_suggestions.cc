#include "velocity/browser/search_suggestions.h"

#include <utility>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "base/json/json_reader.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"

namespace velocity {

namespace {

constexpr base::TimeDelta kDebounce = base::Milliseconds(150);
constexpr base::TimeDelta kTimeout = base::Seconds(3);
constexpr size_t kMaxReplyBytes = 64 * 1024;
constexpr size_t kMaxSuggestionLength = 200;
constexpr size_t kMaxQueryLength = 120;

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("velocity_search_suggestions", R"(
      semantics {
        sender: "VELOCITY address bar"
        description:
          "Asks the search engine you chose for search suggestions while you "
          "type a search in the address bar."
        trigger: "Typing a search (not an address) in the address bar."
        data: "The text typed so far. No cookies."
        destination: OTHER
        destination_other: "The search engine chosen in Settings."
      }
      policy {
        cookies_allowed: NO
        setting:
          "Settings › General › Search engine › Search suggestions. Off "
          "under the Strict and Maximum privacy levels; never in private "
          "windows."
      })");

}  // namespace

std::vector<std::u16string> ParseSearchSuggestions(const base::Value& reply,
                                                   const std::u16string& query) {
  std::vector<std::u16string> out;
  const base::ListValue* list = reply.GetIfList();
  if (!list || list->size() < 2 || !(*list)[1].is_list()) return out;
  const std::u16string q =
      base::ToLowerASCII(base::TrimWhitespace(query, base::TRIM_ALL));
  for (const base::Value& item : (*list)[1].GetList()) {
    if (out.size() >= kMaxSearchSuggestions) break;
    if (!item.is_string()) continue;
    std::u16string s;
    base::TrimWhitespace(base::UTF8ToUTF16(item.GetString()), base::TRIM_ALL,
                         &s);
    if (s.empty() || s.size() > kMaxSuggestionLength) continue;
    // Plain one-line text only.
    if (std::ranges::any_of(s, [](char16_t c) { return c < 0x20; })) continue;
    if (base::ToLowerASCII(s) == q) continue;  // that's the first row already
    if (std::ranges::find(out, s) != out.end()) continue;
    out.push_back(std::move(s));
  }
  return out;
}

bool MaySendForSuggestions(const std::u16string& input, bool is_search) {
  const std::u16string_view t = base::TrimWhitespace(input, base::TRIM_ALL);
  if (!is_search || t.empty() || t.size() > kMaxQueryLength) return false;
  return std::ranges::none_of(t, [](char16_t c) { return c < 0x20; });
}

SearchSuggestionFetcher::SearchSuggestionFetcher() = default;
SearchSuggestionFetcher::~SearchSuggestionFetcher() = default;

void SearchSuggestionFetcher::Start(
    scoped_refptr<network::SharedURLLoaderFactory> factory,
    const GURL& suggest_url,
    const std::u16string& query,
    Callback done) {
  Cancel();
  factory_ = std::move(factory);
  url_ = suggest_url;
  query_ = query;
  done_ = std::move(done);
  debounce_.Start(FROM_HERE, kDebounce,
                  base::BindOnce(&SearchSuggestionFetcher::Send,
                                 weak_factory_.GetWeakPtr()));
}

void SearchSuggestionFetcher::Cancel() {
  debounce_.Stop();
  loader_.reset();
  done_.Reset();
  weak_factory_.InvalidateWeakPtrs();
}

void SearchSuggestionFetcher::Send() {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url_;
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_DISABLE_CACHE;
  loader_ = network::SimpleURLLoader::Create(std::move(request), kAnnotation);
  loader_->SetTimeoutDuration(kTimeout);
  loader_->DownloadToString(
      factory_.get(),
      base::BindOnce(&SearchSuggestionFetcher::OnBody,
                     weak_factory_.GetWeakPtr()),
      kMaxReplyBytes);
}

void SearchSuggestionFetcher::OnBody(std::optional<std::string> body) {
  loader_.reset();
  if (!done_) return;
  // Chromium's JSON parser is memory-safe (Rust), so a reply from the
  // network may be parsed here; it's at most kMaxReplyBytes.
  std::optional<base::Value> reply =
      body ? base::JSONReader::Read(*body, base::JSON_PARSE_RFC, /*max_depth=*/4)
           : std::nullopt;
  std::move(done_).Run(reply ? ParseSearchSuggestions(*reply, query_)
                             : std::vector<std::u16string>());
}

}  // namespace velocity
