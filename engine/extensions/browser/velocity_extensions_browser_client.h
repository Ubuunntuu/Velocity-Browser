#ifndef VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_BROWSER_CLIENT_H_
#define VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_BROWSER_CLIENT_H_

#include <memory>
#include <string>
#include <vector>

#include "extensions/browser/extensions_browser_client.h"
#include "net/http/http_response_headers.h"

namespace extensions {
class ExtensionCache;
class ExtensionManagementClient;
class KioskDelegate;
class SafeBrowsingDelegate;
}  // namespace extensions

namespace velocity {

// The browser side of VELOCITY's extension support: tells //extensions how
// VELOCITY's profiles fit together and supplies the few services it can't
// provide itself.
//
// Profiles: every regular profile has its own extensions. Private profiles
// never run extensions (no "allow in private" switch exists yet), and no
// event, script or storage crosses from a regular profile into a private
// one: they are never the "same context".
class VelocityExtensionsBrowserClient : public extensions::ExtensionsBrowserClient {
 public:
  VelocityExtensionsBrowserClient();
  ~VelocityExtensionsBrowserClient() override;

  // Profiles report themselves alive/dead so IsValidContext() can answer.
  static void ContextCreated(content::BrowserContext* context);
  static void ContextDestroyed(content::BrowserContext* context);

