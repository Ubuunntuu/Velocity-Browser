#include "velocity/browser/webui/extensions_ui.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/path_service.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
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
#include "ui/shell_dialogs/select_file_dialog.h"
#include "ui/shell_dialogs/select_file_policy.h"
#include "ui/shell_dialogs/selected_file_info.h"
#include "velocity/browser/test_automation.h"
#include "velocity/browser/webui/extensions_resources.h"
#include "velocity/extensions/browser/api/context_menus_api.h"
#include "velocity/extensions/browser/extensions_toolbar.h"
#include "velocity/extensions/browser/tabs_bridge.h"
#include "velocity/extensions/browser/velocity_extension_system.h"

namespace velocity {

namespace {

enum class Pick { kNone, kFolder, kCrx };

class ExtensionsHandler : public content::WebUIMessageHandler,
                          public extensions::ExtensionRegistryObserver,
                          public ui::SelectFileDialog::Listener {
 public:
  ExtensionsHandler() = default;
  ~ExtensionsHandler() override {
    if (dialog_) dialog_->ListenerDestroyed();
  }

  void RegisterMessages() override {
    Register("list", &ExtensionsHandler::HandleList);
    Register("approve", &ExtensionsHandler::HandleApprove);
    Register("turnOff", &ExtensionsHandler::HandleTurnOff);
    Register("remove", &ExtensionsHandler::HandleRemove);
    Register("reload", &ExtensionsHandler::HandleReload);
    Register("loadUnpacked", &ExtensionsHandler::HandleLoadUnpacked);
    Register("installCrx", &ExtensionsHandler::HandleInstallCrx);
#if defined(VELOCITY_TEST_AUTOMATION)
    // e2e only (developer builds, test runs): the toolbar and right-click
    // menu are native UI a script can't click.
    if (TestAutomationStarted()) {
      Register("testToolbar", &ExtensionsHandler::HandleTestToolbar);
      Register("testClickAction", &ExtensionsHandler::HandleTestClickAction);
      Register("testIconMenu", &ExtensionsHandler::HandleTestIconMenu);
      Register("testToggleMenu", &ExtensionsHandler::HandleTestToggleMenu);
      Register("testClickAdd", &ExtensionsHandler::HandleTestClickAdd);
      Register("testIconCommand", &ExtensionsHandler::HandleTestIconCommand);
      Register("testMenuItems", &ExtensionsHandler::HandleTestMenuItems);
      Register("testClickMenuItem",
               &ExtensionsHandler::HandleTestClickMenuItem);
    }
#endif
  }

  void OnJavascriptAllowed() override {
    observation_.Observe(extensions::ExtensionRegistry::Get(context()));
  }
  void OnJavascriptDisallowed() override {
    observation_.Reset();
    weak_factory_.InvalidateWeakPtrs();
  }

 private:
  using Handler = void (ExtensionsHandler::*)(const base::ListValue&);
  void Register(const char* message, Handler handler) {
    web_ui()->RegisterMessageCallback(
        message, base::BindRepeating(handler, base::Unretained(this)));
  }

  // The profile whose extensions this is (a private window shows its
  // parent's; extensions never run in the private window itself).
  content::BrowserContext* context() {
    return extensions::ExtensionsBrowserClient::Get()->GetOriginalContext(
        web_ui()->GetWebContents()->GetBrowserContext());
  }
  VelocityExtensionSystem* system() {
    return static_cast<VelocityExtensionSystem*>(
        extensions::ExtensionSystem::Get(context()));
  }

  base::DictValue State() {
    base::DictValue d;
    d.Set("extensions", system()->Describe());
    d.Set("private",
          web_ui()->GetWebContents()->GetBrowserContext()->IsOffTheRecord());
    return d;
  }

  // args: [callbackId] -> state
  void HandleList(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    Resolve(args[0].GetString(), State());
  }

  // args: [callbackId, extensionId] -> state
  void HandleAction(const base::ListValue& args,
                    bool (VelocityExtensionSystem::*action)(
                        const extensions::ExtensionId&)) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    (system()->*action)(args[1].GetString());
    Resolve(args[0].GetString(), State());
  }
  void HandleApprove(const base::ListValue& args) {
    HandleAction(args, &VelocityExtensionSystem::Approve);
  }
  void HandleTurnOff(const base::ListValue& args) {
    HandleAction(args, &VelocityExtensionSystem::TurnOff);
  }
  void HandleRemove(const base::ListValue& args) {
    HandleAction(args, &VelocityExtensionSystem::Remove);
  }
  void HandleReload(const base::ListValue& args) {
    HandleAction(args, &VelocityExtensionSystem::Reload);
  }

