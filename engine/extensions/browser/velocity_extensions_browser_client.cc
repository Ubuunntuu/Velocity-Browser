#include "velocity/extensions/browser/velocity_extensions_browser_client.h"

#include <set>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "extensions/browser/api/core_extensions_browser_api_provider.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_install_prompt_client.h"
#include "extensions/browser/extension_management_client.h"
#include "extensions/browser/install_prompt_data.h"
#include "extensions/browser/scoped_extension_keep_alive.h"
#include "extensions/common/permissions/permission_set.h"
#include "extensions/browser/extensions_browser_interface_binders.h"
#include "extensions/browser/kiosk/kiosk_delegate.h"
#include "extensions/browser/safe_browsing_delegate.h"
#include "extensions/browser/updater/null_extension_cache.h"
#include "extensions/browser/url_request_util.h"
#include "extensions/common/switches.h"
#include "extensions/common/url_pattern_set.h"
#include "net/http/http_response_headers.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/extensions/browser/velocity_extension_host_delegate.h"
#include "velocity/extensions/browser/tabs_bridge.h"
#include "velocity/extensions/browser/velocity_extensions_api_client.h"
#include "velocity/extensions/browser/velocity_extensions_browser_api_provider.h"
#include "velocity/extensions/browser/velocity_extension_system.h"
#include "velocity/extensions/browser/velocity_extension_web_contents_observer.h"
#include "velocity/extensions/browser/velocity_runtime_api_delegate.h"

namespace velocity {

namespace {

std::set<void*>& LiveContexts() {
  static base::NoDestructor<std::set<void*>> contexts;
  return *contexts;
}

VelocityBrowserContext* AsVelocity(content::BrowserContext* context) {
  return static_cast<VelocityBrowserContext*>(context);
}

// No enterprise policy: nothing is force-installed, blocked or restricted
// by an administrator. Unpacked loading is allowed (it's the only way in
// during stage 1; the extensions page will put it behind a user action).
class NoPolicyManagementClient : public extensions::ExtensionManagementClient {
 public:
  bool UpdatesFromWebstore(const extensions::Extension&) override {
    return false;
  }
  bool IsInstallationExplicitlyAllowed(const extensions::ExtensionId&) override {
    return false;
  }
  bool IsForceInstalledInLowTrustEnvironment(
      const extensions::Extension&) override {
    return false;
  }
  const extensions::URLPatternSet& GetPolicyBlockedHosts(
      const extensions::Extension*) override {
    return extensions::URLPatternSet::Empty();
  }
  const extensions::URLPatternSet& GetPolicyAllowedHosts(
      const extensions::Extension*) override {
    return extensions::URLPatternSet::Empty();
  }
  bool UsesDefaultPolicyHostRestrictions(
      const extensions::Extension*) override {
    return false;
  }
  bool BlocklistedByDefault() const override { return false; }
  GURL GetEffectiveUpdateURL(const extensions::Extension&) override {
    return GURL();
  }
  bool IsAllowedManifestType(extensions::Manifest::Type type,
                             const std::string&) const override {
    // Extensions only: no legacy packaged/hosted apps, themes or
    // shared modules.
    return type == extensions::Manifest::Type::kExtension;
  }
  extensions::ManagedInstallationMode GetInstallationMode(
      const extensions::Extension*) override {
    return extensions::ManagedInstallationMode::kAllowed;
  }
  extensions::ManagedInstallationMode GetInstallationMode(
      const extensions::ExtensionId&, const std::string&) override {
    return extensions::ManagedInstallationMode::kAllowed;
  }
  bool IsInstallationExplicitlyBlocked(const extensions::ExtensionId&) override {
    return false;
  }
  const std::string BlockedInstallMessage(
      const extensions::ExtensionId&) override {
    return std::string();
  }
  bool IsPermissionSetAllowed(const extensions::Extension*,
                              const extensions::PermissionSet&) override {
    return true;
  }
  bool IsPermissionSetAllowed(const extensions::ExtensionId&,
                              const std::string&,
                              const extensions::PermissionSet&) override {
    return true;
  }
};

// Answers every prompt with "no" (see CreateInstallPrompt in the header).
class RefusingInstallPrompt : public extensions::ExtensionInstallPromptClient {
 public:
  using Result = extensions::ExtensionInstallPromptClient::Result;
  static void Refuse(DoneCallback done) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(done),
                                  DoneCallbackPayload(Result::USER_CANCELED)));
  }
  void OnInstallSuccess(scoped_refptr<const extensions::Extension>,
                        SkBitmap*) override {}
  void OnInstallFailure(const extensions::CrxInstallError&) override {}
  void SetUseAppInstalledBubble(bool) override {}
  void SetSkipPostInstallUI(bool) override {}
  void ConfirmInstall(DoneCallback done,
                      const extensions::Extension*) override {
    Refuse(std::move(done));
  }
  void ConfirmReEnable(DoneCallback done,
                       const extensions::Extension*,
                       content::BrowserContext*) override {
    Refuse(std::move(done));
  }
  void ConfirmPermissions(
      DoneCallback done,
      const extensions::Extension*,
      std::unique_ptr<const extensions::PermissionSet>) override {
    Refuse(std::move(done));
  }
  void ShowInstallDialog(DoneCallback done,
                         const extensions::Extension*,
                         const SkBitmap*) override {
    Refuse(std::move(done));
  }
};

