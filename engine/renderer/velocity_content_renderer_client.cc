#include "velocity/renderer/velocity_content_renderer_client.h"

#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "mojo/public/cpp/bindings/binder_map.h"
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
  AttachFingerprintAgent(render_frame);
  AttachCosmeticFilterAgent(render_frame);
  AttachScriptletAgent(render_frame);
}

void VelocityContentRendererClient::DidInitializeWorkerContextOnWorkerThread(
    v8::Local<v8::Context> context) {
  ProtectWorkerContext(context);
}

void VelocityContentRendererClient::ExposeInterfacesToBrowser(
    mojo::BinderMap* binders) {
  binders->Add<mojom::TrackerFilter>(
      base::BindRepeating(&BindTrackerFilter),
      base::SingleThreadTaskRunner::GetCurrentDefault());
}

std::unique_ptr<blink::URLLoaderThrottleProvider>
VelocityContentRendererClient::CreateURLLoaderThrottleProvider(
    blink::URLLoaderThrottleProviderType provider_type) {
  return CreateTrackerThrottleProvider();
}

}  // namespace velocity
