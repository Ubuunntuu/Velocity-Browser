#ifndef VELOCITY_BROWSER_NEW_TAB_PAGE_H_
#define VELOCITY_BROWSER_NEW_TAB_PAGE_H_

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"

namespace content {
class WebContents;
}

// velocity://newtab: what new tabs show (Settings › Appearance can switch
// back to a blank page). Customizable from the page itself: background
// (built-in colors and gradients, or your own image), shortcuts (most
// visited, your own, or none; how many), search box and clock. The page
// makes no network requests: tiles are letter icons, the image is served
// from the profile folder.
namespace velocity {

inline constexpr char kNewTabHost[] = "newtab";

// Built-in backgrounds, mirrored by the palette in new_tab_resources.h.
inline constexpr int kNtpColorCount = 8;
inline constexpr int kNtpGradientCount = 6;
inline constexpr size_t kMaxNtpShortcuts = 12;
inline constexpr size_t kMaxNtpHiddenSites = 100;
inline constexpr size_t kMaxNtpTitleChars = 60;
inline constexpr size_t kMaxNtpImageBytes = 8 * 1024 * 1024;

// velocity://newtab/ or its internal chrome://newtab/ form.
bool IsNewTabPageURL(const GURL& url);

// Loads velocity://newtab in `contents` unless the profile prefers blank
// new tabs.
void OpenNewTabPage(content::WebContents* contents);

// The color a tab showing the new tab page has until the page draws, or
// nullopt for any other tab.
std::optional<SkColor> NewTabBackgroundColor(content::WebContents* contents);

// A solid color close to a saved background ("gradient:5" -> the average
// of its colors); the page's dark base for "default", "image" or unknown.
SkColor NtpBaseColor(std::string_view background);

// Undoes the new tab page's dark page background once `contents` has gone
// to a website. Cheap; call on every URL change.
void ResetNewTabBackground(content::WebContents* contents);

// "default", "color:<0..7>", "gradient:<0..5>" or "image".
bool IsValidNtpBackground(std::string_view id);

// The CSS value of a built-in background ("color:3", "gradient:5"), the
// same as the page script's palette; empty for "default", "image" or an
// unknown id.
std::string_view NtpBackgroundCss(std::string_view id);

// velocity://newtab/state.css: the saved background (and image dim) so the
// page's first frame already looks like it will once its script has
// loaded the settings. Without it every new tab drew the default
// background, then switched to yours: a flash. `image_version` busts the
// image cache like the page script does; ignored unless `background` is
// "image" and `has_image`.
std::string NtpInitialCss(std::string_view background,
                          bool has_image,
                          int image_version,
                          int dim);

// "png", "jpg", "webp" or "gif" from the file's first bytes; "" for
// anything else (the extension or claimed type is never trusted).
std::string SniffImageType(base::span<const uint8_t> bytes);

struct NtpShortcut {
  std::string title;
  GURL url;
};

// A user-entered shortcut: http(s) only (a bare host gets https://), title
// trimmed to kMaxNtpTitleChars, defaulting to the host without "www.".
std::optional<NtpShortcut> MakeShortcut(std::string_view title,
                                        std::string_view url_text);

// Most-visited tiles: http(s) only, minus the ones the user removed
// (`hidden` holds URL specs), no duplicates, at most `max`.
std::vector<NtpShortcut> PickMostVisited(
    const std::vector<NtpShortcut>& candidates,
    const std::set<std::string>& hidden,
    size_t max);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_NEW_TAB_PAGE_H_
