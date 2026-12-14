#include "velocity/renderer/velocity_content_renderer_client.h"

#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "mojo/public/cpp/bindings/binder_map.h"
#include "velocity/renderer/tracker_filter_agent.h"

namespace velocity {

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