// CrxInstaller holds one while it works. Profiles here live until the
// browser exits, and the installer drops its profile pointer when the
// profile shuts down (KeyedService shutdown notifier), so nothing to hold.
class NoopKeepAlive : public extensions::ScopedBrowserContextKeepAlive {};

class NoKioskDelegate : public extensions::KioskDelegate {
 public:
  bool IsAutoLaunchedKioskApp(const extensions::ExtensionId&) const override {
    return false;
  }
};

}  // namespace

VelocityExtensionsBrowserClient::VelocityExtensionsBrowserClient()
    : extension_cache_(std::make_unique<extensions::NullExtensionCache>()),
      kiosk_delegate_(std::make_unique<NoKioskDelegate>()),
      safe_browsing_delegate_(
          std::make_unique<extensions::SafeBrowsingDelegate>()),
      management_client_(std::make_unique<NoPolicyManagementClient>()) {
  AddAPIProvider(
      std::make_unique<extensions::CoreExtensionsBrowserAPIProvider>());
  AddAPIProvider(std::make_unique<VelocityExtensionsBrowserAPIProvider>());
  // Last, so it overrides: the Web Store's private API answers "no".
  AddAPIProvider(std::make_unique<VelocityRefusedFunctionsProvider>());
}

void VelocityExtensionsBrowserClient::GetTabAndWindowIdForWebContents(
    content::WebContents* web_contents,
    int* tab_id,
    int* window_id) {
  *tab_id = tabs_bridge::TabIdOf(web_contents);
  *window_id = tabs_bridge::WindowIdOf(tabs_bridge::WindowOf(web_contents));
}

bool VelocityExtensionsBrowserClient::IsValidTabId(
    content::BrowserContext* context,
    int tab_id,
    bool include_incognito,
    content::WebContents** web_contents) const {
  // Private windows' tabs have no ids (extensions never run there).
  content::WebContents* tab = tabs_bridge::FindTab(context, tab_id);
  if (web_contents) *web_contents = tab;
  return tab != nullptr;
}

extensions::ScriptExecutor*
VelocityExtensionsBrowserClient::GetScriptExecutorForTab(
    content::WebContents& web_contents) {
  return tabs_bridge::ScriptExecutorFor(&web_contents);
}

VelocityExtensionsBrowserClient::~VelocityExtensionsBrowserClient() = default;

// static
void VelocityExtensionsBrowserClient::ContextCreated(
    content::BrowserContext* context) {
  LiveContexts().insert(context);
}

// static
void VelocityExtensionsBrowserClient::ContextDestroyed(
    content::BrowserContext* context) {
  LiveContexts().erase(context);
}

