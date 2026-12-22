#ifndef VELOCITY_EXTENSIONS_BROWSER_API_EXTENSION_MODULE_API_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_EXTENSION_MODULE_API_H_

#include "extensions/browser/extension_function.h"

// chrome.extension's browser-side functions (the rest is renderer-side,
// renderer/velocity_extension_hooks_delegate.*). Same answers as Chrome's
// chrome/browser/extensions/api/module, except incognito: extensions never
// run in VELOCITY's private windows, so it's always false.
namespace velocity {

class ExtensionIsAllowedIncognitoAccessFunction : public ExtensionFunction {
 public:
  DECLARE_EXTENSION_FUNCTION("extension.isAllowedIncognitoAccess",
                             EXTENSION_ISALLOWEDINCOGNITOACCESS)

 private:
  ~ExtensionIsAllowedIncognitoAccessFunction() override = default;
  ResponseAction Run() override;
};

class ExtensionIsAllowedFileSchemeAccessFunction : public ExtensionFunction {
 public:
  DECLARE_EXTENSION_FUNCTION("extension.isAllowedFileSchemeAccess",
                             EXTENSION_ISALLOWEDFILESCHEMEACCESS)

 private:
  ~ExtensionIsAllowedFileSchemeAccessFunction() override = default;
  ResponseAction Run() override;
};

// Chrome sends this data to the extension's update server; VELOCITY's
// store updates send nothing extra, so it's accepted and ignored.
class ExtensionSetUpdateUrlDataFunction : public ExtensionFunction {
 public:
  DECLARE_EXTENSION_FUNCTION("extension.setUpdateUrlData",
                             EXTENSION_SETUPDATEURLDATA)

 private:
  ~ExtensionSetUpdateUrlDataFunction() override = default;
  ResponseAction Run() override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_EXTENSION_MODULE_API_H_
