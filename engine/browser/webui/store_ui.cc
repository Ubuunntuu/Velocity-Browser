#include "velocity/browser/webui/store_ui.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extensions_browser_client.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/webui/store_resources.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "velocity/extensions/browser/firefox_addons.h"
#include "velocity/extensions/browser/velocity_extension_system.h"
#include "velocity/extensions/browser/web_store.h"

namespace velocity {

namespace {

class StoreHandler : public content::WebUIMessageHandler,
                     public extensions::ExtensionRegistryObserver {
 public:
  StoreHandler() = default;

  void RegisterMessages() override {
    Register("state", &StoreHandler::HandleState);
    Register("add", &StoreHandler::HandleAdd);
    Register("checkUpdates", &StoreHandler::HandleCheckUpdates);
    Register("searchFirefox", &StoreHandler::HandleSearchFirefox);
    Register("firefoxDetail", &StoreHandler::HandleFirefoxDetail);
    Register("addFirefox", &StoreHandler::HandleAddFirefox);
  }

  void OnJavascriptAllowed() override {
    observation_.Observe(extensions::ExtensionRegistry::Get(context()));
    if (WebStore* store = web_store()) {
      subscription_ = store->Subscribe(base::BindRepeating(
          &StoreHandler::Changed, base::Unretained(this)));
    }
  }
  void OnJavascriptDisallowed() override {
    observation_.Reset();
    subscription_ = {};
  }

 private:
  using Handler = void (StoreHandler::*)(const base::ListValue&);
  void Register(const char* message, Handler handler) {
    web_ui()->RegisterMessageCallback(
        message, base::BindRepeating(handler, base::Unretained(this)));
  }

  // The regular profile (a private window's store page manages its
  // parent's extensions; they never run in the private window).
  content::BrowserContext* context() {
    return extensions::ExtensionsBrowserClient::Get()->GetOriginalContext(
        web_ui()->GetWebContents()->GetBrowserContext());
  }
  WebStore* web_store() {
    auto* system = static_cast<VelocityExtensionSystem*>(
        extensions::ExtensionSystem::Get(context()));
    return system ? system->web_store() : nullptr;
  }

  base::DictValue State() {
    WebStore* store = web_store();
    base::DictValue d = store ? store->Describe() : base::DictValue();
    d.Set("available", store != nullptr);
    d.Set("private",
          web_ui()->GetWebContents()->GetBrowserContext()->IsOffTheRecord());
    return d;
  }

  // args: [callbackId] -> state
  void HandleState(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    Resolve(args[0].GetString(), State());
  }
  // args: [callbackId, store link or id] -> {ok, id, error}
  void HandleAdd(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    base::DictValue out;
    const std::optional<extensions::ExtensionId> id =
        web_store::IdFromInput(args[1].GetString(), WebStore::TestOrigin());
    WebStore* store = web_store();
    // A Firefox add-on's page: the page shows its card (and whether it
    // works in VELOCITY) before anything is added.
    std::string text(base::TrimWhitespaceASCII(args[1].GetString(),
                                               base::TRIM_ALL));
    if (!id && !text.empty() && !base::StartsWith(text, "http"))
      text = "https://" + text;
    if (!id) {
      if (std::optional<std::string> slug = firefox_addons::SlugFromAmoUrl(
              GURL(text), WebStore::TestOrigin())) {
        out.Set("firefox", *slug);
        Resolve(args[0].GetString(), std::move(out));
        return;
      }
    }
    if (!id) {
      out.Set("error",
              "That isn't a Chrome Web Store or Firefox Add-ons link. Open "
              "the extension's page in the store and copy its address.");
    } else if (!store) {
      out.Set("error", "Extensions aren't available.");
    } else if (!store->Install(*id)) {
      out.Set("error", "It's already being added.");
    } else {
      out.Set("ok", true);
    }
    if (id) out.Set("id", *id);
    Resolve(args[0].GetString(), std::move(out));
  }
  // args: [callbackId] -> state
  void HandleCheckUpdates(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    if (WebStore* store = web_store()) store->CheckForUpdates();
    Resolve(args[0].GetString(), State());
  }

  // args: [callbackId, query, page] -> {results, count, page, pages} or
  // {error}
  void HandleSearchFirefox(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[1].is_string() ||
        !args[2].is_int()) {
      return;
    }
    AllowJavascript();
    WebStore* store = web_store();
    if (!store) {
      base::DictValue out;
      out.Set("error", "Extensions aren't available.");
      Resolve(args[0].GetString(), std::move(out));
      return;
    }
    store->SearchFirefox(args[1].GetString(), args[2].GetInt(),
                         base::BindOnce(&StoreHandler::ResolveOrError,
                                        weak_factory_.GetWeakPtr(),
                                        args[0].GetString()));
  }
  // args: [callbackId, slug or Firefox id] -> card or {error}
  void HandleFirefoxDetail(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    WebStore* store = web_store();
    if (!store) {
      base::DictValue out;
      out.Set("error", "Extensions aren't available.");
      Resolve(args[0].GetString(), std::move(out));
      return;
    }
    store->FirefoxDetail(args[1].GetString(),
                         base::BindOnce(&StoreHandler::ResolveOrError,
                                        weak_factory_.GetWeakPtr(),
                                        args[0].GetString()));
  }
  // args: [callbackId, Firefox id] -> {ok, id} or {error}
  void HandleAddFirefox(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    base::DictValue out;
    WebStore* store = web_store();
    const std::string& guid = args[1].GetString();
    if (!store) {
      out.Set("error", "Extensions aren't available.");
    } else if (!store->InstallFirefox(guid)) {
      out.Set("error", "It's already being added.");
    } else {
      out.Set("ok", true);
      out.Set("id", firefox_addons::IdForGuid(guid));
    }
    Resolve(args[0].GetString(), std::move(out));
  }
  void ResolveOrError(const std::string& callback_id,
                      base::DictValue result,
                      std::string error) {
    if (!error.empty()) {
      result = base::DictValue();
      result.Set("error", error);
    }
    Resolve(callback_id, std::move(result));
  }

