#include "velocity/extensions/browser/velocity_extension_host_delegate.h"

#include <utility>

#include "base/logging.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "third_party/blink/public/mojom/mediastream/media_stream.mojom.h"

namespace velocity {

VelocityExtensionHostDelegate::VelocityExtensionHostDelegate() = default;
VelocityExtensionHostDelegate::~VelocityExtensionHostDelegate() = default;

void VelocityExtensionHostDelegate::OnExtensionHostCreated(
    content::WebContents*) {}

void VelocityExtensionHostDelegate::CreateTab(
    std::unique_ptr<content::WebContents>,
    const GURL&,
    const extensions::ExtensionId& extension_id,
    ui::mojom::WindowOpenDisposition,
    const blink::mojom::WindowFeatures&,
    bool) {
  LOG(WARNING) << "Extension " << extension_id
               << " tried to open a tab; not supported yet";
}

void VelocityExtensionHostDelegate::ProcessMediaAccessRequest(
    content::WebContents*,
    const content::MediaStreamRequest&,
    content::MediaResponseCallback callback,
    const extensions::Extension*) {
  std::move(callback).Run(blink::mojom::StreamDevicesSet(),
                          blink::mojom::MediaStreamRequestResult::PERMISSION_DENIED,
                          nullptr);
}

bool VelocityExtensionHostDelegate::CheckMediaAccessPermission(
    content::RenderFrameHost*,
    const url::Origin&,
    blink::mojom::MediaStreamType,
    const extensions::Extension*) {
  return false;
}

content::PictureInPictureResult
VelocityExtensionHostDelegate::EnterPictureInPicture(content::WebContents*) {
  return content::PictureInPictureResult::kNotSupported;
}

void VelocityExtensionHostDelegate::ExitPictureInPicture() {}

}  // namespace velocity
