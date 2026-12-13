#ifndef VELOCITY_BROWSER_VELOCITY_BOOKMARK_CLIENT_H_
#define VELOCITY_BROWSER_VELOCITY_BOOKMARK_CLIENT_H_

#include <string>

#include "base/memory/raw_ptr.h"
#include "components/bookmarks/browser/bookmark_client.h"
#include "url/gurl.h"

namespace bookmarks { class BookmarkModel; }
namespace os_crypt_async { class OSCryptAsync; }

namespace velocity {

// Only web pages can be bookmarked (no internal, file:, data: or javascript:
// URLs — a javascript: "bookmarklet" would run script in the page).
bool IsBookmarkableURL(const GURL& url);

// Star / Ctrl+D: bookmarks `url` at the end of the bookmarks bar, or removes
// every bookmark of `url` if it is already bookmarked. Returns true if the
// page is bookmarked afterwards. No-op (returns false) for unbookmarkable
// URLs or before the model has loaded.
bool ToggleBookmark(bookmarks::BookmarkModel* model,
                    const GURL& url,
                    const std::u16string& title);

// Local-only bookmarks: no sync, no managed (policy) bookmarks. The file is
// encrypted with the OSCryptAsync key (system keyring) when available.
class VelocityBookmarkClient : public bookmarks::BookmarkClient {
 public:
  explicit VelocityBookmarkClient(os_crypt_async::OSCryptAsync* os_crypt);
  ~VelocityBookmarkClient() override;

  bookmarks::LoadManagedNodeCallback GetLoadManagedNodeCallback() override;
  bool IsSyncFeatureEnabledIncludingBookmarks() override;
  bool CanSetPermanentNodeTitle(
      const bookmarks::BookmarkNode* permanent_node) override;
  bool IsNodeManaged(const bookmarks::BookmarkNode* node) override;
  bookmarks::BookmarkFormFactor GetBookmarkFormFactor() override;
  std::string EncodeLocalOrSyncableBookmarkSyncMetadata() override;
  std::string EncodeAccountBookmarkSyncMetadata() override;
  void DecodeLocalOrSyncableBookmarkSyncMetadata(
      const std::string& metadata_str,
      const base::RepeatingClosure& schedule_save_closure) override;
  DecodeAccountBookmarkSyncMetadataResult DecodeAccountBookmarkSyncMetadata(
      const std::string& metadata_str,
      const base::RepeatingClosure& schedule_save_closure) override;
  void OnBookmarkNodeRemovedUndoable(
      const bookmarks::BookmarkNode* parent,
      size_t index,
      std::unique_ptr<bookmarks::BookmarkNode> node) override;
  void SchedulePersistentTimerForDailyMetrics(
      base::RepeatingClosure metrics_callback) override;
  void GetEncryptor(
      base::OnceCallback<void(scoped_refptr<os_crypt_async::Encryptor>)>
          callback) override;

 private:
  raw_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_VELOCITY_BOOKMARK_CLIENT_H_
