#include "velocity/browser/new_tab_page.h"

#include <algorithm>
#include <array>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "third_party/skia/include/core/SkColor.h"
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

// Same as the page's own `body { background }` (new_tab_resources.h).
constexpr SkColor kNewTabBackgroundColor = SkColorSetRGB(0x14, 0x15, 0x1a);
// A tab showing the new tab page: the page's background color, used until
// the page has drawn.
const char kNewTabBackgroundKey[] = "velocity_new_tab_background";
struct NewTabBackground : base::SupportsUserData::Data {
  explicit NewTabBackground(SkColor c) : color(c) {}
  SkColor color;
};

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
  // Until the page's first frame the tab shows a plain color (white by
  // default): a flash on every new tab. Use the color of the page's own
  // background instead (undone when the tab goes to a website, see
  // ResetNewTabBackground; the window's page view reads it too).
  const SkColor color =
      NtpBaseColor(ctx->prefs()->GetString(prefs::kNtpBackground));
  contents->SetPageBaseBackgroundColor(color);
  contents->SetUserData(kNewTabBackgroundKey,
                        std::make_unique<NewTabBackground>(color));
  content::NavigationController::LoadURLParams params(
      VelocityPageURL(kNewTabHost));
  params.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
  contents->GetController().LoadURLWithParams(params);
}

std::optional<SkColor> NewTabBackgroundColor(
    content::WebContents* contents) {
  auto* data = static_cast<NewTabBackground*>(
      contents->GetUserData(kNewTabBackgroundKey));
  return data ? std::optional<SkColor>(data->color) : std::nullopt;
}

void ResetNewTabBackground(content::WebContents* contents) {
  if (!contents->GetUserData(kNewTabBackgroundKey)) return;
  const GURL& url = contents->GetLastCommittedURL();
  if (url.is_empty() || IsNewTabPageURL(url)) return;
  // Websites without a background of their own get the usual white.
  contents->SetPageBaseBackgroundColor(std::nullopt);
  contents->RemoveUserData(kNewTabBackgroundKey);
}

namespace {
// Same values and order as COLORS / GRADIENTS in new_tab_resources.h
// (a unit test checks they match).
constexpr std::array<const char*, kNtpColorCount> kColorCss = {
    "#1d2027", "#121a2e", "#12241b", "#23162b",
    "#2a1519", "#0d2630", "#2a221c", "#26303b"};
constexpr std::array<const char*, kNtpGradientCount> kGradientCss = {
    "linear-gradient(135deg, #0f2027, #203a43, #2c5364)",
    "linear-gradient(135deg, #1f1c2c, #4a4466)",
    "linear-gradient(135deg, #200122, #6f0000)",
    "linear-gradient(135deg, #0b0221, #3a0f6b, #7b1f7a)",
    "linear-gradient(135deg, #0b2a22, #155244)",
    "linear-gradient(135deg, #1c1e22, #3d4148)"};
}  // namespace

std::string_view NtpBackgroundCss(std::string_view id) {
  int n = -1;
  if (IndexedId(id, "color:", kNtpColorCount)) {
    base::StringToInt(id.substr(6), &n);
    return kColorCss.at(n);
  }
  if (IndexedId(id, "gradient:", kNtpGradientCount)) {
    base::StringToInt(id.substr(9), &n);
    return kGradientCss.at(n);
  }
  return {};
}

std::string NtpInitialCss(std::string_view background,
                          bool has_image,
                          int image_version,
                          int dim) {
  if (background == "image" && has_image) {
    return "#bg{background-image:url(\"background.png?v=" +
           base::NumberToString(image_version) +
           "\");background-size:cover;background-position:center}"
           "#dim-overlay{opacity:" +
           base::NumberToString(std::clamp(dim, 0, 100) / 100.0) + "}";
  }
  const std::string_view css = NtpBackgroundCss(background);
  if (css.empty()) return std::string();  // default: new_tab.css has it
  return "#bg{background:" + std::string(css) + "}";
}

SkColor NtpBaseColor(std::string_view background) {
  // The average of the #rrggbb stops: what a solid fill closest to the
  // page looks like. Default and image backgrounds are drawn over the
  // page's own dark base.
  const std::string_view css = NtpBackgroundCss(background);
  int r = 0, g = 0, b = 0, n = 0;
  for (size_t i = css.find('#'); i != std::string_view::npos;
       i = css.find('#', i + 1)) {
    uint32_t rgb = 0;
    if (i + 7 > css.size() ||
        !base::HexStringToUInt(css.substr(i + 1, 6), &rgb)) {
      continue;
    }
    r += (rgb >> 16) & 0xff;
    g += (rgb >> 8) & 0xff;
    b += rgb & 0xff;
    ++n;
  }
  if (!n) return kNewTabBackgroundColor;
  return SkColorSetRGB(r / n, g / n, b / n);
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
