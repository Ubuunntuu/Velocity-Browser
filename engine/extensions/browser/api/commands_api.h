#ifndef VELOCITY_EXTENSIONS_BROWSER_API_COMMANDS_API_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_COMMANDS_API_H_

#include "extensions/browser/extension_function.h"

// chrome.commands (stage 5): the extension's declared commands
// (commands.getAll) and the onCommand event. VELOCITY doesn't bind
// extension keyboard shortcuts yet, so every command is reported as not
// assigned (shortcut "", as Chrome does for an unassigned one) and
// onCommand doesn't fire. Many extensions register onCommand on their
// first line (OneTab); without the API their background code stopped
// there.
namespace velocity {

class CommandsGetAllFunction : public ExtensionFunction {
 public:
  DECLARE_EXTENSION_FUNCTION("commands.getAll", COMMANDS_GETALL)

 private:
  ~CommandsGetAllFunction() override = default;
  ResponseAction Run() override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_COMMANDS_API_H_
