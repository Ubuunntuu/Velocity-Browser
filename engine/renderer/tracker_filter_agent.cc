#include "velocity/renderer/tracker_filter_agent.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/memory/ref_counted.h"
#include "base/no_destructor.h"
#include "base/synchronization/lock.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "net/base/net_errors.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/cookies/site_for_cookies.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "url/gurl.h"
#include "velocity/common/tracker_index.h"
#include "velocity/renderer/fingerprint_agent.h"

namespace velocity {

namespace {

// The mapped list; shared by every snapshot until a new list arrives.
struct List : base::RefCountedThreadSafe<List> {
  base::ReadOnlySharedMemoryMapping mapping;
  std::optional<TrackerIndex> index;

 private:
  friend class base::RefCountedThreadSafe<List>;
  ~List() = default;
};

// Immutable state; replaced as a whole, so readers need the lock only to
// take a reference.
struct Snapshot : base::RefCountedThreadSafe<Snapshot> {
  scoped_refptr<List> list;
  bool enabled = false;
  base::flat_set<std::string> allowed_sites;
  base::flat_set<std::string> learned;  // learned trackers (sites)

 private:
  friend class base::RefCountedThreadSafe<Snapshot>;
  ~Snapshot() = default;
};

class State {
 public:
  static State& Get() {
    static base::NoDestructor<State> state;
    return *state;
  }

  scoped_refptr<const Snapshot> current() {
    base::AutoLock lock(lock_);
    return snapshot_;
  }

  void Update(scoped_refptr<List> list,
              std::optional<std::pair<bool, std::vector<std::string>>> policy,
              std::optional<std::vector<std::string>> learned = std::nullopt) {
    base::AutoLock lock(lock_);
    auto next = base::MakeRefCounted<Snapshot>();
    next->list = list ? list : (snapshot_ ? snapshot_->list : nullptr);
    if (learned) {
      next->learned = base::flat_set<std::string>(std::move(*learned));
    } else if (snapshot_) {
      next->learned = snapshot_->learned;
    }
    if (policy) {
      next->enabled = policy->first;
      next->allowed_sites = base::flat_set<std::string>(std::move(policy->second));
    } else if (snapshot_) {
      next->enabled = snapshot_->enabled;
      next->allowed_sites = snapshot_->allowed_sites;
    }
    snapshot_ = std::move(next);
  }

 private:
  base::Lock lock_;
  scoped_refptr<Snapshot> snapshot_;
};

class Receiver : public mojom::TrackerFilter {
 public:
  static Receiver& Get() {
    static base::NoDestructor<Receiver> receiver;
    return *receiver;
  }
  void Bind(mojo::PendingReceiver<mojom::TrackerFilter> receiver) {
    receivers_.Add(this, std::move(receiver));
  }

  void SetList(base::ReadOnlySharedMemoryRegion region) override {
    auto list = base::MakeRefCounted<List>();
    if (region.IsValid()) {
      list->mapping = region.Map();
      if (list->mapping.IsValid())
        list->index = TrackerIndex::FromBytes(list->mapping.GetMemoryAsSpan<uint8_t>());
    }
    State::Get().Update(std::move(list), std::nullopt);
  }

  void SetPolicy(bool enabled, const std::vector<std::string>& sites) override {
    State::Get().Update(nullptr, std::make_pair(enabled, sites));
  }

  void SetLearnedTrackers(const std::vector<std::string>& sites) override {
    State::Get().Update(nullptr, std::nullopt, sites);
  }

  void SetFingerprintRandomization(bool enabled) override {
    velocity::SetFingerprintRandomization(enabled);
  }

 private:
  mojo::ReceiverSet<mojom::TrackerFilter> receivers_;
};

class TrackerThrottle : public blink::URLLoaderThrottle {
 public:
  // Synchronous loads (sync XHR, a service worker's importScripts()) run
  // their throttles on another thread. Nothing here is bound to a thread:
  // the list is read through a lock-protected, thread-safe refcounted
  // snapshot. (The base class treats a missing override as unreachable,
  // which crashed YouTube's service worker.)
  void DetachFromCurrentSequence() override {}

  void WillStartRequest(network::ResourceRequest* request,
                        bool* defer) override {
    initiator_ = request->request_initiator
                     ? request->request_initiator->GetURL()
                     : GURL();
    site_ = request->site_for_cookies;
    MaybeBlock(request->url);
  }

  void WillRedirectRequest(
      net::RedirectInfo* redirect_info,
      const network::mojom::URLResponseHead& response_head,
      bool* defer,
      network::HttpRequestHeadersUpdateParams* headers_update_params) override {
    MaybeBlock(redirect_info->new_url);
  }

 private:
  void MaybeBlock(const GURL& url) {
    if (ShouldBlockTrackerRequest(url, site_, initiator_))
      delegate_->CancelWithError(net::ERR_BLOCKED_BY_CLIENT,
                                 "VelocityTrackerBlocking");
  }

  net::SiteForCookies site_;
  GURL initiator_;
};

class Provider : public blink::URLLoaderThrottleProvider {
 public:
  std::unique_ptr<blink::URLLoaderThrottleProvider> Clone() override {
    return std::make_unique<Provider>();
  }
  std::vector<std::unique_ptr<blink::URLLoaderThrottle>> CreateThrottles(
      base::optional_ref<const blink::LocalFrameToken> local_frame_token,
      const network::ResourceRequest& request) override {
    std::vector<std::unique_ptr<blink::URLLoaderThrottle>> throttles;
    // Fast path: nothing to check, no throttle at all.
    scoped_refptr<const Snapshot> s = State::Get().current();
    if (s && s->enabled &&
        ((s->list && s->list->index) || !s->learned.empty()))
      throttles.push_back(std::make_unique<TrackerThrottle>());
    return throttles;
  }
  void SetOnline(bool is_online) override {}
};

}  // namespace

void BindTrackerFilter(mojo::PendingReceiver<mojom::TrackerFilter> receiver) {
  Receiver::Get().Bind(std::move(receiver));
}

bool ShouldBlockTrackerRequest(const GURL& url,
                               const net::SiteForCookies& site_for_cookies,
                               const GURL& initiator) {
  scoped_refptr<const Snapshot> s = State::Get().current();
  if (!s || !s->enabled) return false;
  // The page the user is on; inside cross-site frames the cookie site is
  // null, so judge by the frame that made the request.
  const GURL top = site_for_cookies.IsNull()
                       ? initiator
                       : site_for_cookies.RepresentativeUrl();
  if (!IsThirdParty(url, top)) return false;
  const std::string top_site =
      net::registry_controlled_domains::GetDomainAndRegistry(
          top, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  if (s->allowed_sites.contains(top_site.empty() ? std::string(top.host()) : top_site))
    return false;
  if (s->list && s->list->index && s->list->index->BlocksHost(url.host()))
    return true;
  // Learned trackers: blocked unless the request comes from a frame of
  // their own site (an embed loading its own resources keeps working).
  if (s->learned.empty()) return false;
  // Same rule as TrackerBlocker::SiteFor: registrable domain, else host.
  auto site_of = [](const GURL& u) {
    std::string site = net::registry_controlled_domains::GetDomainAndRegistry(
        u, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
    return site.empty() ? std::string(u.host()) : site;
  };
  const std::string request_site = site_of(url);
  if (request_site.empty() || !s->learned.contains(request_site))
    return false;
  return request_site != site_of(initiator);
}

std::unique_ptr<blink::URLLoaderThrottleProvider>
CreateTrackerThrottleProvider() {
  return std::make_unique<Provider>();
}

}  // namespace velocity
