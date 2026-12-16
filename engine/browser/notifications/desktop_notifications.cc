#include "velocity/browser/notifications/desktop_notifications.h"

#include <algorithm>
#include <vector>

#include "skia/ext/image_operations.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "components/dbus/thread_linux/dbus_thread_linux.h"
#include "dbus/bus.h"
#include "dbus/message.h"
#include "dbus/object_path.h"
#include "dbus/object_proxy.h"

namespace velocity {

namespace {

constexpr char kService[] = "org.freedesktop.Notifications";
constexpr char kPath[] = "/org/freedesktop/Notifications";
constexpr char kInterface[] = "org.freedesktop.Notifications";
constexpr char kDefaultAction[] = "default";
constexpr uint32_t kClosedByUser = 2;  // NotificationClosed reason

DesktopNotifications* g_instance = nullptr;

}  // namespace

DesktopNotifications::DesktopNotifications()
    : bus_(dbus_thread_linux::GetSharedSessionBus()) {
  CHECK(!g_instance);
  g_instance = this;
  proxy_ = bus_->GetObjectProxy(kService, dbus::ObjectPath(kPath));
  proxy_->ConnectToSignal(
      kInterface, "ActionInvoked",
      base::BindRepeating(&DesktopNotifications::OnActionInvoked,
                          weak_factory_.GetWeakPtr()),
      base::DoNothing());
  proxy_->ConnectToSignal(kInterface, "NotificationClosed",
                          base::BindRepeating(&DesktopNotifications::OnClosed,
                                              weak_factory_.GetWeakPtr()),
                          base::DoNothing());
}

namespace {

// The spec's "image-data" hint, (iiibiiay): width, height, rowstride,
// has_alpha, bits per sample, channels, RGBA bytes. Scaled down to at most
// kMaxIconPx so a site can't hand the desktop a huge image.
constexpr int kMaxIconPx = 128;

void AppendImageData(const SkBitmap& icon, dbus::MessageWriter* hints) {
  if (icon.drawsNothing() || icon.width() <= 0 || icon.height() <= 0) return;
  SkBitmap source = icon;
  if (icon.width() > kMaxIconPx || icon.height() > kMaxIconPx) {
    const float scale = static_cast<float>(kMaxIconPx) /
                        std::max(icon.width(), icon.height());
    source = skia::ImageOperations::Resize(
        icon, skia::ImageOperations::RESIZE_GOOD,
        std::max(1, static_cast<int>(icon.width() * scale)),
        std::max(1, static_cast<int>(icon.height() * scale)));
  }
  const SkImageInfo info =
      SkImageInfo::Make(source.width(), source.height(),
                        kRGBA_8888_SkColorType, kUnpremul_SkAlphaType);
  std::vector<uint8_t> rgba(info.computeMinByteSize());
  if (rgba.empty() ||
      !source.readPixels(info, rgba.data(), info.minRowBytes(), 0, 0)) {
    return;
  }
  dbus::MessageWriter entry(nullptr);
  hints->OpenDictEntry(&entry);
  entry.AppendString("image-data");
  dbus::MessageWriter variant(nullptr);
  entry.OpenVariant("(iiibiiay)", &variant);
  dbus::MessageWriter data(nullptr);
  variant.OpenStruct(&data);
  data.AppendInt32(info.width());
  data.AppendInt32(info.height());
  data.AppendInt32(static_cast<int32_t>(info.minRowBytes()));
  data.AppendBool(true);
  data.AppendInt32(8);
  data.AppendInt32(4);
  data.AppendArrayOfBytes(rgba);
  variant.CloseContainer(&data);
  entry.CloseContainer(&variant);
  hints->CloseContainer(&entry);
}

}  // namespace

DesktopNotifications::~DesktopNotifications() {
  g_instance = nullptr;
}

// static
DesktopNotifications* DesktopNotifications::Get() {
  return g_instance;
}

void DesktopNotifications::Show(const std::string& key,
                                const std::string& summary,
                                const std::string& body,
                                const SkBitmap& icon,
                                bool require_interaction,
                                Handlers handlers) {
  dbus::MethodCall call(kInterface, "Notify");
  dbus::MessageWriter w(&call);
  w.AppendString("VELOCITY");                         // app_name
  auto existing = ids_.find(key);
  w.AppendUint32(existing == ids_.end() ? 0 : existing->second);  // replaces
  w.AppendString("web-browser");                      // app_icon (theme)
  w.AppendString(summary);
  w.AppendString(body);
  w.AppendArrayOfStrings({kDefaultAction, "Open"});   // click = "default"
  dbus::MessageWriter hints(nullptr);
  w.OpenArray("{sv}", &hints);
  for (auto [name, value] :
       std::vector<std::pair<const char*, const char*>>{
           {"desktop-entry", "velocity"}}) {
    dbus::MessageWriter entry(nullptr);
    hints.OpenDictEntry(&entry);
    entry.AppendString(name);
    entry.AppendVariantOfString(value);
    hints.CloseContainer(&entry);
  }
  AppendImageData(icon, &hints);
  w.CloseContainer(&hints);
  w.AppendInt32(require_interaction ? 0 : -1);  // 0 = stay until dismissed
  proxy_->CallMethod(
      &call, dbus::ObjectProxy::TIMEOUT_USE_DEFAULT,
      base::BindOnce(&DesktopNotifications::OnShown,
                     weak_factory_.GetWeakPtr(), key, std::move(handlers)));
}

void DesktopNotifications::OnShown(std::string key,
                                   Handlers handlers,
                                   dbus::Response* response) {
  uint32_t id = 0;
  if (!response || !dbus::MessageReader(response).PopUint32(&id) || !id) {
    // No notification service on this desktop: count it as dismissed.
    if (handlers.closed) std::move(handlers.closed).Run(/*by_user=*/false);
    return;
  }
  if (auto old = ids_.find(key); old != ids_.end()) keys_.erase(old->second);
  ids_[key] = id;
  keys_[id] = key;
  handlers_[key] = std::move(handlers);
}

void DesktopNotifications::Close(const std::string& key) {
  auto it = ids_.find(key);
  if (it == ids_.end()) return;
  dbus::MethodCall call(kInterface, "CloseNotification");
  dbus::MessageWriter(&call).AppendUint32(it->second);
  proxy_->CallMethod(&call, dbus::ObjectProxy::TIMEOUT_USE_DEFAULT,
                     base::DoNothing());
  keys_.erase(it->second);
  ids_.erase(it);
  handlers_.erase(key);  // closed by the page: no events back to it
}

void DesktopNotifications::OnActionInvoked(dbus::Signal* signal) {
  dbus::MessageReader r(signal);
  uint32_t id = 0;
  std::string action;
  if (!r.PopUint32(&id) || !r.PopString(&action) || action != kDefaultAction)
    return;
  auto key = keys_.find(id);
  if (key == keys_.end()) return;  // another app's notification
  auto h = handlers_.find(key->second);
  if (h != handlers_.end() && h->second.clicked)
    std::move(h->second.clicked).Run();
}

void DesktopNotifications::OnClosed(dbus::Signal* signal) {
  dbus::MessageReader r(signal);
  uint32_t id = 0, reason = 0;
  if (!r.PopUint32(&id) || !r.PopUint32(&reason)) return;
  auto key = keys_.find(id);
  if (key == keys_.end()) return;
  const std::string k = key->second;
  keys_.erase(key);
  ids_.erase(k);
  auto h = handlers_.find(k);
  if (h == handlers_.end()) return;
  Handlers handlers = std::move(h->second);
  handlers_.erase(h);
  if (handlers.closed) std::move(handlers.closed).Run(reason == kClosedByUser);
}

}  // namespace velocity
