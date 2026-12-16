#include "velocity/browser/tracker_blocker.h"

#include <algorithm>
#include <array>

#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "content/public/browser/browser_context.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "velocity/browser/filter_list_updater.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/tracker_learning.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/common/ad_index.h"
#include "velocity/common/tracker_index.h"

namespace velocity {

namespace {

TrackerBlocker* g_instance = nullptr;

constexpr char kListUrl[] = "https://easylist.to/easylist/easyprivacy.txt";
// Ad lists, in the order they are combined. uBlock Origin's own lists
// (filters, privacy, badware, quick fixes) add rules EasyList doesn't
// have; "unbreak" holds its exceptions for pages the lists would break.
struct AdListSource {
  const char* file;
  const char* url;
};
constexpr auto kAdLists = std::to_array<AdListSource>({
    {"easylist.txt", "https://easylist.to/easylist/easylist.txt"},
    {"ublock-filters.txt",
     "https://ublockorigin.github.io/uAssets/filters/filters.txt"},
    {"ublock-privacy.txt",
     "https://ublockorigin.github.io/uAssets/filters/privacy.txt"},
    {"ublock-badware.txt",
     "https://ublockorigin.github.io/uAssets/filters/badware.txt"},
    {"ublock-quick-fixes.txt",
     "https://ublockorigin.github.io/uAssets/filters/quick-fixes.txt"},
    {"ublock-unbreak.txt",
     "https://ublockorigin.github.io/uAssets/filters/unbreak.txt"},
});
constexpr char kAdIndexFile[] = "ads.index";
constexpr size_t kMaxListBytes = 4 * 1024 * 1024;
// EasyList is ~2 MB; DownloadToString's own ceiling is 5 MB.
constexpr size_t kMaxAdListBytes =
    network::SimpleURLLoader::kMaxBoundedStringDownloadSize;
// A real EasyPrivacy has ~47k domain rules and EasyList tens of thousands
// of URL rules; far fewer means a broken file.
constexpr size_t kMinRules = 1000;
constexpr size_t kMinAdRules = 5000;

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

constexpr net::NetworkTrafficAnnotationTag kAdAnnotation =
    net::DefineNetworkTrafficAnnotation("velocity_ad_list", R"(
      semantics {
        sender: "VELOCITY ad blocking"
        description:
          "Downloads public ad filter lists (EasyList, uBlock Origin's)."
        trigger: "At most every 4 days."
        data: "None. No cookies or credentials are sent."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting: "Settings › Privacy › Block ads"
      })");

PrefService* PrefsOf(content::BrowserContext* ctx) {
  return static_cast<VelocityBrowserContext*>(ctx)->prefs();
}

std::unique_ptr<FilterListUpdater::Built> ToSharedMemory(
    base::span<const uint8_t> index,
    size_t rules,
    int checksum,
    base::Time modified) {
  base::MappedReadOnlyRegion shm =
      base::ReadOnlySharedMemoryRegion::Create(index.size());
  if (!shm.IsValid()) return nullptr;
  shm.mapping.GetMemoryAsSpan<uint8_t>().copy_from(index);
  auto built = std::make_unique<FilterListUpdater::Built>();
  built->region = std::move(shm.region);
  built->rules = rules;
  built->checksum = checksum;
  built->modified = modified;
  return built;
}

// EasyPrivacy: parse + index. Blocking; thread pool only.
std::unique_ptr<FilterListUpdater::Built> BuildTrackers(
    const base::FilePath&,
    std::string_view text,
    base::Time modified) {
  TrackerRules rules = ParseFilterList(text);
  if (rules.block.size() < kMinRules) return nullptr;
  std::vector<uint8_t> index = BuildTrackerIndex(rules);
  return ToSharedMemory(index, rules.block.size(), 0, modified);
}

// One ad list: only checked here (it's a filter list, not an error page);
// the lists are parsed together by BuildAds.
std::unique_ptr<FilterListUpdater::Built> CheckAdList(const base::FilePath&,
                                                      std::string_view text,
                                                      base::Time modified) {
  if (text.size() < 512 || (!text.starts_with("[Adblock") &&
                            !text.starts_with("!"))) {
    return nullptr;
  }
  auto built = std::make_unique<FilterListUpdater::Built>();
  built->modified = modified;
  return built;
}

}  // namespace

struct TrackerBlocker::AdsBuilt {
  base::ReadOnlySharedMemoryRegion region;
  size_t url_rules = 0;
  size_t style_rules = 0;
  size_t redirect_rules = 0;
  size_t scriptlet_rules = 0;  // incl. procedural hiding rules
  int checksum = 0;
};

namespace {

// Reads the saved ad lists and indexes them together. The index takes a
// few hundred ms to build, so it is cached ("ads.index") and rebuilt only
// when a list changes. Blocking; thread pool only.
std::unique_ptr<TrackerBlocker::AdsBuilt> BuildAds(base::FilePath dir) {
  std::vector<std::string> texts;
  for (const AdListSource& source : kAdLists) {
    std::string text;
    if (base::ReadFileToStringWithMaxSize(dir.Append(source.file), &text,
                                          kMaxAdListBytes)) {
      texts.push_back(std::move(text));
    }
  }
  std::vector<std::string_view> lists(texts.begin(), texts.end());
  const uint64_t hash = HashAdLists(lists);
  const base::FilePath cache_path = dir.Append(kAdIndexFile);
  std::optional<AdIndex> index;
  if (std::optional<std::vector<uint8_t>> cache =
          base::ReadFileToBytes(cache_path)) {
    index = ParseAdIndexCache(*cache, hash);
  }
  if (!index) {
    index = BuildAdIndex(lists, kMinAdRules);
    if (!index) return nullptr;
    base::ImportantFileWriter::WriteFileAtomically(
        cache_path, base::as_string_view(SerializeAdIndexCache(*index, hash)));
  }
  std::unique_ptr<FilterListUpdater::Built> shm = ToSharedMemory(
      PackAdIndex(*index), index->url_rules, index->checksum, {});
  if (!shm) return nullptr;
  auto built = std::make_unique<TrackerBlocker::AdsBuilt>();
  built->region = std::move(shm->region);
  built->url_rules = index->url_rules;
  built->style_rules = index->style_rules;
  built->redirect_rules = index->redirect_rules;
  built->scriptlet_rules = index->scriptlet_rules;
  built->checksum = index->checksum;
  return built;
}

}  // namespace

TrackerBlocker::TrackerBlocker(const base::FilePath& user_data_dir,
                               FactoryGetter factory) {
  g_instance = this;
  const base::FilePath dir = user_data_dir.Append("Tracker Lists");
  lists_dir_ = dir;
  // The updaters are owned by `this`: Unretained is safe.
  trackers_ = std::make_unique<FilterListUpdater>(
      "tracker list", GURL(kListUrl), dir.Append("easyprivacy.txt"),
      kMaxListBytes, kAnnotation, base::BindRepeating(&BuildTrackers), factory,
      base::BindRepeating(
          [](TrackerBlocker* self, const FilterListUpdater::Built* built) {
            if (built) self->OnListReady();
          },
          base::Unretained(this)));
  ad_list_started_.assign(kAdLists.size(), false);
  for (size_t i = 0; i < kAdLists.size(); ++i) {
    const AdListSource& source = kAdLists[i];
    ad_lists_.push_back(std::make_unique<FilterListUpdater>(
        source.file, GURL(source.url), dir.Append(source.file),
        kMaxAdListBytes, kAdAnnotation, base::BindRepeating(&CheckAdList),
        factory,
        base::BindRepeating(
            [](TrackerBlocker* self, size_t list,
               const FilterListUpdater::Built* built) {
              self->OnAdListReady(list, built != nullptr);
            },
            base::Unretained(this), i)));
  }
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

size_t TrackerBlocker::rule_count() const {
  return trackers_->current() ? trackers_->current()->rules : 0;
}

size_t TrackerBlocker::ad_rule_count() const {
  return ads_ ? ads_->url_rules : 0;
}

void TrackerBlocker::OnAdListReady(size_t list, bool loaded) {
  const bool all_started_before = std::ranges::all_of(
      ad_list_started_, [](bool started) { return started; });
  ad_list_started_[list] = true;
  // Startup: build once every saved list has been read.
  if (!std::ranges::all_of(ad_list_started_,
                           [](bool started) { return started; })) {
    return;
  }
  if (loaded || !all_started_before) RebuildAds();
}

void TrackerBlocker::RebuildAds() {
  if (ads_building_) {
    ads_dirty_ = true;
    return;
  }
  ads_building_ = true;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&BuildAds, lists_dir_),
      base::BindOnce(&TrackerBlocker::OnAdsBuilt, weak_factory_.GetWeakPtr()));
}

