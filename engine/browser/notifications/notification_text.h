#ifndef VELOCITY_BROWSER_NOTIFICATIONS_NOTIFICATION_TEXT_H_
#define VELOCITY_BROWSER_NOTIFICATIONS_NOTIFICATION_TEXT_H_

#include <string>
#include <string_view>

#include "url/gurl.h"

// What a site's notification looks like on the desktop. Pure.
namespace velocity {

inline constexpr size_t kMaxNotificationTitle = 120;
inline constexpr size_t kMaxNotificationBody = 500;

struct NotificationText {
  std::string summary;  // plain text (the spec forbids markup here)
  std::string body;     // markup-escaped; last line names the site
};

// The site's host always appears (a page can't pose as another app), page
// text is escaped (KDE renders a subset of HTML in bodies), lengths capped.
NotificationText BuildNotificationText(std::u16string_view title,
                                       std::u16string_view body,
                                       const GURL& origin);
// Same, naming `source` (e.g. an extension's name) instead of a site.
NotificationText BuildNotificationText(std::u16string_view title,
                                       std::u16string_view body,
                                       std::string_view source);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_NOTIFICATIONS_NOTIFICATION_TEXT_H_
