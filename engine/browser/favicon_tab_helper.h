#ifndef VELOCITY_BROWSER_FAVICON_TAB_HELPER_H_
#define VELOCITY_BROWSER_FAVICON_TAB_HELPER_H_

#include <cstddef>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/blink/public/mojom/favicon/favicon_url.mojom-forward.h"
#include "ui/gfx/image/image_skia.h"

class SkBitmap;

namespace gfx {
class Size;
}

// The icon shown on a tab. When the page lists its icons, the best one is
// downloaded by the page's own renderer (sandboxed: the image is fetched
// and decoded there, and only a size-capped bitmap comes back) and kept in
// memory for as long as the tab shows that page. Nothing is written to disk.
namespace velocity {

// Which of the page's icons to use: a regular favicon (not a touch icon),
// preferring one the page declared over the default /favicon.ico, and a
// small or scalable one over a large one. npos when none is usable.
size_t ChooseFavicon(const std::vector<blink::mojom::FaviconURLPtr>& icons);

// Index of the downloaded frame closest to `ideal_px` (preferring one at
// least that big), or npos for none.
size_t ChooseFaviconBitmap(const std::vector<gfx::Size>& sizes, int ideal_px);

class FaviconTabHelper : public content::WebContentsObserver,
                         public content::WebContentsUserData<FaviconTabHelper> {
 public:
  ~FaviconTabHelper() override;

  // Empty (null) until the page's icon has loaded.
  const gfx::ImageSkia& favicon() const { return favicon_; }
  // Carries the icon over when a tab is replaced by a suspended copy.
  void SetFavicon(const gfx::ImageSkia& icon) { favicon_ = icon; }

  // content::WebContentsObserver
  void PrimaryPageChanged(content::Page& page) override;
  void DidUpdateFaviconURL(
      content::RenderFrameHost* render_frame_host,
      const std::vector<blink::mojom::FaviconURLPtr>& candidates,
      blink::mojom::FaviconUpdateReason reason) override;

 private:
  friend class content::WebContentsUserData<FaviconTabHelper>;
  explicit FaviconTabHelper(content::WebContents* contents);

  void OnDownloaded(int id,
                    int http_status_code,
                    const GURL& image_url,
                    const std::vector<SkBitmap>& bitmaps,
                    const std::vector<gfx::Size>& sizes);
  void SetAndNotify(const gfx::ImageSkia& icon);

  gfx::ImageSkia favicon_;
  GURL requested_;      // icon being downloaded or shown
  int download_id_ = 0;  // only the latest download counts

  base::WeakPtrFactory<FaviconTabHelper> weak_factory_{this};
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_FAVICON_TAB_HELPER_H_
