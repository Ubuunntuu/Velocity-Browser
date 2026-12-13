#include "velocity/browser/velocity_bookmark_client.h"

#include "base/location.h"
#include "base/strings/utf_string_conversions.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/common/bookmark_metrics.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"

namespace velocity {

bool IsBookmarkableURL(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS();
}

bool ToggleBookmark(bookmarks::BookmarkModel* model,
                    const GURL& url,
                    const std::u16string& title) {
  if (!model || !model->loaded() || !IsBookmarkableURL(url)) return false;
  if (model->IsBookmarked(url)) {
    // Copy first: Remove() mutates the URL index we would be iterating.
    std::vector<const bookmarks::BookmarkNode*> nodes;
    for (const bookmarks::BookmarkNode* n : model->GetNodesByURL(url))
      nodes.push_back(n);
    for (const bookmarks::BookmarkNode* n : nodes)
      model->Remove(n, bookmarks::metrics::BookmarkEditSource::kUser,
                    FROM_HERE);
    return false;
  }
  const bookmarks::BookmarkNode* bar = model->bookmark_bar_node();
  model->AddNewURL(bar, bar->children().size(),
                   title.empty() ? base::UTF8ToUTF16(url.spec()) : title, url);
  return true;
}

VelocityBookmarkClient::VelocityBookmarkClient(
    os_crypt_async::OSCryptAsync* os_crypt)
    : os_crypt_(os_crypt) {}

VelocityBookmarkClient::~VelocityBookmarkClient() = default;

bookmarks::LoadManagedNodeCallback
VelocityBookmarkClient::GetLoadManagedNodeCallback() {
  return base::BindOnce(
      [](int64_t*) -> std::unique_ptr<bookmarks::BookmarkPermanentNode> {
        return nullptr;  // no policy-managed bookmarks
      });
}

bool VelocityBookmarkClient::IsSyncFeatureEnabledIncludingBookmarks() {
  return false;
}

bool VelocityBookmarkClient::CanSetPermanentNodeTitle(
    const bookmarks::BookmarkNode*) {
  return false;
}

bool VelocityBookmarkClient::IsNodeManaged(const bookmarks::BookmarkNode*) {
  return false;
}

bookmarks::BookmarkFormFactor VelocityBookmarkClient::GetBookmarkFormFactor() {
  return bookmarks::BookmarkFormFactor::kDesktop;
}

std::string
VelocityBookmarkClient::EncodeLocalOrSyncableBookmarkSyncMetadata() {
  return std::string();
}

std::string VelocityBookmarkClient::EncodeAccountBookmarkSyncMetadata() {
  return std::string();
}

void VelocityBookmarkClient::DecodeLocalOrSyncableBookmarkSyncMetadata(
    const std::string&,
    const base::RepeatingClosure&) {}

bookmarks::BookmarkClient::DecodeAccountBookmarkSyncMetadataResult
VelocityBookmarkClient::DecodeAccountBookmarkSyncMetadata(
    const std::string&,
    const base::RepeatingClosure&) {
  return DecodeAccountBookmarkSyncMetadataResult::kSuccess;
}

void VelocityBookmarkClient::OnBookmarkNodeRemovedUndoable(
    const bookmarks::BookmarkNode*,
    size_t,
    std::unique_ptr<bookmarks::BookmarkNode>) {}  // no undo yet; node freed

void VelocityBookmarkClient::SchedulePersistentTimerForDailyMetrics(
    base::RepeatingClosure) {}  // no metrics

void VelocityBookmarkClient::GetEncryptor(
    base::OnceCallback<void(scoped_refptr<os_crypt_async::Encryptor>)>
        callback) {
  os_crypt_->GetInstance(std::move(callback));
}

}  // namespace velocity