void VelocityExtensionsBrowserClient::Init() {}

bool VelocityExtensionsBrowserClient::IsShuttingDown() {
  return false;
}

bool VelocityExtensionsBrowserClient::AreExtensionsDisabled(
    const base::CommandLine& command_line,
    content::BrowserContext*) {
  return command_line.HasSwitch(extensions::switches::kDisableExtensions);
}

bool VelocityExtensionsBrowserClient::IsValidContext(void* context) {
  return LiveContexts().contains(context);
}

bool VelocityExtensionsBrowserClient::IsSameContext(
    content::BrowserContext* first,
    content::BrowserContext* second) {
  // A private profile is never the "same" as its parent: nothing an
  // extension does in the regular profile reaches private windows.
  return first == second;
}

bool VelocityExtensionsBrowserClient::HasOffTheRecordContext(
    content::BrowserContext*) {
  return false;
}

content::BrowserContext*
VelocityExtensionsBrowserClient::GetOffTheRecordContext(
    content::BrowserContext*) {
  return nullptr;
}

content::BrowserContext* VelocityExtensionsBrowserClient::GetOriginalContext(
    content::BrowserContext* context) {
  return AsVelocity(context)->original();
}

content::BrowserContext*
VelocityExtensionsBrowserClient::GetContextRedirectedToOriginal(
    content::BrowserContext* context) {
  return GetOriginalContext(context);
}

content::BrowserContext*
VelocityExtensionsBrowserClient::GetContextRedirectedToOriginalWithoutAshInternals(
    content::BrowserContext* context) {
  return GetOriginalContext(context);
}

content::BrowserContext* VelocityExtensionsBrowserClient::GetContextOwnInstance(
    content::BrowserContext* context) {
  return context;
}

content::BrowserContext*
VelocityExtensionsBrowserClient::GetContextForOriginalOnly(
    content::BrowserContext* context) {
  return context->IsOffTheRecord() ? nullptr : context;
}

bool VelocityExtensionsBrowserClient::AreExtensionsDisabledForContext(
    content::BrowserContext* context) {
  return context->IsOffTheRecord();
}

bool VelocityExtensionsBrowserClient::IsGuestSession(
    content::BrowserContext*) const {
  return false;
}

bool VelocityExtensionsBrowserClient::IsExtensionIncognitoEnabled(
    const extensions::ExtensionId&,
    content::BrowserContext*) const {
  return false;
}

bool VelocityExtensionsBrowserClient::IsExtensionIncognitoEnabled(
    const extensions::Extension*,
    content::BrowserContext*) const {
  return false;
}

bool VelocityExtensionsBrowserClient::CanExtensionCrossIncognito(
    const extensions::Extension*,
    content::BrowserContext*) const {
  return false;
}

extensions::BrowserContextLifetimeTracker*
VelocityExtensionsBrowserClient::GetBrowserContextLifetimeTracker() {
  // Optional (callers check for null): private profiles never host
  // extension listeners, so nothing needs to hear about them coming/going.
  return nullptr;
}

// VELOCITY ships no component extensions, so nothing is ever served from
// the resource bundle.
base::FilePath VelocityExtensionsBrowserClient::GetBundleResourcePath(
    const network::ResourceRequest&,
    const base::FilePath&,
    int* resource_id) const {
  *resource_id = 0;
  return base::FilePath();
}

void VelocityExtensionsBrowserClient::LoadResourceFromResourceBundle(
    const network::ResourceRequest&,
    mojo::PendingReceiver<network::mojom::URLLoader>,
    const base::FilePath&,
    int,
    scoped_refptr<net::HttpResponseHeaders>,
    mojo::PendingRemote<network::mojom::URLLoaderClient>,
    content::BrowserContext*) {
  NOTREACHED() << "VELOCITY has no bundled extension resources";
}

