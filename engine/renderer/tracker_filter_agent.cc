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
#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "base/logging.h"
#include "velocity/common/ad_index.h"
#include "velocity/common/redirect_resources.h"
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

struct Policy {
  bool block_trackers = false;
  bool block_ads = false;
  std::vector<std::string> allowed_sites;
};

// Immutable state; replaced as a whole, so readers need the lock only to
// take a reference.
struct Snapshot : base::RefCountedThreadSafe<Snapshot> {
  scoped_refptr<List> list;
  scoped_refptr<AdList> ads;
  bool enabled = false;  // tracker blocking
  bool block_ads = false;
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
              std::optional<Policy> policy,
              std::optional<std::vector<std::string>> learned = std::nullopt,
              scoped_refptr<AdList> ads = nullptr) {
    base::AutoLock lock(lock_);
    auto next = base::MakeRefCounted<Snapshot>();
    next->list = list ? list : (snapshot_ ? snapshot_->list : nullptr);
    next->ads = ads ? ads : (snapshot_ ? snapshot_->ads : nullptr);
    if (learned) {
      next->learned = base::flat_set<std::string>(std::move(*learned));
    } else if (snapshot_) {
      next->learned = snapshot_->learned;
    }
    if (policy) {
      next->enabled = policy->block_trackers;
      next->block_ads = policy->block_ads;
      next->allowed_sites =
          base::flat_set<std::string>(std::move(policy->allowed_sites));
    } else if (snapshot_) {
      next->enabled = snapshot_->enabled;
      next->block_ads = snapshot_->block_ads;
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

  void SetAdList(base::ReadOnlySharedMemoryRegion region,
                 int32_t checksum) override {
    auto ads = base::MakeRefCounted<AdList>();
    if (region.IsValid()) {
      ads->mapping = region.Map();
      std::optional<AdIndexView> view;
      if (ads->mapping.IsValid())
        view = UnpackAdIndex(ads->mapping.GetMemoryAsSpan<uint8_t>());
      if (view) {
        ads->view = *view;
        ads->matcher =
            std::make_unique<subresource_filter::IndexedRulesetMatcher>(
                view->main);
        if (!view->redirect_table.empty()) {
          ads->redirect_matcher =
              std::make_unique<subresource_filter::IndexedRulesetMatcher>(
                  view->redirects);
          ads->redirects =
              std::make_unique<RedirectTable>(view->redirect_table);
        }
      }
    }
    State::Get().Update(nullptr, std::nullopt, std::nullopt, std::move(ads));
  }

  void SetPolicy(bool block_trackers,
                 bool block_ads,
                 const std::vector<std::string>& sites) override {
    State::Get().Update(nullptr, Policy{block_trackers, block_ads, sites});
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
    initiator_origin_ = request->request_initiator.value_or(url::Origin());
    site_ = request->site_for_cookies;
    destination_ = request->destination;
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
    if (ShouldBlockTrackerRequest(url, site_, initiator_)) {
      delegate_->CancelWithError(net::ERR_BLOCKED_BY_CLIENT,
                                 "VelocityTrackerBlocking");
    } else if (ShouldBlockAdRequest(url, site_, initiator_origin_,
                                    destination_)) {
      delegate_->CancelWithError(net::ERR_BLOCKED_BY_CLIENT,
                                 "VelocityAdBlocking");
    }
  }

  net::SiteForCookies site_;
  GURL initiator_;
  url::Origin initiator_origin_;
  network::mojom::RequestDestination destination_ =
      network::mojom::RequestDestination::kEmpty;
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
    if (s && ((s->enabled &&
               ((s->list && s->list->index) || !s->learned.empty())) ||
              (s->block_ads && s->ads && s->ads->matcher)))
      throttles.push_back(std::make_unique<TrackerThrottle>());
    return throttles;
  }
  void SetOnline(bool is_online) override {}
};

}  // namespace

