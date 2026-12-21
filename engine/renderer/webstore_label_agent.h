#ifndef VELOCITY_RENDERER_WEBSTORE_LABEL_AGENT_H_
#define VELOCITY_RENDERER_WEBSTORE_LABEL_AGENT_H_

namespace content {
class RenderFrame;
}

// On the Chrome Web Store's pages only: its "Add to Chrome" / "Remove from
// Chrome" buttons say VELOCITY instead, and clicking "Add to VELOCITY"
// adds the page's extension through webstorePrivate (checked browser-side
// in velocity_extensions_api_client.cc).
namespace velocity {

void AttachWebStoreLabelAgent(content::RenderFrame* frame);

}  // namespace velocity

#endif  // VELOCITY_RENDERER_WEBSTORE_LABEL_AGENT_H_
