#ifndef VELOCITY_EXTENSIONS_BROWSER_API_ACTION_API_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_ACTION_API_H_

#include "velocity/extensions/browser/api/velocity_extension_function.h"

// chrome.action: the extension's toolbar icon, title, badge and popup
// (state kept in //extensions' ExtensionAction, shown by
// ExtensionsToolbar). Per-tab values apply while that tab is active.
namespace velocity {

VELOCITY_FUNCTION(ActionSetTitleFunction, "action.setTitle", ACTION_SETTITLE);
VELOCITY_FUNCTION(ActionGetTitleFunction, "action.getTitle", ACTION_GETTITLE);
VELOCITY_FUNCTION(ActionSetIconFunction, "action.setIcon", ACTION_SETICON);
VELOCITY_FUNCTION(ActionSetPopupFunction, "action.setPopup", ACTION_SETPOPUP);
VELOCITY_FUNCTION(ActionGetPopupFunction, "action.getPopup", ACTION_GETPOPUP);
VELOCITY_FUNCTION(ActionSetBadgeTextFunction,
                  "action.setBadgeText",
                  ACTION_SETBADGETEXT);
VELOCITY_FUNCTION(ActionGetBadgeTextFunction,
                  "action.getBadgeText",
                  ACTION_GETBADGETEXT);
VELOCITY_FUNCTION(ActionSetBadgeBackgroundColorFunction,
                  "action.setBadgeBackgroundColor",
                  ACTION_SETBADGEBACKGROUNDCOLOR);
VELOCITY_FUNCTION(ActionGetBadgeBackgroundColorFunction,
                  "action.getBadgeBackgroundColor",
                  ACTION_GETBADGEBACKGROUNDCOLOR);
VELOCITY_FUNCTION(ActionSetBadgeTextColorFunction,
                  "action.setBadgeTextColor",
                  ACTION_SETBADGETEXTCOLOR);
VELOCITY_FUNCTION(ActionGetBadgeTextColorFunction,
                  "action.getBadgeTextColor",
                  ACTION_GETBADGETEXTCOLOR);
VELOCITY_FUNCTION(ActionEnableFunction, "action.enable", ACTION_ENABLE);
VELOCITY_FUNCTION(ActionDisableFunction, "action.disable", ACTION_DISABLE);
VELOCITY_FUNCTION(ActionIsEnabledFunction,
                  "action.isEnabled",
                  ACTION_ISENABLED);

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_ACTION_API_H_
