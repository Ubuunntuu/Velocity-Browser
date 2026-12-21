#include "velocity/extensions/browser/api/notifications_api.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "base/base64.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "content/public/browser/browser_context.h"
#include "extensions/common/event_args.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_resource.h"
#include "net/base/data_url.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "velocity/browser/notifications/desktop_notifications.h"
#include "velocity/browser/notifications/notification_text.h"
#include "velocity/extensions/api/notifications.h"

namespace velocity {

namespace {

namespace notifications = extensions::api::notifications;
using extensions::ExtensionId;

constexpr char kRegistryKey[] = "velocity_extension_notifications";
constexpr size_t kMaxIconBytes = 1024 * 1024;
constexpr size_t kMaxPerExtension = 100;

// The notifications each extension has on screen (per profile).
class Registry : public base::SupportsUserData::Data {
 public:
  static Registry* Get(content::BrowserContext* context) {
    auto* r = static_cast<Registry*>(context->GetUserData(kRegistryKey));
    if (!r) {
      auto owned = std::make_unique<Registry>();
      r = owned.get();
      context->SetUserData(kRegistryKey, std::move(owned));
    }
    return r;
  }
  std::set<std::string>& Of(const ExtensionId& id) { return shown_[id]; }

 private:
  std::map<ExtensionId, std::set<std::string>> shown_;
};

std::string Key(const ExtensionId& extension, const std::string& id) {
  return "extension:" + extension + ":" + id;
}

void Dispatch(content::BrowserContext* context,
              const ExtensionId& extension,
              extensions::events::HistogramValue histogram,
              const std::string& name,
              base::ListValue args,
              bool user_gesture) {
  auto* router = extensions::EventRouter::Get(context);
  if (!router) return;
  auto event = std::make_unique<extensions::Event>(
      histogram, name,
      base::MakeRefCounted<extensions::EventArgs>(std::move(args)), context);
  if (user_gesture)
    event->user_gesture = extensions::EventRouter::UserGestureState::kEnabled;
  router->DispatchEventToExtension(extension, std::move(event));
}

std::string BodyText(const notifications::NotificationOptions& o) {
  std::vector<std::string> lines;
  if (o.message && !o.message->empty()) lines.push_back(*o.message);
  if (o.items) {
    for (const auto& item : *o.items) lines.push_back(item.title + ": " + item.message);
  }
  if (o.progress && *o.progress >= 0)
    lines.push_back(base::NumberToString(std::min(*o.progress, 100)) + "%");
  if (o.context_message && !o.context_message->empty())
    lines.push_back(*o.context_message);
  return base::JoinString(lines, "\n");
}

void Show(base::WeakPtr<content::BrowserContext> weak_context,
          ExtensionId extension_id,
          std::string id,
          std::string title,
          std::string body,
          bool require_interaction,
          const SkBitmap& icon) {
  content::BrowserContext* context = weak_context.get();
  DesktopNotifications* desktop = DesktopNotifications::Get();
  if (!context || !desktop) return;
  if (!Registry::Get(context)->Of(extension_id).contains(id)) return;  // cleared
  DesktopNotifications::Handlers handlers;
  handlers.clicked = base::BindOnce(
      [](base::WeakPtr<content::BrowserContext> context, ExtensionId e,
         std::string id) {
        if (!context) return;
        base::ListValue args;
        args.Append(id);
        Dispatch(context.get(), e, extensions::events::NOTIFICATIONS_ON_CLICKED,
                 notifications::OnClicked::kEventName, std::move(args), true);
      },
      weak_context, extension_id, id);
  handlers.closed = base::BindOnce(
      [](base::WeakPtr<content::BrowserContext> context, ExtensionId e,
         std::string id, bool by_user) {
        if (!context) return;
        Registry::Get(context.get())->Of(e).erase(id);
        base::ListValue args;
        args.Append(id);
        args.Append(by_user);
        Dispatch(context.get(), e, extensions::events::NOTIFICATIONS_ON_CLOSED,
                 notifications::OnClosed::kEventName, std::move(args), by_user);
      },
      weak_context, extension_id, id);
  desktop->Show(Key(extension_id, id), title, body, icon, require_interaction,
                std::move(handlers));
}

// Reads the icon's bytes: one of the extension's files, or a data: URL.
// Off the UI thread: resolving the resource's path touches the disk.
std::optional<std::string> ReadIcon(extensions::ExtensionResource resource,
                                    GURL data_url) {
  std::string bytes;
  if (!resource.empty()) {
    const base::FilePath file = resource.GetFilePath();
    if (file.empty()) return std::nullopt;
    if (!base::ReadFileToStringWithMaxSize(file, &bytes, kMaxIconBytes))
      return std::nullopt;
    return bytes;
  }
  std::string mime, charset;
  if (net::DataURL::Parse(data_url, &mime, &charset, &bytes) &&
      bytes.size() <= kMaxIconBytes) {
    return bytes;
  }
  return std::nullopt;
}

// Shows `options` as notification `id` (icon decoded in a sandboxed
// process first, when there is one).
void Display(ExtensionFunction* f,
             const std::string& id,
             const notifications::NotificationOptions& options) {
  content::BrowserContext* context = f->browser_context();
  base::WeakPtr<content::BrowserContext> weak = context->GetWeakPtr();
  // Escaped and capped like a site's; the last line names the extension.
  const NotificationText text = BuildNotificationText(
      base::UTF8ToUTF16(options.title.value_or("")),
      base::UTF8ToUTF16(BodyText(options)), f->extension()->name());
  const std::string& title = text.summary;
  const std::string& body = text.body;
  const bool sticky = options.require_interaction.value_or(false);
  auto show = base::BindOnce(&Show, weak, f->extension_id(), id, title, body,
                             sticky);
  extensions::ExtensionResource resource;
  GURL data_url;
  if (options.icon_url && !options.icon_url->empty()) {
    GURL url(*options.icon_url);
    if (url.SchemeIs(url::kDataScheme)) {
      data_url = url;
    } else {
      GURL own = f->extension()->ResolveExtensionURL(*options.icon_url);
      if (own.is_valid() && own.host() == f->extension_id()) {
        resource = f->extension()->GetResource(own.path().substr(1));
      }
    }
  }
  if (resource.empty() && !data_url.is_valid()) {
    std::move(show).Run(SkBitmap());
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()}, base::BindOnce(&ReadIcon, resource, data_url),
      base::BindOnce(
          [](base::OnceCallback<void(const SkBitmap&)> show,
             std::optional<std::string> bytes) {
            if (!bytes) {
              std::move(show).Run(SkBitmap());
              return;
            }
            data_decoder::DecodeImageIsolated(
                base::as_byte_span(*bytes),
                data_decoder::mojom::ImageCodec::kDefault,
                /*shrink_to_fit=*/true, kMaxIconBytes * 4,
                gfx::Size(128, 128), std::move(show));
          },
          std::move(show)));
}

}  // namespace

