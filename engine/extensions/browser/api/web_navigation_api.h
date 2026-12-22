#ifndef VELOCITY_EXTENSIONS_BROWSER_API_WEB_NAVIGATION_API_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_WEB_NAVIGATION_API_H_

#include "extensions/browser/extension_function.h"

namespace content {
class WebContents;
}

// chrome.webNavigation (stage 5), ported from Chromium's //chrome version
// (chrome/browser/extensions/api/web_navigation) onto VELOCITY's tabs:
// onBeforeNavigate, onCommitted, onDOMContentLoaded, onCompleted,
// onErrorOccurred, onHistoryStateUpdated, onReferenceFragmentUpdated,
// onCreatedNavigationTarget; getFrame, getAllFrames. Same URL filters and
// event details as Chrome. Tabs of private windows never send events.
// Many extensions use it from the first line of their background script
// (Privacy Badger, password managers); without it their background code
// stopped there. Needs the "webNavigation" permission, which the approval
// screen describes as seeing the address of every page you visit.
namespace velocity::web_navigation {

// From tabs_bridge::AttachTab: `contents` is a tab now (its id is known).
// Starts observing it and sends onCreatedNavigationTarget if a page
// opened it.
void TabAttached(content::WebContents* contents);

}  // namespace velocity::web_navigation

namespace velocity {

class WebNavigationGetFrameFunction : public ExtensionFunction {
 public:
  DECLARE_EXTENSION_FUNCTION("webNavigation.getFrame", WEBNAVIGATION_GETFRAME)

 private:
  ~WebNavigationGetFrameFunction() override = default;
  ResponseAction Run() override;
};

class WebNavigationGetAllFramesFunction : public ExtensionFunction {
 public:
  DECLARE_EXTENSION_FUNCTION("webNavigation.getAllFrames",
                             WEBNAVIGATION_GETALLFRAMES)

 private:
  ~WebNavigationGetAllFramesFunction() override = default;
  ResponseAction Run() override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_WEB_NAVIGATION_API_H_
