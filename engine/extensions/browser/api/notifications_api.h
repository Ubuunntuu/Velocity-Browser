#ifndef VELOCITY_EXTENSIONS_BROWSER_API_NOTIFICATIONS_API_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_NOTIFICATIONS_API_H_

#include "velocity/extensions/browser/api/velocity_extension_function.h"

// chrome.notifications, shown through VELOCITY's desktop notifications
// (the desktop's own notification service, like web notifications).
// The icon may be one of the extension's files or a data: URL; it's decoded
// in a sandboxed process. Not supported yet: buttons (onButtonClicked never
// fires), images other than the icon, remote (http) icons.
namespace velocity {

VELOCITY_FUNCTION(NotificationsCreateFunction,
                  "notifications.create",
                  NOTIFICATIONS_CREATE);
VELOCITY_FUNCTION(NotificationsUpdateFunction,
                  "notifications.update",
                  NOTIFICATIONS_UPDATE);
VELOCITY_FUNCTION(NotificationsClearFunction,
                  "notifications.clear",
                  NOTIFICATIONS_CLEAR);
VELOCITY_FUNCTION(NotificationsGetAllFunction,
                  "notifications.getAll",
                  NOTIFICATIONS_GET_ALL);
VELOCITY_FUNCTION(NotificationsGetPermissionLevelFunction,
                  "notifications.getPermissionLevel",
                  NOTIFICATIONS_GETPERMISSIONLEVEL);

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_NOTIFICATIONS_API_H_