void TrackerBlocker::OnAdsBuilt(std::unique_ptr<AdsBuilt> built) {
  ads_building_ = false;
  if (built) {
    LOG(WARNING) << "VELOCITY ad blocking: " << built->url_rules
                 << " URL rules, " << built->style_rules << " hiding rules, "
                 << built->scriptlet_rules << " scriptlet/procedural rules, "
                 << built->redirect_rules << " redirect rules";
    ad_matcher_.reset();
    ad_mapping_ = built->region.Map();
    std::optional<AdIndexView> view;
    if (ad_mapping_.IsValid())
      view = UnpackAdIndex(ad_mapping_.GetMemoryAsSpan<uint8_t>());
    if (view) {
      ad_matcher_ = std::make_unique<subresource_filter::IndexedRulesetMatcher>(
          view->main);
    }
    ads_ = std::move(built);
    OnListReady();
  }
  if (ads_dirty_) {
    ads_dirty_ = false;
    RebuildAds();
  }
}

bool TrackerBlocker::ShouldBlockAdFrame(content::BrowserContext* ctx,
                                        const GURL& url,
                                        const url::Origin& parent,
                                        const GURL& top) {
  if (!ad_matcher_ || !url.SchemeIsHTTPOrHTTPS() ||
      !PrefsOf(ctx)->GetBoolean(prefs::kBlockAds) ||
      IsAllowedOn(ctx, SiteFor(top))) {
    return false;
  }
  return IsAdRequest(*ad_matcher_, url, parent,
                     url_pattern_index::proto::ELEMENT_TYPE_SUBDOCUMENT);
}

