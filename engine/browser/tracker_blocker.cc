#include "velocity/browser/tracker_blocker.h"

#include <algorithm>

#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browser_context.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "url/gurl.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/tracker_learning.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/common/tracker_index.h"

namespace velocity {

namespace {

TrackerBlocker* g_instance = nullptr;

constexpr char kListUrl[] = "https://easylist.to/easylist/easyprivacy.txt";
constexpr base::TimeDelta kMaxAge = base::Days(4);
constexpr size_t kMaxListBytes = 4 * 1024 * 1024;
// A real EasyPrivacy has ~47k domain rules; far fewer means a broken file.
constexpr size_t kMinRules = 1000;

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("velocity_tracker_list", R"(
      semantics {
        sender: "VELOCITY tracker blocking"
        description: "Downloads the public EasyPrivacy filter list."
        trigger: "At most every 4 days while tracker blocking is on."
        data: "None. No cookies or credentials are sent."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting: "Settings › Privacy › Block trackers"
      })");

PrefService* PrefsOf(content::BrowserContext* ctx) {
  return static_cast<VelocityBrowserContext*>(ctx)->prefs();
}

}  // namespace

struct TrackerBlocker::Loaded {
  base::ReadOnlySharedMemoryRegion region;
  size_t rules = 0;
  base::Time modified;
};

namespace {

// Parse + index + copy into shared memory. Blocking; thread pool only.
std::unique_ptr<TrackerBlocker::Loaded> BuildFromText(std::string_view text,
                                                      base::Time modified) {
  TrackerRules rules = ParseFilterList(text);
  if (rules.block.size() < kMinRules) return nullptr;
  std::vector<uint8_t> index = BuildTrackerIndex(rules);
  base::MappedReadOnlyRegion shm =
      base::ReadOnlySharedMemoryRegion::Create(index.size());
  if (!shm.IsValid()) return nullptr;
  shm.mapping.GetMemoryAsSpan<uint8_t>().copy_from(index);
  auto loaded = std::make_unique<TrackerBlocker::Loaded>();
  loaded->region = std::move(shm.region);
  loaded->rules = rules.block.size();
  loaded->modified = modified;
  return loaded;
}

std::unique_ptr<TrackerBlocker::Loaded> LoadFromDisk(base::FilePath path) {
  std::string text;
  base::File::Info info;
  if (!base::GetFileInfo(path, &info) ||
      !base::ReadFileToStringWithMaxSize(path, &text, kMaxListBytes)) {
    return nullptr;
  }
  return BuildFromText(text, info.last_modified);
}

std::unique_ptr<TrackerBlocker::Loaded> SaveAndBuild(base::FilePath path,
                                                     std::string text) {
  auto loaded = BuildFromText(text, base::Time::Now());
  if (!loaded) return nullptr;  // keep the old file
  base::CreateDirectory(path.DirName());
  base::ImportantFileWriter::WriteFileAtomically(path, text);
  return loaded;
}

}  // namespace

TrackerBlocker::TrackerBlocker(const base::FilePath& user_data_dir,
                               FactoryGetter factory)
    : list_path_(user_data_dir.Append("Tracker Lists")
                     .Append("easyprivacy.txt")),
      factory_(std::move(factory)) {
  g_instance = this;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&LoadFromDisk, list_path_),
      base::BindOnce(&TrackerBlocker::OnLoaded, weak_factory_.GetWeakPtr()));
  refresh_timer_.Start(FROM_HERE, base::Minutes(30),  // cheap when fresh
                       base::BindRepeating(&TrackerBlocker::MaybeDownload,
                                           base::Unretained(this)));
}

TrackerBlocker::~TrackerBlocker() {
  g_instance = nullptr;
}

// static
TrackerBlocker* TrackerBlocker::Get() {
  return g_instance;
}

