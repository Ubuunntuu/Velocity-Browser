#include "velocity/renderer/velocity_content_renderer_client.h"

#include "base/task/sequenced_task_runner.h"
#include "components/visitedlink/renderer/visitedlink_reader.h"
#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "mojo/public/cpp/bindings/binder_map.h"
#include "third_party/blink/public/platform/web_url.h"
#include "url/gurl.h"
#include "velocity/renderer/chrome_object.h"
#include "velocity/renderer/cosmetic_filter_agent.h"
#include "velocity/renderer/fingerprint_agent.h"
#include "velocity/renderer/scriptlet_agent.h"
#include "velocity/renderer/tracker_filter_agent.h"

namespace velocity {

void VelocityContentRendererClient::RenderThreadStarted() {
  InitFingerprintProtection();
}

void VelocityContentRendererClient::RenderFrameCreated(
    content::RenderFrame* render_frame) {
  AttachChromeObject(render_frame);
  AttachFingerprintAgent(render_frame);
  AttachCosmeticFilterAgent(render_frame);
  AttachScriptletAgent(render_frame);
}

void VelocityContentRendererClient::DidInitializeWorkerContextOnWorkerThread(
    v8::Local<v8::Context> context) {
  ProtectWorkerContext(context);
}

VelocityContentRendererClient::VelocityContentRendererClient()
    : visited_links_(std::make_unique<visitedlink::VisitedLinkReader>()) {}

VelocityContentRendererClient::~VelocityContentRendererClient() = default;

void VelocityContentRendererClient::ExposeInterfacesToBrowser(
    mojo::BinderMap* binders) {
  binders->Add<mojom::TrackerFilter>(
      base::BindRepeating(&BindTrackerFilter),
      base::SingleThreadTaskRunner::GetCurrentDefault());
  binders->Add<visitedlink::mojom::VisitedLinkNotificationSink>(
      visited_links_->GetBindCallback(),
      base::SequencedTaskRunner::GetCurrentDefault());
}

uint64_t VelocityContentRendererClient::VisitedLinkHash(
    std::string_view canonical_url) {
  return visited_links_->ComputeURLFingerprint(canonical_url);
}

uint64_t VelocityContentRendererClient::PartitionedVisitedLinkFingerprint(
    std::string_view canonical_link_url,
    const net::SchemefulSite& top_level_site,
    const url::Origin& frame_origin) {
  return visited_links_->ComputePartitionedFingerprint(
      canonical_link_url, top_level_site, frame_origin);
}

bool VelocityContentRendererClient::IsLinkVisited(uint64_t link_hash) {
  return visited_links_->IsVisited(link_hash);
}

void VelocityContentRendererClient::AddOrUpdateVisitedLinkSalt(
    const url::Origin& origin,
    uint64_t salt) {
  visited_links_->AddOrUpdateSalt(origin, salt);
}

std::unique_ptr<blink::URLLoaderThrottleProvider>
VelocityContentRendererClient::CreateURLLoaderThrottleProvider(
    blink::URLLoaderThrottleProviderType provider_type) {
  return CreateTrackerThrottleProvider();
}

void VelocityContentRendererClient::WillSendRequest(
    blink::WebLocalFrame* frame,
    ui::PageTransition transition_type,
    const blink::WebURL& upstream_url,
    const blink::WebURL& target_url,
    const net::SiteForCookies& site_for_cookies,
    const url::Origin* initiator_origin,
    GURL* new_url) {
  // Fresh loads only (a server redirect is re-checked by the throttle).
  // Redirect rules never cover frames (see BuildAdIndex), so stand-ins
  // only replace ad scripts, pixels, XHRs and the like.
  if (!upstream_url.IsEmpty()) return;
  MaybeRedirectAdRequest(target_url, site_for_cookies, initiator_origin,
                         new_url);
}

}  // namespace velocity
