#include "velocity/browser/favicon_tab_helper.h"

#include <cstdlib>
#include <limits>

#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/favicon/favicon_url.mojom.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/size.h"

namespace velocity {

namespace {

constexpr int kTabIconDip = 16;
// Ask for 2x so HiDPI screens get a sharp icon; never accept a frame
// larger than this (a page can point its "favicon" at a huge image).
constexpr int kPreferredPx = 32;
constexpr uint32_t kMaxBitmapPx = 64;

}  // namespace

size_t ChooseFavicon(const std::vector<blink::mojom::FaviconURLPtr>& icons) {
  size_t best = std::string::npos;
  int best_score = std::numeric_limits<int>::min();
  for (size_t i = 0; i < icons.size(); ++i) {
    const blink::mojom::FaviconURL& icon = *icons[i];
    if (icon.icon_type != blink::mojom::FaviconIconType::kFavicon) continue;
    const GURL& url = icon.icon_url;
    if (!url.is_valid() ||
        !(url.SchemeIsHTTPOrHTTPS() || url.SchemeIs(url::kDataScheme))) {
      continue;
    }
    int score = icon.is_default_icon ? 0 : 100;
    if (icon.icon_sizes.empty()) {
      score += 50;  // unsized (usually .ico with 16 and 32 inside) or "any"
    } else {
      // Closest declared size to what we want.
      int closest = std::numeric_limits<int>::max();
      for (const gfx::Size& s : icon.icon_sizes) {
        if (s.IsEmpty()) {  // sizes="any": scalable
          closest = 0;
          break;
        }
        closest = std::min(closest, std::abs(s.width() - kPreferredPx));
      }
      score += 50 - std::min(closest, 50);
    }
    if (score > best_score) {  // first wins ties: page order
      best_score = score;
      best = i;
    }
  }
  return best;
}

size_t ChooseFaviconBitmap(const std::vector<gfx::Size>& sizes, int ideal_px) {
  size_t best = std::string::npos;
  int best_cost = std::numeric_limits<int>::max();
  for (size_t i = 0; i < sizes.size(); ++i) {
    const int w = sizes[i].width();
    if (w <= 0 || sizes[i].height() <= 0) continue;
    // Scaling down looks better than scaling up.
    const int cost = w >= ideal_px ? w - ideal_px : (ideal_px - w) * 4;
    if (cost < best_cost) {
      best_cost = cost;
      best = i;
    }
  }
  return best;
}

FaviconTabHelper::FaviconTabHelper(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<FaviconTabHelper>(*contents) {}

FaviconTabHelper::~FaviconTabHelper() = default;

void FaviconTabHelper::PrimaryPageChanged(content::Page& page) {
  // A new page: drop the old icon unless it's the same document's icon
  // (DidUpdateFaviconURL follows and sets the new one).
  ++download_id_;  // ignore downloads for the previous page
  requested_ = GURL();
  if (!favicon_.isNull()) SetAndNotify(gfx::ImageSkia());
}

void FaviconTabHelper::DidUpdateFaviconURL(
    content::RenderFrameHost* render_frame_host,
    const std::vector<blink::mojom::FaviconURLPtr>& candidates,
    blink::mojom::FaviconUpdateReason reason) {
  if (!render_frame_host->IsInPrimaryMainFrame()) return;
  const size_t i = ChooseFavicon(candidates);
  if (i == std::string::npos) {
    requested_ = GURL();
    if (!favicon_.isNull()) SetAndNotify(gfx::ImageSkia());
    return;
  }
  const GURL& url = candidates[i]->icon_url;
  if (url == requested_) return;  // already shown or on its way
  requested_ = url;
  download_id_ = web_contents()->DownloadImage(
      url, /*is_favicon=*/true, gfx::Size(kPreferredPx, kPreferredPx),
      kMaxBitmapPx, /*bypass_cache=*/false,
      base::BindOnce(&FaviconTabHelper::OnDownloaded,
                     weak_factory_.GetWeakPtr()));
}

void FaviconTabHelper::OnDownloaded(int id,
                                    int http_status_code,
                                    const GURL& image_url,
                                    const std::vector<SkBitmap>& bitmaps,
                                    const std::vector<gfx::Size>& sizes) {
  if (id != download_id_ || image_url != requested_) return;  // stale
  const size_t i = ChooseFaviconBitmap(sizes, kPreferredPx);
  if (i == std::string::npos || i >= bitmaps.size() || bitmaps[i].drawsNothing())
    return;  // 404 or not an image: keep the default globe
  const SkBitmap& bitmap = bitmaps[i];
  SetAndNotify(gfx::ImageSkia::CreateFromBitmap(
      bitmap, static_cast<float>(bitmap.width()) / kTabIconDip));
}

void FaviconTabHelper::SetAndNotify(const gfx::ImageSkia& icon) {
  favicon_ = icon;
  // The window redraws its tab strip on tab invalidations.
  web_contents()->NotifyNavigationStateChanged(content::INVALIDATE_TYPE_TAB);
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(FaviconTabHelper);

}  // namespace velocity
