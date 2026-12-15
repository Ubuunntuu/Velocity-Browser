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
#include "base/timer/timer.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/render_process_host_creation_observer.h"
#include "content/public/browser/render_process_host_observer.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "velocity/common/tracker_filter.mojom.h"

namespace content {
class BrowserContext;
}
namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace velocity {

// Tracker blocking, browser side. Keeps the EasyPrivacy list in
// "<user data>/Tracker Lists/easyprivacy.txt" (refreshed every 4 days, off
// the UI thread), indexes it once into read-only shared memory, and hands
// that plus each profile's policy to every page process, where requests
// are matched (velocity/renderer/tracker_filter_agent.h).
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

  size_t rule_count() const { return rule_count_; }
  // A parsed, indexed list ready to share (built off the UI thread).
  struct Loaded;
  base::Time list_updated() const { return list_updated_; }

  // content::RenderProcessHostCreationObserver
  void OnRenderProcessHostCreated(content::RenderProcessHost* host) override;
  // content::RenderProcessHostObserver
  void RenderProcessHostDestroyed(content::RenderProcessHost* host) override;

 private:
  void OnLoaded(std::unique_ptr<Loaded> loaded);
  void MaybeDownload();
  void OnDownloaded(std::optional<std::string> body);
  void SendList(mojom::TrackerFilter* filter);
  void SendPolicy(content::RenderProcessHost* host,
                  mojom::TrackerFilter* filter);

  base::FilePath list_path_;
  FactoryGetter factory_;
  base::ReadOnlySharedMemoryRegion region_;
  size_t rule_count_ = 0;
  base::Time list_updated_;
  bool loading_ = true;
  std::unique_ptr<network::SimpleURLLoader> download_;
  base::RepeatingTimer refresh_timer_;
  std::map<content::RenderProcessHost*, mojo::Remote<mojom::TrackerFilter>>
      remotes_;
  base::ScopedMultiSourceObservation<content::RenderProcessHost,
                                     content::RenderProcessHostObserver>
      hosts_{this};
  base::WeakPtrFactory<TrackerBlocker> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TRACKER_BLOCKER_H_
