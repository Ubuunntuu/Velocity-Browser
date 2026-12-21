#include "velocity/extensions/renderer/velocity_extensions_renderer_client.h"

#include <memory>
#include <string>

#include "base/no_destructor.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "extensions/renderer/api/core_extensions_renderer_api_provider.h"
#include "services/service_manager/public/cpp/binder_registry.h"
#include "velocity/extensions/renderer/velocity_extensions_renderer_api_provider.h"

namespace velocity {

namespace {

// Owns the per-frame interface registry //extensions adds its frame
// interfaces to (Chrome keeps it on ChromeRenderFrameObserver).
class FrameInterfaces : public content::RenderFrameObserver {
 public:
  explicit FrameInterfaces(content::RenderFrame* frame)
      : content::RenderFrameObserver(frame) {}

  service_manager::BinderRegistry* registry() { return &registry_; }

  void OnInterfaceRequestForFrame(
      const std::string& interface_name,
      mojo::ScopedMessagePipeHandle* interface_pipe) override {
    registry_.TryBindInterface(interface_name, interface_pipe);
  }
  void OnDestruct() override { delete this; }

 private:
  service_manager::BinderRegistry registry_;
};

}  // namespace

VelocityExtensionsRendererClient::VelocityExtensionsRendererClient() {
  ExtensionsRendererClient::Set(this);
  AddAPIProvider(
      std::make_unique<extensions::CoreExtensionsRendererAPIProvider>());
  AddAPIProvider(std::make_unique<VelocityExtensionsRendererAPIProvider>());
}

VelocityExtensionsRendererClient::~VelocityExtensionsRendererClient() {
  ExtensionsRendererClient::Set(nullptr);
}

// static
void VelocityExtensionsRendererClient::Create() {
  static base::NoDestructor<VelocityExtensionsRendererClient> client;
}

// static
void VelocityExtensionsRendererClient::OnRenderFrameCreated(
    content::RenderFrame* render_frame) {
  auto* interfaces = new FrameInterfaces(render_frame);  // owned by frame
  Get()->RenderFrameCreated(render_frame, interfaces->registry());
}

bool VelocityExtensionsRendererClient::IsIncognitoProcess() const {
  // Private profiles never get extensions, so a process that runs
  // extension code is never a private one.
  return false;
}

int VelocityExtensionsRendererClient::GetLowestIsolatedWorldId() const {
  // Content scripts' isolated worlds start above content's own ids.
  // VELOCITY's own renderer agents only use the page world (id 0).
  return content::ISOLATED_WORLD_ID_CONTENT_END + 1;
}

}  // namespace velocity
