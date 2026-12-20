#ifndef VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_WEB_CONTENTS_OBSERVER_H_
#define VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_WEB_CONTENTS_OBSERVER_H_

#include "content/public/browser/web_contents_user_data.h"
#include "extensions/browser/extension_web_contents_observer.h"

namespace velocity {

// Connects a tab (or an extension's own page) to the extension system: API
// calls from content scripts and extension frames arrive through it.
class VelocityExtensionWebContentsObserver
    : public extensions::ExtensionWebContentsObserver,
      public content::WebContentsUserData<VelocityExtensionWebContentsObserver> {
 public:
  ~VelocityExtensionWebContentsObserver() override;

  // Creates and initializes it (does nothing if it already exists).
  static void CreateForWebContents(content::WebContents* web_contents);

 private:
  friend class content::WebContentsUserData<VelocityExtensionWebContentsObserver>;
  explicit VelocityExtensionWebContentsObserver(
      content::WebContents* web_contents);

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_WEB_CONTENTS_OBSERVER_H_