void TrackerBlocker::OnListReady() {
  for (auto& [host, remote] : remotes_) SendLists(remote.get());
}

void TrackerBlocker::SendLists(mojom::TrackerFilter* filter) {
  // An invalid region means "no list yet".
  const FilterListUpdater::Built* t = trackers_ ? trackers_->current() : nullptr;
  filter->SetList(t ? t->region.Duplicate()
                    : base::ReadOnlySharedMemoryRegion());
  filter->SetAdList(ads_ ? ads_->region.Duplicate()
                         : base::ReadOnlySharedMemoryRegion(),
                    ads_ ? ads_->checksum : 0);
}

void TrackerBlocker::SendPolicy(content::RenderProcessHost* host,
                                mojom::TrackerFilter* filter) {
  PrefService* prefs = PrefsOf(host->GetBrowserContext());
  std::vector<std::string> sites;
  for (const base::Value& v : prefs->GetList(prefs::kTrackerAllowedSites)) {
    if (v.is_string()) sites.push_back(v.GetString());
  }
  filter->SetPolicy(prefs->GetBoolean(prefs::kBlockTrackers),
                    prefs->GetBoolean(prefs::kBlockAds), std::move(sites));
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
  SendLists(remote.get());
  SendPolicy(host, remote.get());
  remotes_[host] = std::move(remote);
}

void TrackerBlocker::RenderProcessHostDestroyed(
    content::RenderProcessHost* host) {
  hosts_.RemoveObservation(host);
  remotes_.erase(host);
}

}  // namespace velocity