  // args: [callbackId] -> {cancelled} | {ok, name, id} | {error}
  void HandleLoadUnpacked(const base::ListValue& args) {
    StartPick(args, Pick::kFolder);
  }
  void HandleInstallCrx(const base::ListValue& args) {
    StartPick(args, Pick::kCrx);
  }

  void StartPick(const base::ListValue& args, Pick kind) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    if (pick_ != Pick::kNone) {  // one dialog at a time
      base::DictValue busy;
      busy.Set("cancelled", true);
      Resolve(args[0].GetString(), std::move(busy));
      return;
    }
    pick_ = kind;
    pick_callback_ = args[0].GetString();
#if defined(VELOCITY_TEST_AUTOMATION)
    // e2e only: the system file dialog can't be driven from a script, so
    // test runs (throwaway profiles only) read the "picked" path from the
    // file named by --velocity-test-pick-file. Not in release builds. The
    // checks touch the disk, so they run off the UI thread.
    const base::CommandLine& cl = *base::CommandLine::ForCurrentProcess();
    if (cl.HasSwitch("velocity-test-pick-file")) {
      base::ThreadPool::PostTaskAndReplyWithResult(
          FROM_HERE, {base::MayBlock()},
          base::BindOnce([]() -> std::optional<base::FilePath> {
            const base::CommandLine& cl =
                *base::CommandLine::ForCurrentProcess();
            base::FilePath home;
            base::PathService::Get(base::DIR_HOME, &home);
            if (!IsTestAutomationRun(cl.GetSwitchValuePath("user-data-dir"),
                                     home.Append(".config/velocity"))) {
              return std::nullopt;
            }
            std::string path;
            base::ReadFileToString(
                cl.GetSwitchValuePath("velocity-test-pick-file"), &path);
            return base::FilePath(
                base::TrimWhitespaceASCII(path, base::TRIM_ALL));
          }),
          base::BindOnce(&ExtensionsHandler::PickedForTest,
                         weak_factory_.GetWeakPtr()));
      return;
    }
#endif
    OpenDialog();
  }

#if defined(VELOCITY_TEST_AUTOMATION)
  void PickedForTest(std::optional<base::FilePath> path) {
    if (path) {
      Picked(std::move(*path));
    } else {
      OpenDialog();  // not a throwaway test profile: the real dialog
    }
  }
#endif

  void OpenDialog() {
    const Pick kind = pick_;
    dialog_ = ui::SelectFileDialog::Create(this, nullptr);
    ui::SelectFileDialog::FileTypeInfo types;
    if (kind == Pick::kCrx) {
      types.extensions = {{FILE_PATH_LITERAL("crx")}};
      types.extension_description_overrides = {u"Extension package (.crx)"};
    }
    dialog_->SelectFile(
        kind == Pick::kFolder ? ui::SelectFileDialog::SELECT_FOLDER
                              : ui::SelectFileDialog::SELECT_OPEN_FILE,
        kind == Pick::kFolder ? u"Choose the extension's folder"
                              : u"Choose an extension package",
        base::FilePath(), kind == Pick::kCrx ? &types : nullptr,
        kind == Pick::kCrx ? 1 : 0, FILE_PATH_LITERAL(""),
        web_ui()->GetWebContents()->GetTopLevelNativeWindow());
  }

  // ui::SelectFileDialog::Listener:
  void FileSelected(const ui::SelectedFileInfo& file, int) override {
    dialog_ = nullptr;
    Picked(file.path());
  }
  void FileSelectionCanceled() override {
    dialog_ = nullptr;
    Picked(base::FilePath());
  }

