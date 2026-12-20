#include "velocity/extensions/browser/velocity_extension_web_contents_observer.h"

namespace velocity {

VelocityExtensionWebContentsObserver::VelocityExtensionWebContentsObserver(
    content::WebContents* web_contents)
    : extensions::ExtensionWebContentsObserver(web_contents),
      content::WebContentsUserData<VelocityExtensionWebContentsObserver>(
          *web_contents) {}

VelocityExtensionWebContentsObserver::~VelocityExtensionWebContentsObserver() =
    default;

// static
void VelocityExtensionWebContentsObserver::CreateForWebContents(
    content::WebContents* web_contents) {
  content::WebContentsUserData<
      VelocityExtensionWebContentsObserver>::CreateForWebContents(web_contents);
  FromWebContents(web_contents)->Initialize();
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(VelocityExtensionWebContentsObserver);

}  // namespace velocity
