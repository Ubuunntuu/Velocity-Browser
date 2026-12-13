#ifndef VELOCITY_BROWSER_BOOKMARK_BAR_VIEW_H_
#define VELOCITY_BROWSER_BOOKMARK_BAR_VIEW_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/window_open_disposition.h"
#include "ui/views/view.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"

namespace bookmarks { class BookmarkModel; }

namespace velocity {

// One button per bookmark in the "Bookmarks bar" folder. Click opens in the
// current tab; middle/Ctrl+click opens a background tab. Sub-folders are not
// shown yet (they are listed on chrome://bookmarks).
class BookmarkBarView : public views::View {
  METADATA_HEADER(BookmarkBarView, views::View)

 public:
  using OpenCallback =
      base::RepeatingCallback<void(const GURL&, WindowOpenDisposition)>;

  BookmarkBarView(bookmarks::BookmarkModel* model,
                  OpenCallback open,
                  SkColor background);
  ~BookmarkBarView() override;

  // Rebuilds the buttons from the model. Called on every model change.
  void Rebuild();

  // From the "show bookmarks bar" setting. The bar is also hidden while it
  // has no bookmarks.
  void SetUserVisible(bool visible);

 private:
  void UpdateVisibility();

  bool user_visible_ = true;
  bool has_items_ = false;
  raw_ptr<bookmarks::BookmarkModel> model_;
  OpenCallback open_;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_BOOKMARK_BAR_VIEW_H_