  void Init() override;
  bool IsShuttingDown() override;
  bool AreExtensionsDisabled(const base::CommandLine& command_line,
                             content::BrowserContext* context) override;
  bool IsValidContext(void* context) override;
  bool IsSameContext(content::BrowserContext* first,
                     content::BrowserContext* second) override;
  bool HasOffTheRecordContext(content::BrowserContext* context) override;
  content::BrowserContext* GetOffTheRecordContext(
      content::BrowserContext* context) override;
  content::BrowserContext* GetOriginalContext(
      content::BrowserContext* context) override;
  content::BrowserContext* GetContextRedirectedToOriginal(
      content::BrowserContext* context) override;
  content::BrowserContext* GetContextRedirectedToOriginalWithoutAshInternals(
      content::BrowserContext* context) override;
  content::BrowserContext* GetContextOwnInstance(
      content::BrowserContext* context) override;
  content::BrowserContext* GetContextForOriginalOnly(
      content::BrowserContext* context) override;
  bool AreExtensionsDisabledForContext(
      content::BrowserContext* context) override;
  bool IsGuestSession(content::BrowserContext* context) const override;
  bool IsExtensionIncognitoEnabled(
      const extensions::ExtensionId& extension_id,
      content::BrowserContext* context) const override;
  bool IsExtensionIncognitoEnabled(
      const extensions::Extension* extension,
      content::BrowserContext* context) const override;
  bool CanExtensionCrossIncognito(
      const extensions::Extension* extension,
      content::BrowserContext* context) const override;
  extensions::BrowserContextLifetimeTracker* GetBrowserContextLifetimeTracker()
      override;
  base::FilePath GetBundleResourcePath(
      const network::ResourceRequest& request,
      const base::FilePath& extension_resources_path,
      int* resource_id) const override;
  void LoadResourceFromResourceBundle(
      const network::ResourceRequest& request,
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      const base::FilePath& resource_relative_path,
      int resource_id,
      scoped_refptr<net::HttpResponseHeaders> headers,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      content::BrowserContext* browser_context) override;
  bool AllowCrossRendererResourceLoad(
      const network::ResourceRequest& request,
      network::mojom::RequestDestination destination,
      ui::PageTransition page_transition,
      content::ChildProcessId child_id,
      bool is_incognito,
      const extensions::Extension* extension,
      const extensions::ExtensionSet& extensions,
      const extensions::ProcessMap& process_map,
      const GURL& upstream_url) override;
  void GetEarlyExtensionPrefsObservers(
      content::BrowserContext* context,
      std::vector<extensions::EarlyExtensionPrefsObserver*>* observers)
      const override;
  extensions::ProcessManagerDelegate* GetProcessManagerDelegate()
      const override;
  mojo::PendingRemote<network::mojom::URLLoaderFactory>
  GetControlledFrameEmbedderURLLoader(
      const url::Origin& app_origin,
      content::FrameTreeNodeId frame_tree_node_id,
      content::BrowserContext* browser_context) override;
  std::unique_ptr<extensions::ExtensionHostDelegate>
  CreateExtensionHostDelegate() override;
  bool DidVersionUpdate(content::BrowserContext* context) override;
  void PermitExternalProtocolHandler() override;
  bool IsInDemoMode() override;
  bool IsScreensaverInDemoMode(const std::string& app_id) override;
  bool IsRunningInForcedAppMode() override;
  bool IsAppModeForcedForApp(const extensions::ExtensionId& id) override;
  bool IsLoggedInAsPublicAccount() override;
  extensions::ExtensionSystemProvider* GetExtensionSystemFactory() override;
  void RegisterBrowserInterfaceBindersForFrame(
      mojo::BinderMapWithContext<content::RenderFrameHost*>* binder_map,
      content::RenderFrameHost* render_frame_host,
      const extensions::Extension* extension) const override;
  std::unique_ptr<extensions::RuntimeAPIDelegate> CreateRuntimeAPIDelegate(
      content::BrowserContext* context) const override;
  const extensions::ComponentExtensionResourceManager*
  GetComponentExtensionResourceManager() override;
  void BroadcastEventToRenderers(
      extensions::events::HistogramValue histogram_value,
      const std::string& event_name,
      scoped_refptr<const extensions::EventArgs> args,
      bool dispatch_to_off_the_record_profiles) override;
  extensions::ExtensionCache* GetExtensionCache() override;
  bool IsBackgroundUpdateAllowed() override;
  bool IsMinBrowserVersionSupported(const std::string& min_version) override;
  void CreateExtensionWebContentsObserver(
      content::WebContents* web_contents) override;
  extensions::ExtensionWebContentsObserver* GetExtensionWebContentsObserver(
      content::WebContents* web_contents) override;
  extensions::KioskDelegate* GetKioskDelegate() override;
  extensions::SafeBrowsingDelegate* GetSafeBrowsingDelegate() override;
  std::string GetApplicationLocale() override;
  extensions::ExtensionManagementClient* GetExtensionManagementClient(
      content::BrowserContext* context) override;
  // Tabs as chrome.tabs sees them (tabs_bridge.h).
  void GetTabAndWindowIdForWebContents(content::WebContents* web_contents,
                                       int* tab_id,
                                       int* window_id) override;
  bool IsValidTabId(content::BrowserContext* context,
                    int tab_id,
                    bool include_incognito,
                    content::WebContents** web_contents) const override;
  extensions::ScriptExecutor* GetScriptExecutorForTab(
      content::WebContents& web_contents) override;
  // CrxInstaller needs both (installs of signed .crx files).
  extensions::InstallTracker* GetInstallTracker(
      content::BrowserContext* context) override;
  extensions::InstallStageTracker* GetInstallStageTracker(
      content::BrowserContext* context) override;
  extensions::Blocklist* GetBlocklist(
      content::BrowserContext* context) override;
  std::unique_ptr<extensions::ScopedBrowserContextKeepAlive>
  CreateUpdaterKeepAlive(content::BrowserContext* context) override;
  std::unique_ptr<extensions::ScopedBrowserContextKeepAlive>
  CreateCrxInstallerKeepAlive(content::BrowserContext* context) override;
  // No in-page permission prompt yet: requests for more access at run time
  // (chrome.permissions.request()) are answered "no". Users grant access on
  // velocity://extensions instead.
  std::unique_ptr<extensions::ExtensionInstallPromptClient> CreateInstallPrompt(
      content::WebContents* web_contents,
      std::unique_ptr<extensions::InstallPromptData> prompt) override;
  std::unique_ptr<extensions::ExtensionInstallPromptClient>
  CreateInstallPromptForNativeWindow(
      gfx::NativeWindow native_window,
      content::BrowserContext& browser_context,
      std::unique_ptr<extensions::InstallPromptData> prompt) override;

 private:
  std::unique_ptr<extensions::ExtensionCache> extension_cache_;
  std::unique_ptr<extensions::KioskDelegate> kiosk_delegate_;
  std::unique_ptr<extensions::SafeBrowsingDelegate> safe_browsing_delegate_;
  std::unique_ptr<extensions::ExtensionManagementClient> management_client_;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSIONS_BROWSER_CLIENT_H_
