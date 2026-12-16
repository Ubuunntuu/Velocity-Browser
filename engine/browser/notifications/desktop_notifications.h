#ifndef VELOCITY_BROWSER_NOTIFICATIONS_DESKTOP_NOTIFICATIONS_H_
#define VELOCITY_BROWSER_NOTIFICATIONS_DESKTOP_NOTIFICATIONS_H_

#include <cstdint>
#include <map>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"

namespace dbus {
class Bus;
class ObjectProxy;
class Response;
class Signal;
}  // namespace dbus

class SkBitmap;

// The desktop's notification service (org.freedesktop.Notifications: KDE,
// GNOME, ...) over the shared session D-Bus connection. Every call is
// asynchronous; nothing waits on the UI thread. One per browser.
namespace velocity {

class DesktopNotifications {
 public:
  struct Handlers {
    base::OnceClosure clicked;
    base::OnceCallback<void(bool by_user)> closed;
  };

  DesktopNotifications();
  ~DesktopNotifications();

  static DesktopNotifications* Get();  // null before startup / after shutdown

  // Shows (or replaces) the notification known as `key`.
  // `icon` (may be empty) is the site's notification icon, already
  // fetched and decoded by the page's sandboxed renderer.
  void Show(const std::string& key,
            const std::string& summary,
            const std::string& body,
            const SkBitmap& icon,
            bool require_interaction,
            Handlers handlers);
  void Close(const std::string& key);

 private:
  void OnShown(std::string key, Handlers handlers, dbus::Response* response);
  void OnActionInvoked(dbus::Signal* signal);
  void OnClosed(dbus::Signal* signal);

  scoped_refptr<dbus::Bus> bus_;
  scoped_refptr<dbus::ObjectProxy> proxy_;
  std::map<uint32_t, std::string> keys_;  // desktop id -> key
  std::map<std::string, uint32_t> ids_;   // key -> desktop id
  std::map<std::string, Handlers> handlers_;
  base::WeakPtrFactory<DesktopNotifications> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_NOTIFICATIONS_DESKTOP_NOTIFICATIONS_H_
