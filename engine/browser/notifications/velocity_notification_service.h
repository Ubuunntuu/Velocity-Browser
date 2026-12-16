#ifndef VELOCITY_BROWSER_NOTIFICATIONS_VELOCITY_NOTIFICATION_SERVICE_H_
#define VELOCITY_BROWSER_NOTIFICATIONS_VELOCITY_NOTIFICATION_SERVICE_H_

#include <map>
#include <set>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/platform_notification_service.h"
#include "url/gurl.h"

namespace content {
class BrowserContext;
}

// Web notifications (Notification API and service-worker
// showNotification) for one normal profile, shown as desktop notifications
// (desktop_notifications.h). Clicks and closes go back to the page. Not for
// private profiles: they don't get notification permission at all. No
// background push (needs a push service).
class SkBitmap;

namespace velocity {

class VelocityNotificationService : public content::PlatformNotificationService {
 public:
  explicit VelocityNotificationService(content::BrowserContext* ctx);
  ~VelocityNotificationService() override;

  void DisplayNotification(
      const std::string& notification_id,
      const GURL& origin,
      const GURL& document_url,
      const blink::PlatformNotificationData& notification_data,
      const blink::NotificationResources& notification_resources) override;
  void DisplayPersistentNotification(
      const std::string& notification_id,
      const GURL& service_worker_origin,
      const GURL& origin,
      const blink::PlatformNotificationData& notification_data,
      const blink::NotificationResources& notification_resources) override;
  void CloseNotification(const std::string& notification_id) override;
  void ClosePersistentNotification(const std::string& notification_id) override;
  void GetDisplayedNotifications(
      DisplayedNotificationsCallback callback) override;
  void GetDisplayedNotificationsForOrigin(
      const GURL& origin,
      DisplayedNotificationsCallback callback) override;
  void ScheduleTrigger(base::Time timestamp) override;
  base::Time ReadNextTriggerTimestamp() override;
  int64_t ReadNextPersistentNotificationId() override;
  void RecordNotificationUkmEvent(
      const content::NotificationDatabaseData& data) override;

 private:
  void Show(const std::string& id,
            const GURL& origin,
            const blink::PlatformNotificationData& data,
            const SkBitmap& icon,
            bool persistent);
  void OnClicked(std::string id, GURL origin, bool persistent);
  void OnClosed(std::string id, GURL origin, bool persistent, bool by_user);

  raw_ptr<content::BrowserContext> ctx_;
  std::map<std::string, GURL> shown_;  // id -> origin
  base::WeakPtrFactory<VelocityNotificationService> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_NOTIFICATIONS_VELOCITY_NOTIFICATION_SERVICE_H_
