#include "velocity/browser/new_tab_page.h"

#include <algorithm>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "ui/base/page_transition_types.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/common/velocity_urls.h"

namespace velocity {

namespace {

bool IndexedId(std::string_view id, std::string_view prefix, int count) {
  if (!id.starts_with(prefix)) return false;
  std::string_view n = id.substr(prefix.size());
  int value = -1;
  // Digits only: no sign, no spaces, no leading zeros beyond "0".
  if (n.empty() || n.size() > 2 || (n.size() > 1 && n[0] == '0') ||
      !std::all_of(n.begin(), n.end(), base::IsAsciiDigit<char>) ||
      !base::StringToInt(n, &value)) {
    return false;
  }
  return value >= 0 && value < count;
}

std::string TrimTitle(std::string_view title) {
  std::u16string t = base::UTF8ToUTF16(
      base::TrimWhitespaceASCII(title, base::TRIM_ALL));
  base::ReplaceChars(t, u"\r\n\t", u" ", &t);
  if (t.size() > kMaxNtpTitleChars) {
    t.resize(kMaxNtpTitleChars);
    // Don't leave half a surrogate pair at the end.
    if (!t.empty() && (t.back() & 0xFC00) == 0xD800) t.pop_back();
  }
  return base::UTF16ToUTF8(t);
}

std::string HostTitle(const GURL& url) {
  std::string_view host = url.host();
  if (host.starts_with("www.")) host.remove_prefix(4);
  return std::string(host);
}

}  // namespace

bool IsNewTabPageURL(const GURL& url) {
  return (url.SchemeIs(kVelocityScheme) ||
          url.SchemeIs(content::kChromeUIScheme)) &&
         url.host() == kNewTabHost;
}

void OpenNewTabPage(content::WebContents* contents) {
  auto* ctx =
      static_cast<VelocityBrowserContext*>(contents->GetBrowserContext());
  if (ctx->prefs()->GetString(prefs::kNewTabPage) != "velocity") return;
  content::NavigationController::LoadURLParams params(
      VelocityPageURL(kNewTabHost));
  params.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
  contents->GetController().LoadURLWithParams(params);
}

bool IsValidNtpBackground(std::string_view id) {
  return id == "default" || id == "image" ||
         IndexedId(id, "color:", kNtpColorCount) ||
         IndexedId(id, "gradient:", kNtpGradientCount);
}

std::string SniffImageType(base::span<const uint8_t> b) {
  auto starts = [&](std::initializer_list<uint8_t> magic, size_t at = 0) {
    if (b.size() < at + magic.size()) return false;
    size_t i = at;
    for (uint8_t m : magic) {
      if (b[i++] != m) return false;
    }
    return true;
  };
  if (starts({0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A})) return "png";
  if (starts({0xFF, 0xD8, 0xFF})) return "jpg";
  if (starts({'R', 'I', 'F', 'F'}) && starts({'W', 'E', 'B', 'P'}, 8))
    return "webp";
  if (starts({'G', 'I', 'F', '8', '7', 'a'}) ||
      starts({'G', 'I', 'F', '8', '9', 'a'})) {
    return "gif";
  }
  return std::string();
}

std::optional<NtpShortcut> MakeShortcut(std::string_view title,
                                        std::string_view url_text) {
  std::string text(base::TrimWhitespaceASCII(url_text, base::TRIM_ALL));
  if (text.empty() || text.size() > 2048 ||
      text.find_first_of(" \t\r\n") != std::string::npos) {
    return std::nullopt;
  }
  // Text that names its own scheme is used as is (and must be http/https);
  // anything else is a host and gets https://. "localhost:3000" and
  // "example.com:8080" are host:port, not schemes.
  bool has_scheme = text.find("://") != std::string::npos;
  if (const size_t colon = text.find(':');
      !has_scheme && colon != std::string::npos) {
    std::string_view before = std::string_view(text).substr(0, colon);
    std::string_view after = std::string_view(text).substr(colon + 1);
    const size_t port_end = after.find_first_of("/?#");
    std::string_view port = after.substr(0, port_end);
    const bool host_port =
        before.find('.') != std::string_view::npos || before == "localhost" ||
        (!port.empty() &&
         std::all_of(port.begin(), port.end(), base::IsAsciiDigit<char>));
    has_scheme = !host_port;
  }
  const GURL url(has_scheme ? text : "https://" + text);
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty() ||
      url.has_username() || url.has_password()) {
    return std::nullopt;
  }
  std::string t = TrimTitle(title);
  return NtpShortcut{t.empty() ? HostTitle(url) : t, url};
}

std::vector<NtpShortcut> PickMostVisited(
    const std::vector<NtpShortcut>& candidates,
    const std::set<std::string>& hidden,
    size_t max) {
  std::vector<NtpShortcut> out;
  std::set<std::string> seen;
  for (const NtpShortcut& c : candidates) {
    if (out.size() >= max) break;
    if (!c.url.is_valid() || !c.url.SchemeIsHTTPOrHTTPS()) continue;
    const std::string& spec = c.url.spec();
    if (hidden.contains(spec) || !seen.insert(spec).second) continue;
    std::string title = TrimTitle(c.title);
    out.push_back({title.empty() ? HostTitle(c.url) : title, c.url});
  }
  return out;
}

}  // namespace velocity
