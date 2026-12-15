#ifndef VELOCITY_BROWSER_FILTER_LIST_UPDATER_H_
#define VELOCITY_BROWSER_FILTER_LIST_UPDATER_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "url/gurl.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

// Keeps one public filter list fresh: loads the saved copy at startup,
// downloads a new one when it's older than `max_age` (no cookies), rejects
// broken downloads, and hands each successfully built index (read-only
// shared memory, built off the UI thread) to `on_ready`. `on_ready` also
// runs once with null when the saved copy couldn't be used at startup, so
// owners combining several lists know the initial load is over.
namespace velocity {

class FilterListUpdater {
 public:
  struct Built {
    base::ReadOnlySharedMemoryRegion region;
    size_t rules = 0;
    int checksum = 0;  // for lists that carry one (ads)
    base::Time modified;
  };
  // Runs on the thread pool (blocking allowed): text -> index, or null if
  // the list is unusable. `list_path` lets it keep a cache next to it.
  using BuildFn = base::RepeatingCallback<std::unique_ptr<Built>(
      const base::FilePath& list_path,
      std::string_view text,
      base::Time modified)>;
  using FactoryGetter =
      base::RepeatingCallback<scoped_refptr<network::SharedURLLoaderFactory>()>;

  FilterListUpdater(std::string name,
                    GURL url,
                    base::FilePath path,
                    size_t max_bytes,
                    net::NetworkTrafficAnnotationTag annotation,
                    BuildFn build,
                    FactoryGetter factory,
                    base::RepeatingCallback<void(const Built*)> on_ready,
                    base::TimeDelta max_age = base::Days(4));
  ~FilterListUpdater();

  const Built* current() const { return current_.get(); }

 private:
  void OnBuilt(bool downloaded, std::unique_ptr<Built> built);
  void MaybeDownload();
  void OnDownloaded(std::optional<std::string> body);

  const std::string name_;
  const GURL url_;
  const base::FilePath path_;
  const size_t max_bytes_;
  const base::TimeDelta max_age_;
  const net::NetworkTrafficAnnotationTag annotation_;
  BuildFn build_;
  FactoryGetter factory_;
  base::RepeatingCallback<void(const Built*)> on_ready_;
  std::unique_ptr<Built> current_;
  bool loading_ = true;
  std::unique_ptr<network::SimpleURLLoader> download_;
  base::RepeatingTimer refresh_timer_;
  base::WeakPtrFactory<FilterListUpdater> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_FILTER_LIST_UPDATER_H_