// static
std::string TrackerBlocker::SiteFor(const GURL& url) {
  std::string site = net::registry_controlled_domains::GetDomainAndRegistry(
      url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return site.empty() ? std::string(url.host()) : site;
}

bool TrackerBlocker::IsAllowedOn(content::BrowserContext* ctx,
                                 const std::string& site) {
  const base::ListValue& list =
      PrefsOf(ctx)->GetList(prefs::kTrackerAllowedSites);
  return std::find(list.begin(), list.end(), base::Value(site)) != list.end();
}

void TrackerBlocker::SetAllowedOn(content::BrowserContext* ctx,
                                  const std::string& site,
                                  bool allowed) {
  if (site.empty() || site.size() > 253) return;
  {
    ScopedListPrefUpdate update(PrefsOf(ctx), prefs::kTrackerAllowedSites);
    update->EraseValue(base::Value(site));
    if (allowed) update->Append(site);
  }
  PolicyChanged(ctx);
}

void TrackerBlocker::PolicyChanged(content::BrowserContext* ctx) {
  // A private profile shares its parent's settings: refresh both.
  auto* changed = static_cast<VelocityBrowserContext*>(ctx)->original();
  for (auto& [host, remote] : remotes_) {
    if (static_cast<VelocityBrowserContext*>(host->GetBrowserContext())
            ->original() == changed) {
      SendPolicy(host, remote.get());
    }
  }
}

void TrackerBlocker::RecordSighting(content::BrowserContext* ctx,
                                    const std::string& tracker,
                                    const std::string& first_party) {
  PrefService* prefs = PrefsOf(ctx);
  if (!prefs->GetBoolean(prefs::kLearnTrackers) ||
      !prefs->GetBoolean(prefs::kBlockTrackers)) {
    return;
  }
  const base::Value tracker_value(tracker);
  for (const char* list : {prefs::kLearnedTrackers, prefs::kUnlearnedTrackers}) {
    if (std::ranges::find(prefs->GetList(list), tracker_value) !=
        prefs->GetList(list).end()) {
      return;  // already learned, or the user said no
    }
  }
  base::DictValue seen = prefs->GetDict(prefs::kTrackerSightings).Clone();
  const bool learned =
      velocity::RecordSighting(seen, tracker, HashSiteForLearning(first_party));
  prefs->SetDict(prefs::kTrackerSightings, std::move(seen));
  if (!learned) return;
  base::ListValue list = prefs->GetList(prefs::kLearnedTrackers).Clone();
  if (list.size() >= kMaxLearnedTrackers) list.erase(list.begin());
  list.Append(tracker);
  prefs->SetList(prefs::kLearnedTrackers, std::move(list));
  LOG(WARNING) << "VELOCITY learned tracker: " << tracker;
  PolicyChanged(ctx);
}

void TrackerBlocker::Unlearn(content::BrowserContext* ctx,
                             const std::string& tracker) {
  PrefService* prefs = PrefsOf(ctx);
  base::ListValue learned = prefs->GetList(prefs::kLearnedTrackers).Clone();
  learned.EraseValue(base::Value(tracker));
  prefs->SetList(prefs::kLearnedTrackers, std::move(learned));
  base::ListValue never = prefs->GetList(prefs::kUnlearnedTrackers).Clone();
  if (std::ranges::find(never, base::Value(tracker)) == never.end())
    never.Append(tracker);
  prefs->SetList(prefs::kUnlearnedTrackers, std::move(never));
  PolicyChanged(ctx);
}

void TrackerBlocker::ForgetLearned(content::BrowserContext* ctx) {
  PrefService* prefs = PrefsOf(ctx);
  prefs->ClearPref(prefs::kLearnedTrackers);
  prefs->ClearPref(prefs::kUnlearnedTrackers);
  prefs->ClearPref(prefs::kTrackerSightings);
  PolicyChanged(ctx);
}

void TrackerBlocker::ForgetSightings(content::BrowserContext* ctx) {
  PrefsOf(ctx)->ClearPref(prefs::kTrackerSightings);
}

void TrackerBlocker::OnLoaded(std::unique_ptr<Loaded> loaded) {
  loading_ = false;
  if (loaded) {
    region_ = std::move(loaded->region);
    rule_count_ = loaded->rules;
    list_updated_ = loaded->modified;
    for (auto& [host, remote] : remotes_) SendList(remote.get());
  }
  MaybeDownload();
}

void TrackerBlocker::MaybeDownload() {
  if (loading_ || download_) return;
  if (region_.IsValid() && base::Time::Now() - list_updated_ < kMaxAge) return;
  scoped_refptr<network::SharedURLLoaderFactory> factory = factory_.Run();
  if (!factory) return;  // no profile loaded yet; the timer retries
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(kListUrl);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  download_ = network::SimpleURLLoader::Create(std::move(request), kAnnotation);
  download_->DownloadToString(
      factory.get(),
      base::BindOnce(&TrackerBlocker::OnDownloaded, base::Unretained(this)),
      kMaxListBytes);
}

void TrackerBlocker::OnDownloaded(std::optional<std::string> body) {
  download_.reset();
  if (!body) {
    LOG(WARNING) << "VELOCITY: tracker list download failed";
    return;  // retried by the timer
  }
  loading_ = true;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&SaveAndBuild, list_path_, std::move(*body)),
      base::BindOnce(
          [](base::WeakPtr<TrackerBlocker> self,
             std::unique_ptr<Loaded> loaded) {
            if (!self) return;
            self->loading_ = false;
            if (!loaded) {
              LOG(WARNING) << "VELOCITY: downloaded tracker list rejected";
              return;
            }
            self->OnLoaded(std::move(loaded));
          },
          weak_factory_.GetWeakPtr()));
}

void TrackerBlocker::SendList(mojom::TrackerFilter* filter) {
  // An invalid region means "no list yet".
  filter->SetList(region_.IsValid() ? region_.Duplicate()
                                    : base::ReadOnlySharedMemoryRegion());
}

void TrackerBlocker::SendPolicy(content::RenderProcessHost* host,
                                mojom::TrackerFilter* filter) {
  PrefService* prefs = PrefsOf(host->GetBrowserContext());
  std::vector<std::string> sites;
  for (const base::Value& v : prefs->GetList(prefs::kTrackerAllowedSites)) {
    if (v.is_string()) sites.push_back(v.GetString());
  }
  filter->SetPolicy(prefs->GetBoolean(prefs::kBlockTrackers),
                    std::move(sites));
  filter->SetFingerprintRandomization(
      prefs->GetBoolean(prefs::kRandomizeFingerprints));
  std::vector<std::string> learned;
  if (prefs->GetBoolean(prefs::kBlockTrackers)) {
    for (const base::Value& v : prefs->GetList(prefs::kLearnedTrackers)) {
      if (v.is_string()) learned.push_back(v.GetString());
    }
  }
  filter->SetLearnedTrackers(std::move(learned));
}

void TrackerBlocker::OnRenderProcessHostCreated(
    content::RenderProcessHost* host) {
  // Also called when a host is reused for a new process: rebind.
  if (!hosts_.IsObservingSource(host)) hosts_.AddObservation(host);
  mojo::Remote<mojom::TrackerFilter> remote;
  host->BindReceiver(remote.BindNewPipeAndPassReceiver());
  SendList(remote.get());
  SendPolicy(host, remote.get());
  remotes_[host] = std::move(remote);
}

void TrackerBlocker::RenderProcessHostDestroyed(
    content::RenderProcessHost* host) {
  hosts_.RemoveObservation(host);
  remotes_.erase(host);
}

}  // namespace velocity
