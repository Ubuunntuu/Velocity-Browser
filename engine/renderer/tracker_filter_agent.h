#ifndef VELOCITY_RENDERER_TRACKER_FILTER_AGENT_H_
#define VELOCITY_RENDERER_TRACKER_FILTER_AGENT_H_

#include <memory>

#include "base/memory/read_only_shared_memory_region.h"
#include "base/memory/ref_counted.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "third_party/blink/public/platform/url_loader_throttle_provider.h"
#include "velocity/common/ad_index.h"
#include "velocity/common/tracker_filter.mojom.h"

#include "services/network/public/mojom/fetch_api.mojom-shared.h"

class GURL;
namespace net {
class SiteForCookies;
}
namespace subresource_filter {
class IndexedRulesetMatcher;
}
namespace url {
class Origin;
}

// Page-process side of tracker blocking. The browser sends the list and
// policy (TrackerFilter mojom); every subresource request of this process
// is checked here, in-process, before it reaches the network.
namespace velocity {

// The ad index as mapped in this process (built and verified by the
// browser). Immutable once published; kept alive by whoever holds it.
struct AdList : base::RefCountedThreadSafe<AdList> {
  AdList();
  base::ReadOnlySharedMemoryMapping mapping;
  AdIndexView view;  // into `mapping`
  // For network requests; safe to share across threads (URL matching
  // doesn't touch the style-rule state). Element hiding builds its own.
  std::unique_ptr<subresource_filter::IndexedRulesetMatcher> matcher;
  // $redirect rules (null if the lists have none) and their stand-ins.
  std::unique_ptr<subresource_filter::IndexedRulesetMatcher> redirect_matcher;
  std::unique_ptr<RedirectTable> redirects;

 private:
  friend class base::RefCountedThreadSafe<AdList>;
  ~AdList();
};

// The ad index if ad blocking applies on a page whose top-level URL is
// `top` (on, a list loaded, not turned off for that site), else null.
scoped_refptr<const AdList> AdListForPage(const GURL& top);

// Binds the browser's TrackerFilter connection (one per process).
void BindTrackerFilter(mojo::PendingReceiver<mojom::TrackerFilter> receiver);

// Whether a request to `url` from a page whose top-level site is
// `site_for_cookies` (falling back to `initiator` inside cross-site frames)
// should be blocked. Thread-safe (workers call it too).
bool ShouldBlockTrackerRequest(const GURL& url,
                               const net::SiteForCookies& site_for_cookies,
                               const GURL& initiator);

// Whether a request for `url` (of kind `destination`, made by a document
// from `initiator`) matches EasyList and ad blocking is on and not turned
// off for the page's site. Thread-safe.
bool ShouldBlockAdRequest(const GURL& url,
                          const net::SiteForCookies& site_for_cookies,
                          const url::Origin& initiator,
                          network::mojom::RequestDestination destination);

// For a request from a page (ContentRendererClient::WillSendRequest): if
// it would be blocked as an ad and a $redirect rule names a stand-in for
// it, sets `new_url` to that stand-in (a data: URL), so the page gets a
// harmless no-op instead of a failed load. Main thread.
void MaybeRedirectAdRequest(const GURL& url,
                            const net::SiteForCookies& site_for_cookies,
                            const url::Origin* initiator,
                            GURL* new_url);

std::unique_ptr<blink::URLLoaderThrottleProvider>
CreateTrackerThrottleProvider();

}  // namespace velocity

#endif  // VELOCITY_RENDERER_TRACKER_FILTER_AGENT_H_
