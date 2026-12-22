#include "velocity/extensions/browser/api/extension_module_api.h"

#include "extensions/browser/extension_util.h"
#include "extensions/common/extension.h"

namespace velocity {

ExtensionFunction::ResponseAction
ExtensionIsAllowedIncognitoAccessFunction::Run() {
  return RespondNow(WithArguments(false));
}

ExtensionFunction::ResponseAction
ExtensionIsAllowedFileSchemeAccessFunction::Run() {
  return RespondNow(WithArguments(
      extension() &&
      extensions::util::AllowFileAccess(extension()->id(), browser_context())));
}

ExtensionFunction::ResponseAction ExtensionSetUpdateUrlDataFunction::Run() {
  return RespondNow(NoArguments());
}

}  // namespace velocity