  void Resolve(const std::string& callback_id, base::DictValue value) {
    if (!IsJavascriptAllowed()) return;
    ResolveJavascriptCallback(base::Value(callback_id),
                              base::Value(std::move(value)));
  }
  void Changed() {
    if (IsJavascriptAllowed()) FireWebUIListener("changed", State());
  }

  // ExtensionRegistryObserver (approved / turned off / removed elsewhere):
  void OnExtensionLoaded(content::BrowserContext*,
                         const extensions::Extension*) override {
    Changed();
  }
  void OnExtensionUnloaded(content::BrowserContext*,
                           const extensions::Extension*,
                           extensions::UnloadedExtensionReason) override {
    Changed();
  }
  void OnExtensionUninstalled(content::BrowserContext*,
                              const extensions::Extension*,
                              extensions::UninstallReason) override {
    Changed();
  }
  void OnShutdown(extensions::ExtensionRegistry*) override {
    observation_.Reset();
    subscription_ = {};
  }

  base::CallbackListSubscription subscription_;
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      observation_{this};
  base::WeakPtrFactory<StoreHandler> weak_factory_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kStoreHtml;
  if (path == "store.js") return kStoreJs;
  if (path == "store.css") return kStoreCss;
  return {};
}

}  // namespace

StoreUI::StoreUI(content::WebUI* web_ui) : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kStoreHost);
  source->SetRequestFilter(
      base::BindRepeating(
          [](const std::string& path) { return !ResourceForPath(path).empty(); }),
      base::BindRepeating([](const std::string& path,
                             content::WebUIDataSource::GotDataCallback done) {
        std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
            std::string(ResourceForPath(path))));
      }));
  using network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ScriptSrc,
                                        "script-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::StyleSrc,
                                        "style-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ImgSrc,
                                        "img-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ConnectSrc,
                                        "connect-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::FrameAncestors,
                                        "frame-ancestors 'none';");
  web_ui->AddMessageHandler(std::make_unique<StoreHandler>());
}

StoreUI::~StoreUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(StoreUI)

StoreUIConfig::StoreUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kStoreHost) {}

}  // namespace velocity
