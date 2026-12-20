#ifndef VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_HOST_DELEGATE_H_
#define VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_HOST_DELEGATE_H_

#include "extensions/browser/extension_host_delegate.h"

namespace velocity {

// What an extension's own pages (background page, offscreen document) may
// ask of the browser window. Camera/microphone requests are refused
// (deny-by-default until extension pages get a real prompt). Opening tabs
// from an extension page arrives with the tabs API (stage 3); until then
// such requests are dropped.
class VelocityExtensionHostDelegate : public extensions::ExtensionHostDelegate {
 public:
  VelocityExtensionHostDelegate();
  ~VelocityExtensionHostDelegate() override;

  void OnExtensionHostCreated(content::WebContents* web_contents) override;
  void CreateTab(std::unique_ptr<content::WebContents> web_contents,
                 const GURL& target_url,
                 const extensions::ExtensionId& extension_id,
                 ui::mojom::WindowOpenDisposition disposition,
                 const blink::mojom::WindowFeatures& window_features,
                 bool user_gesture) override;
  void ProcessMediaAccessRequest(content::WebContents* web_contents,
                                 const content::MediaStreamRequest& request,
                                 content::MediaResponseCallback callback,
                                 const extensions::Extension* extension) override;
  bool CheckMediaAccessPermission(content::RenderFrameHost* render_frame_host,
                                  const url::Origin& security_origin,
                                  blink::mojom::MediaStreamType type,
                                  const extensions::Extension* extension) override;
  content::PictureInPictureResult EnterPictureInPicture(
      content::WebContents* web_contents) override;
  void ExitPictureInPicture() override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_HOST_DELEGATE_H_
