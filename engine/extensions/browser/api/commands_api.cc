#include "velocity/extensions/browser/api/commands_api.h"

#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "extensions/common/api/commands/commands_handler.h"
#include "extensions/common/command.h"

namespace velocity {

namespace {

base::DictValue Describe(const ui::Command& command) {
  base::DictValue d;
  d.Set("name", command.command_name());
  d.Set("description", base::UTF16ToUTF8(command.description()));
  d.Set("shortcut", "");  // not assigned: VELOCITY doesn't bind them yet
  return d;
}

}  // namespace

ExtensionFunction::ResponseAction CommandsGetAllFunction::Run() {
  base::ListValue list;
  if (extension()) {
    using Handler = extensions::CommandsInfo;
    for (const extensions::Command* c :
         {Handler::GetBrowserActionCommand(extension()),
          Handler::GetActionCommand(extension()),
          Handler::GetPageActionCommand(extension())}) {
      if (c) list.Append(Describe(*c));
    }
    if (const ui::CommandMap* named = Handler::GetNamedCommands(extension())) {
      for (const auto& [name, command] : *named) list.Append(Describe(command));
    }
  }
  return RespondNow(WithArguments(std::move(list)));
}

}  // namespace velocity