ExtensionFunction::ResponseAction NotificationsCreateFunction::Run() {
  auto params = notifications::Create::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  const auto& o = params->options;
  if (o.type == notifications::TemplateType::kNone || !o.title ||
      !o.message) {
    return RespondNow(Error(
        "Some of the required properties are missing: type, title and "
        "message."));
  }
  std::string id = params->notification_id.value_or("");
  if (id.empty()) id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  if (id.size() > 500) return RespondNow(Error("Notification id too long."));
  auto& shown = Registry::Get(browser_context())->Of(extension_id());
  if (!shown.contains(id) && shown.size() >= kMaxPerExtension)
    return RespondNow(Error("Too many notifications."));
  shown.insert(id);
  Display(this, id, o);
  return RespondNow(
      ArgumentList(notifications::Create::Results::Create(id)));
}

ExtensionFunction::ResponseAction NotificationsUpdateFunction::Run() {
  auto params = notifications::Update::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  auto& shown = Registry::Get(browser_context())->Of(extension_id());
  if (!shown.contains(params->notification_id)) {
    return RespondNow(
        ArgumentList(notifications::Update::Results::Create(false)));
  }
  Display(this, params->notification_id, params->options);
  return RespondNow(ArgumentList(notifications::Update::Results::Create(true)));
}

ExtensionFunction::ResponseAction NotificationsClearFunction::Run() {
  auto params = notifications::Clear::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  auto& shown = Registry::Get(browser_context())->Of(extension_id());
  const bool was_shown = shown.erase(params->notification_id) > 0;
  if (was_shown) {
    if (DesktopNotifications* desktop = DesktopNotifications::Get())
      desktop->Close(Key(extension_id(), params->notification_id));
  }
  return RespondNow(
      ArgumentList(notifications::Clear::Results::Create(was_shown)));
}

ExtensionFunction::ResponseAction NotificationsGetAllFunction::Run() {
  base::DictValue all;
  for (const std::string& id :
       Registry::Get(browser_context())->Of(extension_id())) {
    all.Set(id, true);
  }
  base::ListValue result;
  result.Append(std::move(all));
  return RespondNow(ArgumentList(std::move(result)));
}

ExtensionFunction::ResponseAction
NotificationsGetPermissionLevelFunction::Run() {
  // Approved with the extension on velocity://extensions.
  return RespondNow(ArgumentList(notifications::GetPermissionLevel::Results::
                                     Create(notifications::PermissionLevel::kGranted)));
}

}  // namespace velocity
