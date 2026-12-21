#include "velocity/extensions/browser/velocity_extension_host_delegate.h"

#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/extensions/browser/api/tabs_windows_api.h"
#include "velocity/extensions/browser/tabs_bridge.h"
#include "velocity/extensions/browser/velocity_extension_web_contents_observer.h"

#include <utility>

#include "base/logging.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "third_party/blink/public/mojom/mediastream/media_stream.mojom.h"

namespace velocity {

VelocityExtensionHostDelegate::VelocityExtensionHostDelegate() = default;
VelocityExtensionHostDelegate::~VelocityExtensionHostDelegate() = default;

void VelocityExtensionHostDelegate::OnExtensionHostCreated(
    content::WebContents* web_contents) {
  // ExtensionHost (extension popups) needs it right after this call; Chrome
  // attaches it to every WebContents (universal_web_contents_observers.cc).
  if (!VelocityExtensionWebContentsObserver::FromWebContents(web_contents))
    VelocityExtensionWebContentsObserver::CreateForWebContents(web_contents);
}

void VelocityExtensionHostDelegate::CreateTab(
    std::unique_ptr<content::WebContents> web_contents,
    const GURL& target_url,
    const extensions::ExtensionId& extension_id,
    ui::mojom::WindowOpenDisposition,
    const blink::mojom::WindowFeatures&,
    bool) {
  // A link or window.open() in an extension page (e.g. its popup): opened
  // as a new tab of the last focused window, with the same rules as
  // tabs.create (web pages and the extension's own pages only). The page
  // that asked keeps no reference to it (no window.opener).
  content::BrowserContext* context = web_contents->GetBrowserContext();
  const extensions::Extension* extension =
      extensions::ExtensionRegistry::Get(context)->enabled_extensions().GetByID(
          extension_id);
  std::string error;
  const GURL url =
      ExtensionNavigationTarget(extension, target_url.spec(), &error);
  VelocityWindow* window = tabs_bridge::LastFocusedWindow(context);
  if (!url.is_valid() || !window) {
    LOG(WARNING) << "Extension " << extension_id << " couldn't open a tab: "
                 << error;
    return;
  }
  window->OpenTabForExtension(url, window->tab_count(), /*active=*/true);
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
