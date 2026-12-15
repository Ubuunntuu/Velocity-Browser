#ifndef VELOCITY_RENDERER_VELOCITY_CONTENT_RENDERER_CLIENT_H_
#define VELOCITY_RENDERER_VELOCITY_CONTENT_RENDERER_CLIENT_H_

#include "content/public/renderer/content_renderer_client.h"

namespace velocity {

class VelocityContentRendererClient : public content::ContentRendererClient {
 public:
  void RenderThreadStarted() override;
  void RenderFrameCreated(content::RenderFrame* render_frame) override;
  void DidInitializeWorkerContextOnWorkerThread(
      v8::Local<v8::Context> context) override;
  void ExposeInterfacesToBrowser(mojo::BinderMap* binders) override;
  std::unique_ptr<blink::URLLoaderThrottleProvider>
  CreateURLLoaderThrottleProvider(
      blink::URLLoaderThrottleProviderType provider_type) override;
};

}  // namespace velocity

#endif  // VELOCITY_RENDERER_VELOCITY_CONTENT_RENDERER_CLIENT_H_
