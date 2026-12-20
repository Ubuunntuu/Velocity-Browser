#ifndef VELOCITY_EXTENSIONS_RENDERER_VELOCITY_EXTENSIONS_RENDERER_CLIENT_H_
#define VELOCITY_EXTENSIONS_RENDERER_VELOCITY_EXTENSIONS_RENDERER_CLIENT_H_

#include "base/no_destructor.h"
#include "extensions/renderer/extensions_renderer_client.h"

namespace content {
class RenderFrame;
}

namespace velocity {

// The page-process side of extension support: content scripts, extension
// pages and extension service workers get their chrome.* bindings through
// //extensions' Dispatcher, which this client sets up.
class VelocityExtensionsRendererClient
    : public extensions::ExtensionsRendererClient {
 public:
  // Creates the process-wide client (once).
  static void Create();

  // Hooks a new frame up to the extension system.
  static void OnRenderFrameCreated(content::RenderFrame* render_frame);

  bool IsIncognitoProcess() const override;
  int GetLowestIsolatedWorldId() const override;

 private:
  friend class base::NoDestructor<VelocityExtensionsRendererClient>;
  VelocityExtensionsRendererClient();
  ~VelocityExtensionsRendererClient() override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_RENDERER_VELOCITY_EXTENSIONS_RENDERER_CLIENT_H_
