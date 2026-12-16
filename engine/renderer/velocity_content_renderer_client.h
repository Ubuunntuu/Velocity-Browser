#ifndef VELOCITY_RENDERER_VELOCITY_CONTENT_RENDERER_CLIENT_H_
#define VELOCITY_RENDERER_VELOCITY_CONTENT_RENDERER_CLIENT_H_

#include <memory>

#include "content/public/renderer/content_renderer_client.h"

namespace visitedlink {
class VisitedLinkReader;
}

namespace velocity {

class VelocityContentRendererClient : public content::ContentRendererClient {
 public:
  VelocityContentRendererClient();
  ~VelocityContentRendererClient() override;

  void RenderThreadStarted() override;
  void RenderFrameCreated(content::RenderFrame* render_frame) override;
  void DidInitializeWorkerContextOnWorkerThread(
      v8::Local<v8::Context> context) override;
  void ExposeInterfacesToBrowser(mojo::BinderMap* binders) override;
  std::unique_ptr<blink::URLLoaderThrottleProvider>
  CreateURLLoaderThrottleProvider(
      blink::URLLoaderThrottleProviderType provider_type) override;
  void WillSendRequest(blink::WebLocalFrame* frame,
                       ui::PageTransition transition_type,
                       const blink::WebURL& upstream_url,
                       const blink::WebURL& target_url,
                       const net::SiteForCookies& site_for_cookies,
                       const url::Origin* initiator_origin,
                       GURL* new_url) override;

  // Visited links (purple): the browser sends a read-only table of
  // fingerprints of the links you visited, keyed by (link, top-level site,
  // frame origin) with a per-origin salt, so a page can only see visits made
  // from that same site.
  uint64_t VisitedLinkHash(std::string_view canonical_url) override;
  uint64_t PartitionedVisitedLinkFingerprint(
      std::string_view canonical_link_url,
      const net::SchemefulSite& top_level_site,
      const url::Origin& frame_origin) override;
  bool IsLinkVisited(uint64_t link_hash) override;
  void AddOrUpdateVisitedLinkSalt(const url::Origin& origin,
                                  uint64_t salt) override;

 private:
  std::unique_ptr<visitedlink::VisitedLinkReader> visited_links_;
};

}  // namespace velocity

#endif  // VELOCITY_RENDERER_VELOCITY_CONTENT_RENDERER_CLIENT_H_
