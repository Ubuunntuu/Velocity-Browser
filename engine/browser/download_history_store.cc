#include "velocity/browser/download_history_store.h"

#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "components/download/public/common/download_utils.h"
#include "components/history/content/browser/download_conversions.h"
#include "components/history/core/browser/history_service.h"
#include "content/public/browser/storage_partition_config.h"

namespace velocity {

history::DownloadRow DownloadRowFor(download::DownloadItem* item) {
  history::DownloadRow row;
  row.current_path = item->GetFullPath();
  row.target_path = item->GetTargetFilePath();
  row.url_chain = item->GetUrlChain();
  row.referrer_url = item->GetReferrerUrl();
  row.embedder_download_data = item->GetSerializedEmbedderDownloadData();
  row.tab_url = item->GetTabUrl();
  row.tab_referrer_url = item->GetTabReferrerUrl();
  row.mime_type = item->GetMimeType();
  row.original_mime_type = item->GetOriginalMimeType();
  row.start_time = item->GetStartTime();
  row.end_time = item->GetEndTime();
  row.etag = item->GetETag();
  row.last_modified = item->GetLastModifiedTime();
  row.received_bytes = item->GetReceivedBytes();
  row.total_bytes = item->GetTotalBytes();
  row.state = history::ToHistoryDownloadState(item->GetState());
  row.danger_type = history::ToHistoryDownloadDangerType(item->GetDangerType());
  row.interrupt_reason =
      history::ToHistoryDownloadInterruptReason(item->GetLastReason());
  row.id = history::ToHistoryDownloadId(item->GetId());
  row.guid = item->GetGuid();
  row.opened = item->GetOpened();
  row.last_access_time = item->GetLastAccessTime();
  row.transient = item->IsTransient();
  row.download_slice_info = history::GetHistoryDownloadSliceInfos(*item);
  // A data: URL can be megabytes; keep only its start.
  download::TruncateDataUrlAtTheEndIfNeeded(&row.url_chain);
  return row;
}

DownloadHistoryStore::DownloadHistoryStore(content::DownloadManager* manager,
                                           history::HistoryService* history)
    : manager_(manager), history_(history) {
  manager_->AddObserver(this);
  // The database is read on history's sequence; the list appears when the
  // answer comes back (DownloadManager waits for it before it reports
  // itself initialized).
  history_->QueryDownloads(base::BindOnce(&DownloadHistoryStore::OnQueried,
                                          weak_factory_.GetWeakPtr()));
}

DownloadHistoryStore::~DownloadHistoryStore() {
  if (!manager_) return;
  manager_->RemoveObserver(this);
  content::DownloadManager::DownloadVector items;
  manager_->GetAllDownloads(&items);
  for (download::DownloadItem* item : items) item->RemoveObserver(this);
}

void DownloadHistoryStore::OnQueried(std::vector<history::DownloadRow> rows) {
  if (!manager_) return;
  manager_->OnHistoryQueryComplete(base::BindOnce(
      &DownloadHistoryStore::Load, weak_factory_.GetWeakPtr(), std::move(rows)));
}

void DownloadHistoryStore::Load(std::vector<history::DownloadRow> rows) {
  if (!manager_) return;
  std::set<history::DownloadId> drop;
  for (const history::DownloadRow& row : rows) {
    if (row.target_path.empty() || row.url_chain.empty()) {
      drop.insert(row.id);  // never got a file name: nothing to show
      continue;
    }
    content::StoragePartitionConfig partition =
        row.embedder_download_data.empty()
            ? manager_->GetStoragePartitionConfigForSiteUrl(row.site_url)
            : manager_->SerializedEmbedderDownloadDataToStoragePartitionConfig(
                  row.embedder_download_data);
    std::vector<GURL> url_chain = row.url_chain;
    download::TruncateDataUrlAtTheEndIfNeeded(&url_chain);
    loading_id_ = history::ToContentDownloadId(row.id);
    download::DownloadItem* item = manager_->CreateDownloadItem(
        row.guid, loading_id_, row.current_path, row.target_path, url_chain,
        row.referrer_url, partition, row.tab_url, row.tab_referrer_url,
        std::nullopt, row.mime_type, row.original_mime_type, row.start_time,
        row.end_time, row.etag, row.last_modified, row.received_bytes,
        row.total_bytes, /*hash=*/std::string(),
        history::ToContentDownloadState(row.state),
        history::ToContentDownloadDangerType(row.danger_type),
        history::ToContentDownloadInterruptReason(row.interrupt_reason),
        row.opened, row.last_access_time, row.transient,
        history::ToContentReceivedSlices(row.download_slice_info),
        /*display_name=*/base::FilePath());
    loading_id_ = download::DownloadItem::kInvalidId;
    if (!item) {
      drop.insert(row.id);  // the manager chose to forget it (too old)
      continue;
    }
    saved_[item->GetId()] = row;
  }
  if (!drop.empty()) history_->RemoveDownloads(drop);
  manager_->PostInitialization(
      content::DownloadManager::DOWNLOAD_INITIALIZATION_DEPENDENCY_HISTORY_DB);
  // Completed files deleted since last time show as removed.
  manager_->CheckForHistoryFilesRemoval();
  VLOG(1) << "Download list: " << saved_.size() << " restored";
}

void DownloadHistoryStore::OnDownloadCreated(content::DownloadManager* manager,
                                             download::DownloadItem* item) {
  if (item->GetId() == loading_id_) {
    item->AddObserver(this);  // restored: already in the database
    return;
  }
  Track(item);
}

void DownloadHistoryStore::Track(download::DownloadItem* item) {
  item->AddObserver(this);
  if (item->IsTransient()) return;  // not shown in the list: not kept
  history::DownloadRow row = DownloadRowFor(item);
  history_->CreateDownload(row, base::BindOnce([](bool ok) {
                             LOG_IF(WARNING, !ok)
                                 << "Couldn't save a download to the list";
                           }));
  saved_[item->GetId()] = std::move(row);
}

void DownloadHistoryStore::OnDownloadUpdated(download::DownloadItem* item) {
  auto it = saved_.find(item->GetId());
  if (it == saved_.end()) return;
  history::DownloadRow row = DownloadRowFor(item);
  if (row == it->second) return;
  // Commit right away when the file moves (so a crash never leaves a file
  // the list doesn't know about) or the download finishes; progress ticks
  // are batched by the history backend.
  const bool now = row.current_path != it->second.current_path ||
                   row.state != it->second.state;
  history_->UpdateDownload(row, now);
  it->second = std::move(row);
}

void DownloadHistoryStore::OnDownloadRemoved(download::DownloadItem* item) {
  auto it = saved_.find(item->GetId());
  if (it == saved_.end()) return;
  history_->RemoveDownloads({it->second.id});
  saved_.erase(it);
}

void DownloadHistoryStore::OnDownloadDestroyed(download::DownloadItem* item) {
  // Shutdown (or after removal): the database keeps what it has.
  item->RemoveObserver(this);
  saved_.erase(item->GetId());
}

void DownloadHistoryStore::ManagerGoingDown(content::DownloadManager* manager) {
  content::DownloadManager::DownloadVector items;
  manager_->GetAllDownloads(&items);
  for (download::DownloadItem* item : items) item->RemoveObserver(this);
  manager_->RemoveObserver(this);
  manager_ = nullptr;
}

}  // namespace velocity
