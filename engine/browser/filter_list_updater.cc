#include "velocity/browser/filter_list_updater.h"

#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/check_op.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"

namespace velocity {

namespace {

std::unique_ptr<FilterListUpdater::Built> LoadFromDisk(
    FilterListUpdater::BuildFn build,
    base::FilePath path,
    size_t max_bytes) {
  std::string text;
  base::File::Info info;
  if (!base::GetFileInfo(path, &info) ||
      !base::ReadFileToStringWithMaxSize(path, &text, max_bytes)) {
    return nullptr;
  }
  return build.Run(path, text, info.last_modified);
}

std::unique_ptr<FilterListUpdater::Built> SaveAndBuild(
    FilterListUpdater::BuildFn build,
    base::FilePath path,
    std::string text) {
  base::CreateDirectory(path.DirName());
  auto built = build.Run(path, text, base::Time::Now());
  if (!built) return nullptr;  // keep the old file
  base::ImportantFileWriter::WriteFileAtomically(path, text);
  return built;
}

}  // namespace

FilterListUpdater::FilterListUpdater(
    std::string name,
    GURL url,
    base::FilePath path,
    size_t max_bytes,
    net::NetworkTrafficAnnotationTag annotation,
    BuildFn build,
    FactoryGetter factory,
    base::RepeatingCallback<void(const Built*)> on_ready,
    base::TimeDelta max_age)
    : name_(std::move(name)),
      url_(std::move(url)),
      path_(std::move(path)),
      max_bytes_(max_bytes),
      max_age_(max_age),
      annotation_(annotation),
      build_(std::move(build)),
      factory_(std::move(factory)),
      on_ready_(std::move(on_ready)) {
  // DownloadToString can't fetch more than this.
  CHECK_LE(max_bytes_, network::SimpleURLLoader::kMaxBoundedStringDownloadSize);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&LoadFromDisk, build_, path_, max_bytes_),
      base::BindOnce(&FilterListUpdater::OnBuilt, weak_factory_.GetWeakPtr(),
                     /*downloaded=*/false));
  refresh_timer_.Start(FROM_HERE, base::Minutes(30),  // cheap when fresh
                       base::BindRepeating(&FilterListUpdater::MaybeDownload,
                                           base::Unretained(this)));
}

FilterListUpdater::~FilterListUpdater() = default;

void FilterListUpdater::OnBuilt(bool downloaded, std::unique_ptr<Built> built) {
  loading_ = false;
  if (built) {
    current_ = std::move(built);
    on_ready_.Run(current_.get());
  } else if (downloaded) {
    LOG(WARNING) << "VELOCITY: downloaded " << name_ << " rejected";
  } else {
    on_ready_.Run(nullptr);  // nothing usable saved yet
  }
  if (!downloaded) MaybeDownload();
}

void FilterListUpdater::MaybeDownload() {
  if (loading_ || download_) return;
  if (current_ && base::Time::Now() - current_->modified < max_age_) return;
  scoped_refptr<network::SharedURLLoaderFactory> factory = factory_.Run();
  if (!factory) return;  // no profile loaded yet; the timer retries
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url_;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  download_ = network::SimpleURLLoader::Create(std::move(request), annotation_);
  download_->DownloadToString(
      factory.get(),
      base::BindOnce(&FilterListUpdater::OnDownloaded, base::Unretained(this)),
      max_bytes_);
}

void FilterListUpdater::OnDownloaded(std::optional<std::string> body) {
  download_.reset();
  if (!body) {
    LOG(WARNING) << "VELOCITY: " << name_ << " download failed";
    return;  // retried by the timer
  }
  loading_ = true;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&SaveAndBuild, build_, path_, std::move(*body)),
      base::BindOnce(&FilterListUpdater::OnBuilt, weak_factory_.GetWeakPtr(),
                     /*downloaded=*/true));
}

}  // namespace velocity
