#include "velocity/browser/notifications/velocity_notification_service.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/notification_event_dispatcher.h"
#include "third_party/blink/public/common/notifications/platform_notification_data.h"
#include "velocity/browser/notifications/desktop_notifications.h"
#include "velocity/browser/notifications/notification_text.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"

namespace velocity {

VelocityNotificationService::VelocityNotificationService(
    content::BrowserContext* ctx)
    : ctx_(ctx) {}

VelocityNotificationService::~VelocityNotificationService() {
  // Leave nothing on the desktop that would call back into a gone profile.
  if (DesktopNotifications* d = DesktopNotifications::Get()) {
    for (const auto& [id, origin] : shown_) d->Close(id);
  }
}

void VelocityNotificationService::Show(
    const std::string& id,
    const GURL& origin,
    const blink::PlatformNotificationData& data,
    const SkBitmap& icon,
    bool persistent) {
  DesktopNotifications* desktop = DesktopNotifications::Get();
  if (!desktop) return;
  const NotificationText text =
      BuildNotificationText(data.title, data.body, origin);
  shown_[id] = origin;
  auto weak = weak_factory_.GetWeakPtr();
  desktop->Show(
      id, text.summary, text.body, icon, data.require_interaction,
      {base::BindOnce(&VelocityNotificationService::OnClicked, weak, id,
                      origin, persistent),
       base::BindOnce(&VelocityNotificationService::OnClosed, weak, id, origin,
                      persistent)});
}

void VelocityNotificationService::DisplayNotification(
    const std::string& notification_id,
    const GURL& origin,
    const GURL&,
    const blink::PlatformNotificationData& data,
    const blink::NotificationResources& resources) {
  Show(notification_id, origin, data, resources.notification_icon,
       /*persistent=*/false);
  content::NotificationEventDispatcher::GetInstance()
      ->DispatchNonPersistentShowEvent(notification_id);
}

void VelocityNotificationService::DisplayPersistentNotification(
    const std::string& notification_id,
    const GURL&,
    const GURL& origin,
    const blink::PlatformNotificationData& data,
    const blink::NotificationResources& resources) {
  Show(notification_id, origin, data, resources.notification_icon,
       /*persistent=*/true);
}

void VelocityNotificationService::OnClicked(std::string id,
                                            GURL origin,
                                            bool persistent) {
  auto* dispatcher = content::NotificationEventDispatcher::GetInstance();
  if (persistent) {
    dispatcher->DispatchNotificationClickEvent(ctx_, id, origin, std::nullopt,
                                               std::nullopt, base::DoNothing());
  } else {
    // The page's onclick usually calls window.focus(), which brings its tab
    // forward (VelocityWindow::ActivateContents).
    dispatcher->DispatchNonPersistentClickEvent(id, base::DoNothing());
  }
}

void VelocityNotificationService::OnClosed(std::string id,
                                           GURL origin,
                                           bool persistent,
                                           bool by_user) {
  shown_.erase(id);
  auto* dispatcher = content::NotificationEventDispatcher::GetInstance();
  if (persistent) {
    dispatcher->DispatchNotificationCloseEvent(ctx_, id, origin, by_user,
                                               base::DoNothing());
  } else {
    dispatcher->DispatchNonPersistentCloseEvent(id, base::DoNothing());
  }
}

void VelocityNotificationService::CloseNotification(const std::string& id) {
  shown_.erase(id);
  if (DesktopNotifications* d = DesktopNotifications::Get()) d->Close(id);
}

void VelocityNotificationService::ClosePersistentNotification(
    const std::string& id) {
  CloseNotification(id);
}

void VelocityNotificationService::GetDisplayedNotifications(
    DisplayedNotificationsCallback callback) {
  std::set<std::string> ids;
  for (const auto& [id, origin] : shown_) ids.insert(id);
  std::move(callback).Run(std::move(ids), /*supports_synchronization=*/true);
}

void VelocityNotificationService::GetDisplayedNotificationsForOrigin(
    const GURL& origin,
    DisplayedNotificationsCallback callback) {
  std::set<std::string> ids;
  for (const auto& [id, o] : shown_) {
    if (o == origin) ids.insert(id);
  }
  std::move(callback).Run(std::move(ids), /*supports_synchronization=*/true);
}

void VelocityNotificationService::ScheduleTrigger(base::Time) {}

base::Time VelocityNotificationService::ReadNextTriggerTimestamp() {
  return base::Time::Max();  // no scheduled notifications
}

int64_t VelocityNotificationService::ReadNextPersistentNotificationId() {
  // Kept across restarts: ids must not repeat in the notification database.
  PrefService* p = static_cast<VelocityBrowserContext*>(ctx_.get())->prefs();
  const int64_t next = p->GetInt64(prefs::kNextPersistentNotificationId) + 1;
  p->SetInt64(prefs::kNextPersistentNotificationId, next);
  return next;
}

void VelocityNotificationService::RecordNotificationUkmEvent(
    const content::NotificationDatabaseData&) {}

}  // namespace velocity
