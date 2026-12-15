#ifndef VELOCITY_BROWSER_TRACKER_BLOCKER_H_
#define VELOCITY_BROWSER_TRACKER_BLOCKER_H_

#include <map>
#include <optional>
#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/time/time.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/render_process_host_creation_observer.h"
#include "content/public/browser/render_process_host_observer.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "velocity/common/tracker_filter.mojom.h"

namespace content {
class BrowserContext;
}
namespace subresource_filter {
class IndexedRulesetMatcher;
}
namespace url {
class Origin;
}
namespace network {
class SharedURLLoaderFactory;
}  // namespace network

namespace velocity {

class FilterListUpdater;

// Tracker and ad blocking, browser side. Keeps EasyPrivacy and EasyList in
// "<user data>/Tracker Lists/" (refreshed every 4 days, off the UI
// thread), indexes each once into read-only shared memory, and hands those
// plus each profile's policy to every page process, where requests are
// matched (velocity/renderer/tracker_filter_agent.h).
class TrackerBlocker : public content::RenderProcessHostCreationObserver,
                       public content::RenderProcessHostObserver {
 public:
  using FactoryGetter =
      base::RepeatingCallback<scoped_refptr<network::SharedURLLoaderFactory>()>;

  // `factory` supplies a network connection for list downloads (no cookies
  // are sent).
  TrackerBlocker(const base::FilePath& user_data_dir, FactoryGetter factory);
  ~TrackerBlocker() override;
  TrackerBlocker(const TrackerBlocker&) = delete;
  TrackerBlocker& operator=(const TrackerBlocker&) = delete;

  static TrackerBlocker* Get();

  // Site = registrable domain of the page ("news.com").
  static std::string SiteFor(const GURL& url);
  bool IsAllowedOn(content::BrowserContext* ctx, const std::string& site);
  void SetAllowedOn(content::BrowserContext* ctx,
                    const std::string& site,
                    bool allowed);
  // Settings changed (on/off, allowed sites): tell that profile's processes.
  void PolicyChanged(content::BrowserContext* ctx);

  // Learned blocking (tracker_learning.h). `tracker` tried to use an
  // identifying cookie while you were on `first_party`.
  void RecordSighting(content::BrowserContext* ctx,
                      const std::string& tracker,
                      const std::string& first_party);
  // Settings: stop blocking a learned tracker (and never learn it again),
  // or forget everything learned so far.
  void Unlearn(content::BrowserContext* ctx, const std::string& tracker);
  void ForgetLearned(content::BrowserContext* ctx);
  // History cleared: sightings record where you were, so they go too.
  void ForgetSightings(content::BrowserContext* ctx);

  // Whether a frame loading `url` inside a document from `parent`, on a page
  // at `top`, is an ad that should be blocked (and its space collapsed).
  bool ShouldBlockAdFrame(content::BrowserContext* ctx,
                          const GURL& url,
                          const url::Origin& parent,
                          const GURL& top);

  struct AdsBuilt;

  // Rules in the tracker / ad lists (0 until each has loaded).
  size_t rule_count() const;
  size_t ad_rule_count() const;

  // content::RenderProcessHostCreationObserver
  void OnRenderProcessHostCreated(content::RenderProcessHost* host) override;
  // content::RenderProcessHostObserver
  void RenderProcessHostDestroyed(content::RenderProcessHost* host) override;

 private:
  void OnListReady();
  void OnAdListReady(size_t list, bool loaded);
  void RebuildAds();
  void OnAdsBuilt(std::unique_ptr<AdsBuilt> built);
  void SendLists(mojom::TrackerFilter* filter);
  void SendPolicy(content::RenderProcessHost* host,
                  mojom::TrackerFilter* filter);

  std::unique_ptr<FilterListUpdater> trackers_;
  // EasyList and uBlock Origin's lists, combined into one index
  // ("Tracker Lists/ads.index") once every saved copy has been read.
  std::vector<std::unique_ptr<FilterListUpdater>> ad_lists_;
  std::vector<bool> ad_list_started_;  // its saved copy has been read
  bool ads_building_ = false;
  bool ads_dirty_ = false;  // a list changed while building
  base::FilePath lists_dir_;
  std::unique_ptr<AdsBuilt> ads_;
  // The browser's own view of the ad index, for frames.
  base::ReadOnlySharedMemoryMapping ad_mapping_;
  std::unique_ptr<subresource_filter::IndexedRulesetMatcher> ad_matcher_;
  std::map<content::RenderProcessHost*, mojo::Remote<mojom::TrackerFilter>>
      remotes_;
  base::ScopedMultiSourceObservation<content::RenderProcessHost,
                                     content::RenderProcessHostObserver>
      hosts_{this};
  base::WeakPtrFactory<TrackerBlocker> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TRACKER_BLOCKER_H_