  void Picked(base::FilePath path) {
    const Pick kind = std::exchange(pick_, Pick::kNone);
    std::string callback_id = std::move(pick_callback_);
    if (path.empty() || kind == Pick::kNone) {
      base::DictValue cancelled;
      cancelled.Set("cancelled", true);
      Resolve(callback_id, std::move(cancelled));
      return;
    }
    auto done = base::BindOnce(&ExtensionsHandler::Installed,
                               weak_factory_.GetWeakPtr(), callback_id);
    if (kind == Pick::kFolder) {
      system()->LoadUnpacked(path, std::move(done));
    } else {
      system()->InstallCrx(path, std::move(done));
    }
  }

  void Installed(std::string callback_id,
                 const extensions::Extension* extension,
                 const std::u16string& error) {
    base::DictValue out;
    if (extension) {
      out.Set("ok", true);
      out.Set("id", extension->id());
      out.Set("name", extension->name());
    } else {
      out.Set("error", error.empty() ? "It couldn't be added."
                                     : base::UTF16ToUTF8(error));
    }
    Resolve(callback_id, std::move(out));
  }

#if defined(VELOCITY_TEST_AUTOMATION)
  // Window `id` as chrome.windows sees it (0 = last focused).
  VelocityWindow* TestWindow(const base::Value& id) {
    if (id.is_int() && id.GetInt() > 0)
      return tabs_bridge::FindWindow(context(), id.GetInt());
    return tabs_bridge::LastFocusedWindow(context());
  }
  // args: [callbackId, windowId] -> {items}
  void HandleTestToolbar(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string()) return;
    AllowJavascript();
    base::DictValue out;
    if (VelocityWindow* w = TestWindow(args[1]))
      out = ExtensionsToolbar::Describe(w);
    Resolve(args[0].GetString(), std::move(out));
  }
  // args: [callbackId, windowId, extensionId] -> {items: the right-click
  // menu of its icon}
  void HandleTestIconMenu(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[2].is_string())
      return;
    AllowJavascript();
    base::DictValue out;
    if (VelocityWindow* w = TestWindow(args[1])) {
      out.Set("items",
              ExtensionsToolbar::DescribeIconMenu(w, args[2].GetString()));
    }
    Resolve(args[0].GetString(), std::move(out));
  }
  // args: [callbackId, windowId] -> {ok}: clicks "Add to VELOCITY".
  void HandleTestClickAdd(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string()) return;
    AllowJavascript();
    VelocityWindow* w = TestWindow(args[1]);
    base::DictValue out;
    out.Set("ok", w && ExtensionsToolbar::ClickAddForTesting(w));
    Resolve(args[0].GetString(), std::move(out));
  }
  // args: [callbackId, windowId] -> {}: opens or closes the puzzle menu.
  void HandleTestToggleMenu(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string()) return;
    AllowJavascript();
    if (VelocityWindow* w = TestWindow(args[1]))
      ExtensionsToolbar::ToggleMenuForTesting(w);
    Resolve(args[0].GetString(), base::DictValue());
  }
  // args: [callbackId, windowId, extensionId, command] -> {ok}
  void HandleTestIconCommand(const base::ListValue& args) {
    if (args.size() != 4 || !args[0].is_string() || !args[2].is_string() ||
        !args[3].is_string()) {
      return;
    }
    AllowJavascript();
    VelocityWindow* w = TestWindow(args[1]);
    base::DictValue out;
    out.Set("ok", w && ExtensionsToolbar::RunIconMenuCommandForTesting(
                           w, args[2].GetString(), args[3].GetString()));
    Resolve(args[0].GetString(), std::move(out));
  }
  // args: [callbackId, windowId, extensionId] -> {ok}
  void HandleTestClickAction(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[2].is_string())
      return;
    AllowJavascript();
    VelocityWindow* w = TestWindow(args[1]);
    base::DictValue out;
    out.Set("ok", w && ExtensionsToolbar::ExecuteAction(w, args[2].GetString()));
    Resolve(args[0].GetString(), std::move(out));
  }
  // A right-click on tab `tabId`: {linkUrl, srcUrl, mediaType, selection,
  // editable, frameUrl}.
  MenuContext TestMenuContext(content::WebContents* tab,
                              const base::Value& spec) {
    MenuContext c;
    c.page_url = tab->GetLastCommittedURL();
    if (!spec.is_dict()) return c;
    const base::DictValue& d = spec.GetDict();
    auto url = [&](const char* key) {
      const std::string* s = d.FindString(key);
      return s ? GURL(*s) : GURL();
    };
    c.link_url = url("linkUrl");
    c.src_url = url("srcUrl");
    c.frame_url = url("frameUrl");
    if (const std::string* s = d.FindString("mediaType")) c.media_type = *s;
    if (const std::string* s = d.FindString("selection")) c.selection_text = *s;
    c.editable = d.FindBool("editable").value_or(false);
    return c;
  }
  // args: [callbackId, tabId, spec] -> {items: [{extensionId, id, title,
  // type, checked, parentId}]}
  void HandleTestMenuItems(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[1].is_int()) return;
    AllowJavascript();
    base::ListValue items;
    if (content::WebContents* tab =
            tabs_bridge::FindTab(context(), args[1].GetInt())) {
      for (const ExtensionMenuItem& item :
           MenuItemsFor(tab, TestMenuContext(tab, args[2]))) {
        base::DictValue d = item.ToValue();
        d.Set("extensionId", item.extension_id);
        items.Append(std::move(d));
      }
    }
    base::DictValue out;
    out.Set("items", std::move(items));
    Resolve(args[0].GetString(), std::move(out));
  }
  // args: [callbackId, tabId, spec, extensionId, itemId] -> {ok}
  void HandleTestClickMenuItem(const base::ListValue& args) {
    if (args.size() != 5 || !args[0].is_string() || !args[1].is_int() ||
        !args[3].is_string() || !args[4].is_string()) {
      return;
    }
    AllowJavascript();
    bool ok = false;
    if (content::WebContents* tab =
            tabs_bridge::FindTab(context(), args[1].GetInt())) {
      const MenuContext c = TestMenuContext(tab, args[2]);
      for (const ExtensionMenuItem& item : MenuItemsFor(tab, c)) {
        if (item.extension_id == args[3].GetString() &&
            item.id == args[4].GetString()) {
          OnMenuItemClicked(tab, c, item);
          ok = true;
          break;
        }
      }
    }
    base::DictValue out;
    out.Set("ok", ok);
    Resolve(args[0].GetString(), std::move(out));
  }
