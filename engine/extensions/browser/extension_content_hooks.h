#ifndef VELOCITY_EXTENSIONS_BROWSER_EXTENSION_CONTENT_HOOKS_H_
#define VELOCITY_EXTENSIONS_BROWSER_EXTENSION_CONTENT_HOOKS_H_

#include <optional>
#include <string>
#include <vector>

#include "base/memory/scoped_refptr.h"
#include "content/public/browser/content_browser_client.h"

// The ContentBrowserClient hooks extension support needs, kept together so
// VelocityContentBrowserClient only forwards to them. Each mirrors what
// Chrome's ChromeContentBrowserClient(ExtensionsPart) does for extensions.
namespace velocity::extension_hooks {

// Lets a tab's content scripts reach the extension system (regular
// profiles only; private tabs never run extension code).
void AttachToTab(content::WebContents* web_contents);

// The chrome-extension:// scheme.
bool IsExtensionURL(const GURL& url);

// Records that a process hosts an extension (gives it extension APIs).
void SiteInstanceGotProcessAndSite(content::SiteInstance* site_instance);

// Marks extension processes on their command line.
void AppendRendererSwitches(base::CommandLine* command_line,
                            content::RenderProcessHost* host);

// chrome-extension:// loaders for navigations, workers, service-worker
// updates and subresources.
mojo::PendingRemote<network::mojom::URLLoaderFactory>
CreateNavigationLoaderFactory(const std::string& scheme,
                              content::FrameTreeNodeId frame_tree_node_id);
void RegisterWorkerMainResourceFactories(
    content::BrowserContext* browser_context,
    const std::optional<url::Origin>& request_initiator,
    content::ContentBrowserClient::NonNetworkURLLoaderFactoryMap* factories);
void RegisterServiceWorkerUpdateFactories(
    content::BrowserContext* browser_context,
    content::ContentBrowserClient::NonNetworkURLLoaderFactoryMap* factories);
void RegisterSubresourceFactories(
    int render_process_id,
    int render_frame_id,
    content::ContentBrowserClient::NonNetworkURLLoaderFactoryMap* factories);

// Browser <-> page interfaces //extensions uses.
void ExposeInterfacesToRenderer(
    blink::AssociatedInterfaceRegistry* associated_registry,
    content::RenderProcessHost* host);
void RegisterServiceWorkerAssociatedBinders(
    const content::ServiceWorkerVersionBaseInfo& info,
    blink::AssociatedInterfaceRegistry& associated_registry);
void RegisterFrameAssociatedBinders(
    content::RenderFrameHost& frame_host,
    blink::AssociatedInterfaceRegistry& associated_registry);
void RegisterFrameBinders(
    content::RenderFrameHost* render_frame_host,
    mojo::BinderMapWithContext<content::RenderFrameHost*>* map);

// Host permissions and CORS for extension requests.
void OverrideURLLoaderFactoryParams(
    content::BrowserContext* browser_context,
    const url::Origin& origin,
    bool is_for_isolated_world,
    bool is_for_service_worker,
    network::mojom::URLLoaderFactoryParams* factory_params);

// webRequest / declarativeNetRequest: proxies the page's loader factory,
// but only while some extension uses those APIs. Returns whether it did
// (callers then let it see redirects).
bool MaybeProxyURLLoaderFactory(
    content::BrowserContext* browser_context,
    content::RenderFrameHost* frame,
    int render_process_id,
    content::ContentBrowserClient::URLLoaderFactoryType type,
    const url::Origin& request_initiator,
    std::optional<int64_t> navigation_id,
    ukm::SourceIdObj ukm_source_id,
    network::URLLoaderFactoryBuilder& factory_builder,
    mojo::PendingRemote<network::mojom::TrustedURLLoaderHeaderClient>*
        header_client,
    scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner);

// Every extension shares one process per extension.
bool ShouldUseProcessPerSite(content::BrowserContext* browser_context,
                             const content::SecurityPrincipal& principal);

}  // namespace velocity::extension_hooks

#endif  // VELOCITY_EXTENSIONS_BROWSER_EXTENSION_CONTENT_HOOKS_H_