bool VelocityExtensionsBrowserClient::AllowCrossRendererResourceLoad(
    const network::ResourceRequest& request,
    network::mojom::RequestDestination destination,
    ui::PageTransition page_transition,
    content::ChildProcessId child_id,
    bool is_incognito,
    const extensions::Extension* extension,
    const extensions::ExtensionSet& extensions,
    const extensions::ProcessMap& process_map,
    const GURL& upstream_url) {
  bool allowed = false;
  if (extensions::url_request_util::AllowCrossRendererResourceLoad(
          request, destination, page_transition, child_id, is_incognito,
          extension, extensions, process_map, upstream_url, &allowed)) {
    return allowed;
  }
  return false;  // undecided: block (web_accessible_resources only)
}

void VelocityExtensionsBrowserClient::GetEarlyExtensionPrefsObservers(
    content::BrowserContext*,
    std::vector<extensions::EarlyExtensionPrefsObserver*>*) const {}

extensions::ProcessManagerDelegate*
VelocityExtensionsBrowserClient::GetProcessManagerDelegate() const {
  return nullptr;  // optional; every background context is allowed
}

mojo::PendingRemote<network::mojom::URLLoaderFactory>
VelocityExtensionsBrowserClient::GetControlledFrameEmbedderURLLoader(
    const url::Origin&,
    content::FrameTreeNodeId,
    content::BrowserContext*) {
  return {};  // no Controlled Frame (isolated web apps only)
}

std::unique_ptr<extensions::ExtensionHostDelegate>
VelocityExtensionsBrowserClient::CreateExtensionHostDelegate() {
  return std::make_unique<VelocityExtensionHostDelegate>();
}

bool VelocityExtensionsBrowserClient::DidVersionUpdate(
    content::BrowserContext*) {
  return false;
}

void VelocityExtensionsBrowserClient::PermitExternalProtocolHandler() {}

bool VelocityExtensionsBrowserClient::IsInDemoMode() {
  return false;
}

bool VelocityExtensionsBrowserClient::IsScreensaverInDemoMode(
    const std::string&) {
  return false;
}

bool VelocityExtensionsBrowserClient::IsRunningInForcedAppMode() {
  return false;
}

bool VelocityExtensionsBrowserClient::IsAppModeForcedForApp(
    const extensions::ExtensionId&) {
  return false;
}

bool VelocityExtensionsBrowserClient::IsLoggedInAsPublicAccount() {
  return false;
}

extensions::ExtensionSystemProvider*
VelocityExtensionsBrowserClient::GetExtensionSystemFactory() {
  return VelocityExtensionSystemFactory::GetInstance();
}

void VelocityExtensionsBrowserClient::RegisterBrowserInterfaceBindersForFrame(
    mojo::BinderMapWithContext<content::RenderFrameHost*>* binder_map,
    content::RenderFrameHost* render_frame_host,
    const extensions::Extension* extension) const {
  extensions::PopulateExtensionFrameBinders(binder_map, render_frame_host,
                                            extension);
}

std::unique_ptr<extensions::RuntimeAPIDelegate>
VelocityExtensionsBrowserClient::CreateRuntimeAPIDelegate(
    content::BrowserContext* context) const {
  return std::make_unique<VelocityRuntimeAPIDelegate>(context);
}

const extensions::ComponentExtensionResourceManager*
VelocityExtensionsBrowserClient::GetComponentExtensionResourceManager() {
  return nullptr;
}

void VelocityExtensionsBrowserClient::BroadcastEventToRenderers(
    extensions::events::HistogramValue histogram_value,
    const std::string& event_name,
    scoped_refptr<const extensions::EventArgs> args,
    bool) {
  if (!content::BrowserThread::CurrentlyOn(content::BrowserThread::UI)) {
    content::GetUIThreadTaskRunner({})->PostTask(
        FROM_HERE,
        base::BindOnce(
            &VelocityExtensionsBrowserClient::BroadcastEventToRenderers,
            base::Unretained(this), histogram_value, event_name,
            std::move(args), false));
    return;
  }
  // Regular profiles only (private ones never run extensions).
  for (void* raw : LiveContexts()) {
    auto* context = static_cast<content::BrowserContext*>(raw);
    if (context->IsOffTheRecord()) continue;
    auto* router = extensions::EventRouter::Get(context);
    if (!router) continue;
    router->BroadcastEvent(std::make_unique<extensions::Event>(
        histogram_value, event_name, args, context));
  }
}

