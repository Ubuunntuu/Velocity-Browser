#ifndef VELOCITY_BROWSER_DOWNLOAD_HISTORY_STORE_H_
#define VELOCITY_BROWSER_DOWNLOAD_HISTORY_STORE_H_

#include <cstdint>
#include <map>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/download/public/common/download_item.h"
#include "components/history/core/browser/download_row.h"
#include "content/public/browser/download_manager.h"

namespace history {
class HistoryService;
}

// Keeps the download list across restarts. Every download of a regular
// profile is mirrored into the profile's history database (the same
// "History" SQLite file and the same download tables Chrome uses, written
// on history's own background sequence), and the saved list is handed back
// to the DownloadManager at startup. Private profiles have no history
// service and never get one of these: their downloads are forgotten when
// the window closes.
//
// "Clear history"/"Clear downloads" removes items from the DownloadManager,
// which removes them here too.
namespace velocity {

// The database row for `item` (what Chrome stores, minus extension/web-app
// fields VELOCITY doesn't have).
history::DownloadRow DownloadRowFor(download::DownloadItem* item);

class DownloadHistoryStore : public content::DownloadManager::Observer,
                             public download::DownloadItem::Observer {
 public:
  DownloadHistoryStore(content::DownloadManager* manager,
                       history::HistoryService* history);
  ~DownloadHistoryStore() override;
  DownloadHistoryStore(const DownloadHistoryStore&) = delete;
  DownloadHistoryStore& operator=(const DownloadHistoryStore&) = delete;

  // content::DownloadManager::Observer
  void OnDownloadCreated(content::DownloadManager* manager,
                         download::DownloadItem* item) override;
  void ManagerGoingDown(content::DownloadManager* manager) override;

  // download::DownloadItem::Observer
  void OnDownloadUpdated(download::DownloadItem* item) override;
  void OnDownloadRemoved(download::DownloadItem* item) override;
  void OnDownloadDestroyed(download::DownloadItem* item) override;

 private:
  void OnQueried(std::vector<history::DownloadRow> rows);
  void Load(std::vector<history::DownloadRow> rows);
  void Track(download::DownloadItem* item);

  raw_ptr<content::DownloadManager> manager_;
  raw_ptr<history::HistoryService> history_;
  // Set while a saved download is being re-created: its creation is not a
  // new download to insert.
  uint32_t loading_id_ = download::DownloadItem::kInvalidId;
  // What the database holds for each observed item, by download id (so
  // unchanged updates aren't written again).
  std::map<uint32_t, history::DownloadRow> saved_;
  base::WeakPtrFactory<DownloadHistoryStore> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_DOWNLOAD_HISTORY_STORE_H_