void BindTrackerFilter(mojo::PendingReceiver<mojom::TrackerFilter> receiver) {
  Receiver::Get().Bind(std::move(receiver));
}

namespace {

// The page the user is on; inside cross-site frames the cookie site is
// null, so judge by the frame that made the request.
GURL TopPage(const net::SiteForCookies& site_for_cookies, const GURL& initiator) {
  return site_for_cookies.IsNull() ? initiator
                                   : site_for_cookies.RepresentativeUrl();
}

// Whether the user turned blocking off on the site of `top`.
bool AllowedOn(const Snapshot& s, const GURL& top) {
  const std::string top_site =
      net::registry_controlled_domains::GetDomainAndRegistry(
          top, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return s.allowed_sites.contains(top_site.empty() ? std::string(top.host())
                                                   : top_site);
}

}  // namespace

AdList::AdList() = default;
AdList::~AdList() = default;

scoped_refptr<const AdList> AdListForPage(const GURL& top) {
  scoped_refptr<const Snapshot> s = State::Get().current();
  if (!s || !s->block_ads || !s->ads || !s->ads->matcher) return nullptr;
  if (AllowedOn(*s, top)) return nullptr;
  return s->ads;
}

bool ShouldBlockAdRequest(const GURL& url,
                          const net::SiteForCookies& site_for_cookies,
                          const url::Origin& initiator,
                          network::mojom::RequestDestination destination) {
  scoped_refptr<const Snapshot> s = State::Get().current();
  if (!s || !s->block_ads || !s->ads || !s->ads->matcher) return false;
  if (!url.SchemeIsHTTPOrHTTPS()) return false;
  if (AllowedOn(*s, TopPage(site_for_cookies, initiator.GetURL()))) return false;
  return IsAdRequest(*s->ads->matcher, url, initiator,
                     AdElementTypeFor(destination));
}

void MaybeRedirectAdRequest(const GURL& url,
                            const net::SiteForCookies& site_for_cookies,
                            const url::Origin* initiator,
                            GURL* new_url) {
  if (!initiator || !url.SchemeIsHTTPOrHTTPS()) return;
  scoped_refptr<const Snapshot> s = State::Get().current();
  if (!s || !s->block_ads || !s->ads || !s->ads->redirect_matcher) return;
  if (AllowedOn(*s, TopPage(site_for_cookies, initiator->GetURL()))) return;
  // This hook doesn't say what kind of resource is requested, so try the
  // kinds stand-ins exist for. Lookups are in the small redirect index;
  // the main index is only consulted on a hit.
  namespace p = url_pattern_index::proto;
  static constexpr p::ElementType kTypes[] = {
      p::ELEMENT_TYPE_SCRIPT, p::ELEMENT_TYPE_XMLHTTPREQUEST,
      p::ELEMENT_TYPE_IMAGE,  p::ELEMENT_TYPE_STYLESHEET,
      p::ELEMENT_TYPE_MEDIA,  p::ELEMENT_TYPE_OTHER};
  for (p::ElementType type : kTypes) {
    std::optional<std::string_view> resource =
        FindAdRedirect(*s->ads->matcher, *s->ads->redirect_matcher,
                       *s->ads->redirects, url, *initiator, type);
    if (!resource) continue;
    if (const std::string* data_url = RedirectResourceDataUrl(*resource)) {
      DVLOG(1) << "VELOCITY ad stand-in " << *resource << " for " << url;
      *new_url = GURL(*data_url);
      return;
    }
  }
}

bool ShouldBlockTrackerRequest(const GURL& url,
                               const net::SiteForCookies& site_for_cookies,
                               const GURL& initiator) {
  scoped_refptr<const Snapshot> s = State::Get().current();
  if (!s || !s->enabled) return false;
  const GURL top = TopPage(site_for_cookies, initiator);
  if (!IsThirdParty(url, top)) return false;
  if (AllowedOn(*s, top)) return false;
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