extensions::ExtensionCache*
VelocityExtensionsBrowserClient::GetExtensionCache() {
  return extension_cache_.get();
}

bool VelocityExtensionsBrowserClient::IsBackgroundUpdateAllowed() {
  return false;  // no extension auto-update yet
}

bool VelocityExtensionsBrowserClient::IsMinBrowserVersionSupported(
    const std::string&) {
  return true;
}

void VelocityExtensionsBrowserClient::CreateExtensionWebContentsObserver(
    content::WebContents* web_contents) {
  VelocityExtensionWebContentsObserver::CreateForWebContents(web_contents);
}

extensions::ExtensionWebContentsObserver*
VelocityExtensionsBrowserClient::GetExtensionWebContentsObserver(
    content::WebContents* web_contents) {
  return VelocityExtensionWebContentsObserver::FromWebContents(web_contents);
}

extensions::KioskDelegate* VelocityExtensionsBrowserClient::GetKioskDelegate() {
  return kiosk_delegate_.get();
}

extensions::SafeBrowsingDelegate*
VelocityExtensionsBrowserClient::GetSafeBrowsingDelegate() {
  return safe_browsing_delegate_.get();
}

std::string VelocityExtensionsBrowserClient::GetApplicationLocale() {
  return l10n_util::GetApplicationLocale(std::string());
}

extensions::ExtensionManagementClient*
VelocityExtensionsBrowserClient::GetExtensionManagementClient(
    content::BrowserContext*) {
  return management_client_.get();
}

extensions::InstallTracker* VelocityExtensionsBrowserClient::GetInstallTracker(
    content::BrowserContext* context) {
  auto* system = static_cast<VelocityExtensionSystem*>(
      extensions::ExtensionSystem::Get(context));
  return system ? system->install_tracker() : nullptr;
}

extensions::InstallStageTracker*
VelocityExtensionsBrowserClient::GetInstallStageTracker(
    content::BrowserContext* context) {
  auto* system = static_cast<VelocityExtensionSystem*>(
      extensions::ExtensionSystem::Get(context));
  return system ? system->install_stage_tracker() : nullptr;
}

extensions::Blocklist* VelocityExtensionsBrowserClient::GetBlocklist(
    content::BrowserContext* context) {
  auto* system = static_cast<VelocityExtensionSystem*>(
      extensions::ExtensionSystem::Get(context));
  return system ? system->blocklist() : nullptr;
}

std::unique_ptr<extensions::ScopedBrowserContextKeepAlive>
VelocityExtensionsBrowserClient::CreateUpdaterKeepAlive(
    content::BrowserContext* context) {
  if (!IsValidContext(context)) return nullptr;
  return std::make_unique<NoopKeepAlive>();
}

std::unique_ptr<extensions::ScopedBrowserContextKeepAlive>
VelocityExtensionsBrowserClient::CreateCrxInstallerKeepAlive(
    content::BrowserContext* context) {
  return CreateUpdaterKeepAlive(context);
}

std::unique_ptr<extensions::ExtensionInstallPromptClient>
VelocityExtensionsBrowserClient::CreateInstallPrompt(
    content::WebContents*,
    std::unique_ptr<extensions::InstallPromptData>) {
  return std::make_unique<RefusingInstallPrompt>();
}

std::unique_ptr<extensions::ExtensionInstallPromptClient>
VelocityExtensionsBrowserClient::CreateInstallPromptForNativeWindow(
    gfx::NativeWindow,
    content::BrowserContext&,
    std::unique_ptr<extensions::InstallPromptData>) {
  return std::make_unique<RefusingInstallPrompt>();
}

}  // namespace velocity