#endif

  void Resolve(const std::string& callback_id, base::DictValue value) {
    if (!IsJavascriptAllowed()) return;
    ResolveJavascriptCallback(base::Value(callback_id),
                              base::Value(std::move(value)));
  }

  void Changed() {
    if (IsJavascriptAllowed()) FireWebUIListener("changed", State());
  }

  // ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext*,
                         const extensions::Extension*) override {
    Changed();
  }
  void OnExtensionUnloaded(content::BrowserContext*,
                           const extensions::Extension*,
                           extensions::UnloadedExtensionReason) override {
    Changed();
  }
  void OnExtensionInstalled(content::BrowserContext*,
                            const extensions::Extension*,
                            bool) override {
    Changed();
  }
  void OnExtensionUninstalled(content::BrowserContext*,
                              const extensions::Extension*,
                              extensions::UninstallReason) override {
    Changed();
  }

  Pick pick_ = Pick::kNone;
  std::string pick_callback_;
  scoped_refptr<ui::SelectFileDialog> dialog_;
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      observation_{this};
  base::WeakPtrFactory<ExtensionsHandler> weak_factory_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kExtensionsHtml;
  if (path == "extensions.js") return kExtensionsJs;
  if (path == "extensions.css") return kExtensionsCss;
  return {};
}

}  // namespace

ExtensionsUI::ExtensionsUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kExtensionsHost);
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
  web_ui->AddMessageHandler(std::make_unique<ExtensionsHandler>());
}

ExtensionsUI::~ExtensionsUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(ExtensionsUI)

ExtensionsUIConfig::ExtensionsUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kExtensionsHost) {}

}  // namespace velocity
