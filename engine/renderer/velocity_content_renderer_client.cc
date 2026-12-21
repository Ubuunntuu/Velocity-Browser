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
#include "velocity/renderer/webstore_label_agent.h"
#include "velocity/renderer/tracker_filter_agent.h"
#include "extensions/renderer/dispatcher.h"
#include "extensions/renderer/extensions_renderer_client.h"
#include "velocity/extensions/common/velocity_extensions_client.h"
#include "velocity/extensions/renderer/velocity_extensions_renderer_client.h"

namespace velocity {

namespace {
extensions::ExtensionsRendererClient* Extensions() {
  return extensions::ExtensionsRendererClient::Get();
}
}  // namespace

void VelocityContentRendererClient::RenderThreadStarted() {
  InitFingerprintProtection();
  Extensions()->RenderThreadStarted();
}

void VelocityContentRendererClient::RenderFrameCreated(
    content::RenderFrame* render_frame) {
  AttachChromeObject(render_frame);
  AttachFingerprintAgent(render_frame);
  AttachCosmeticFilterAgent(render_frame);
  AttachScriptletAgent(render_frame);
  AttachWebStoreLabelAgent(render_frame);
  VelocityExtensionsRendererClient::OnRenderFrameCreated(render_frame);
}

void VelocityContentRendererClient::WebViewCreated(
    blink::WebView* web_view,
    bool,
    const url::Origin* outermost_origin) {
  Extensions()->WebViewCreated(web_view, outermost_origin);
}

void VelocityContentRendererClient::RunScriptsAtDocumentStart(
    content::RenderFrame* render_frame) {
  Extensions()->RunScriptsAtDocumentStart(render_frame);
}

void VelocityContentRendererClient::RunScriptsAtDocumentEnd(
    content::RenderFrame* render_frame) {
  Extensions()->RunScriptsAtDocumentEnd(render_frame);
}

void VelocityContentRendererClient::RunScriptsAtDocumentIdle(
    content::RenderFrame* render_frame) {
  Extensions()->RunScriptsAtDocumentIdle(render_frame);
}

void VelocityContentRendererClient::
    DidInitializeServiceWorkerContextOnWorkerThread(
        blink::WebServiceWorkerContextProxy* context_proxy,
        const GURL& service_worker_scope,
        const GURL& script_url) {
  Extensions()->dispatcher()->DidInitializeServiceWorkerContextOnWorkerThread(
      context_proxy, service_worker_scope, script_url);
}

void VelocityContentRendererClient::WillEvaluateServiceWorkerOnWorkerThread(
    blink::WebServiceWorkerContextProxy* context_proxy,
    v8::Local<v8::Context> v8_context,
    int64_t service_worker_version_id,
    const GURL& service_worker_scope,
    const GURL& script_url,
    const blink::ServiceWorkerToken& service_worker_token) {
  Extensions()->dispatcher()->WillEvaluateServiceWorkerOnWorkerThread(
      context_proxy, v8_context, service_worker_version_id,
      service_worker_scope, script_url, service_worker_token);
}

void VelocityContentRendererClient::DidStartServiceWorkerContextOnWorkerThread(
    int64_t service_worker_version_id,
    const GURL& service_worker_scope,
    const GURL& script_url,
    const blink::ServiceWorkerToken& service_worker_token) {
  Extensions()->dispatcher()->DidStartServiceWorkerContextOnWorkerThread(
      service_worker_version_id, service_worker_scope, script_url,
      service_worker_token);
}

void VelocityContentRendererClient::
    WillDestroyServiceWorkerContextOnWorkerThread(
        v8::Local<v8::Context> context,
        int64_t service_worker_version_id,
        const GURL& service_worker_scope,
        const GURL& script_url,
        const blink::ServiceWorkerToken& service_worker_token) {
  Extensions()->dispatcher()->WillDestroyServiceWorkerContextOnWorkerThread(
      context, service_worker_version_id, service_worker_scope, script_url,
      service_worker_token);
}

bool VelocityContentRendererClient::ShouldNotifyServiceWorkerOnWebSocketActivity(
    v8::Local<v8::Context> context) {
  return extensions::Dispatcher::ShouldNotifyServiceWorkerOnWebSocketActivity(
      context);
}

blink::WebFrame* VelocityContentRendererClient::FindFrame(
    blink::WebLocalFrame* relative_to_frame,
    const std::string& name) {
  return extensions::ExtensionsRendererClient::FindFrame(relative_to_frame,
                                                         name);
}

void VelocityContentRendererClient::DidInitializeWorkerContextOnWorkerThread(
    v8::Local<v8::Context> context) {
  ProtectWorkerContext(context);
}

VelocityContentRendererClient::VelocityContentRendererClient()
    : visited_links_(std::make_unique<visitedlink::VisitedLinkReader>()) {
  VelocityExtensionsClient::Install();
  VelocityExtensionsRendererClient::Create();
}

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
  // Extension resources: only web_accessible_resources may load in pages.
  Extensions()->WillSendRequest(frame, transition_type, upstream_url,
                                target_url, site_for_cookies,
                                initiator_origin, new_url);
  if (!new_url->is_empty()) return;
  if (!upstream_url.IsEmpty()) return;
  MaybeRedirectAdRequest(target_url, site_for_cookies, initiator_origin,
                         new_url);
}

}  // namespace velocity
