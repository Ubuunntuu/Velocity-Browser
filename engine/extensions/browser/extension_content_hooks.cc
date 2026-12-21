#include "velocity/extensions/browser/extension_content_hooks.h"

#include "ui/views/view.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/extensions/browser/extensions_toolbar.h"
#include "velocity/extensions/browser/tabs_bridge.h"

#include <utility>

#include "base/command_line.h"
#include "content/public/browser/browser_context.h"
#include "content/public/common/child_process_id.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/service_worker_version_base_info.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/api/web_request/web_request_api.h"
#include "extensions/browser/api/web_request/extension_web_request_event_router.h"
#include "extensions/browser/browser_context_keyed_api_factory.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_protocols.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_web_contents_observer.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/browser/process_map.h"
#include "extensions/browser/renderer_startup_helper.h"
#include "extensions/browser/service_worker/service_worker_host.h"
#include "extensions/browser/url_loader_factory_manager.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/event_router.mojom.h"
#include "extensions/common/mojom/frame.mojom.h"
#include "extensions/common/mojom/renderer_host.mojom.h"
#include "extensions/common/mojom/service_worker_host.mojom.h"
#include "extensions/common/switches.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_registry.h"

namespace velocity::extension_hooks {

namespace {

bool Disabled(content::BrowserContext* context) {
  return extensions::ExtensionsBrowserClient::Get()
      ->AreExtensionsDisabledForContext(context);
}

const extensions::Extension* EnabledExtensionFor(
    content::BrowserContext* context,
    const content::SecurityPrincipal& principal) {
  if (!principal.SchemeIs(extensions::kExtensionScheme)) return nullptr;
  return extensions::ExtensionRegistry::Get(context)
      ->enabled_extensions()
      .GetByID(extensions::ExtensionId(principal.GetHost()));
}

}  // namespace

void AttachToTab(content::WebContents* web_contents,
                 content::WebContents* replaces) {
  auto* client = extensions::ExtensionsBrowserClient::Get();
  if (!client || Disabled(web_contents->GetBrowserContext())) return;
  client->CreateExtensionWebContentsObserver(web_contents);
  tabs_bridge::AttachTab(web_contents, replaces);
}

void OnWindowUpdated(VelocityWindow* window) {
  if (!extensions::ExtensionsBrowserClient::Get() ||
      Disabled(window->browser_context())) {
    return;
  }
  tabs_bridge::OnWindowUpdated(window);
  ExtensionsToolbar::OnWindowUpdated(window);
}

void OnWindowClosed(VelocityWindow* window) {
  ExtensionsToolbar::OnWindowClosed(window);  // private windows too
  if (!extensions::ExtensionsBrowserClient::Get() ||
      Disabled(window->browser_context())) {
    return;
  }
  tabs_bridge::OnWindowClosed(window);
}

std::unique_ptr<views::View> CreateToolbarItems(VelocityWindow* window) {
  return ExtensionsToolbar::Create(window);
}

bool IsExtensionURL(const GURL& url) {
  return url.SchemeIs(extensions::kExtensionScheme);
}

void SiteInstanceGotProcessAndSite(content::SiteInstance* site_instance) {
  content::BrowserContext* context =
      site_instance->GetProcess()->GetBrowserContext();
  if (Disabled(context)) return;
  const auto& principal = site_instance->GetSecurityPrincipal();
  const extensions::Extension* extension =
      EnabledExtensionFor(context, principal);
  // Sandboxed extension pages (manifest "sandbox") and guests get no
  // extension APIs.
  if (!extension || principal.IsSandboxed() || principal.IsGuest()) return;
  extensions::ProcessMap::Get(context)->Insert(
      extension->id(), site_instance->GetProcess()->GetID());
}

void AppendRendererSwitches(base::CommandLine* command_line,
                            content::RenderProcessHost* host) {
  content::BrowserContext* context = host->GetBrowserContext();
  if (Disabled(context)) return;
  if (extensions::ProcessMap::Get(context)->GetEnabledExtensionByProcessID(
          host->GetID())) {
    command_line->AppendSwitch(extensions::switches::kExtensionProcess);
  }
}

mojo::PendingRemote<network::mojom::URLLoaderFactory>
CreateNavigationLoaderFactory(const std::string& scheme,
                              content::FrameTreeNodeId frame_tree_node_id) {
  if (scheme != extensions::kExtensionScheme) return {};
  content::WebContents* web_contents =
      content::WebContents::FromFrameTreeNodeId(frame_tree_node_id);
  if (!web_contents) return {};
  content::BrowserContext* context = web_contents->GetBrowserContext();
  if (Disabled(context)) return {};
  return extensions::CreateExtensionNavigationURLLoaderFactory(
      context, /*is_web_view_request=*/false);
}

void RegisterWorkerMainResourceFactories(
    content::BrowserContext* browser_context,
    const std::optional<url::Origin>& request_initiator,
    content::ContentBrowserClient::NonNetworkURLLoaderFactoryMap* factories) {
  if (Disabled(browser_context)) return;
  factories->emplace(extensions::kExtensionScheme,
                     extensions::CreateExtensionWorkerMainResourceURLLoaderFactory(
                         browser_context, request_initiator));
}

void RegisterServiceWorkerUpdateFactories(
    content::BrowserContext* browser_context,
    content::ContentBrowserClient::NonNetworkURLLoaderFactoryMap* factories) {
  if (Disabled(browser_context)) return;
  factories->emplace(
      extensions::kExtensionScheme,
      extensions::CreateExtensionServiceWorkerScriptURLLoaderFactory(
          browser_context));
}

void RegisterSubresourceFactories(
    int render_process_id,
    int render_frame_id,
    content::ContentBrowserClient::NonNetworkURLLoaderFactoryMap* factories) {
  content::RenderProcessHost* host =
      content::RenderProcessHost::FromID(render_process_id);
  if (!host || Disabled(host->GetBrowserContext())) return;
  // The factory itself enforces web_accessible_resources for pages.
  factories->emplace(
      extensions::kExtensionScheme,
      extensions::CreateExtensionURLLoaderFactory(
          content::ChildProcessId::FromUnsafeValue(render_process_id),
          render_frame_id));
}

void ExposeInterfacesToRenderer(
    blink::AssociatedInterfaceRegistry* associated_registry,
    content::RenderProcessHost* host) {
  associated_registry->AddInterface<extensions::mojom::RendererHost>(
      base::BindRepeating(&extensions::RendererStartupHelper::BindForRenderer,
                          host->GetID()));
  associated_registry->AddInterface<extensions::mojom::WebRequestHost>(
      base::BindRepeating(&extensions::WebRequestEventRouter::BindForRenderer,
                          host->GetID()));
}

void RegisterServiceWorkerAssociatedBinders(
    const content::ServiceWorkerVersionBaseInfo& info,
    blink::AssociatedInterfaceRegistry& associated_registry) {
  associated_registry.AddInterface<extensions::mojom::RendererHost>(
      base::BindRepeating(&extensions::RendererStartupHelper::BindForRenderer,
                          info.process_id));
  associated_registry.AddInterface<extensions::mojom::ServiceWorkerHost>(
      base::BindRepeating(&extensions::ServiceWorkerHost::BindReceiver,
                          info.process_id));
  associated_registry.AddInterface<extensions::mojom::WebRequestHost>(
      base::BindRepeating(&extensions::WebRequestEventRouter::BindForRenderer,
                          info.process_id));
  associated_registry.AddInterface<extensions::mojom::EventRouter>(
      base::BindRepeating(&extensions::EventRouter::BindForRenderer,
                          info.process_id));
}

void RegisterFrameAssociatedBinders(
    content::RenderFrameHost& frame_host,
    blink::AssociatedInterfaceRegistry& associated_registry) {
  content::ChildProcessId process_id = frame_host.GetProcess()->GetID();
  associated_registry.AddInterface<extensions::mojom::RendererHost>(
      base::BindRepeating(&extensions::RendererStartupHelper::BindForRenderer,
                          process_id));
  associated_registry.AddInterface<extensions::mojom::EventRouter>(
      base::BindRepeating(&extensions::EventRouter::BindForRenderer,
                          process_id));
  associated_registry.AddInterface<extensions::mojom::LocalFrameHost>(
      base::BindRepeating(
          [](content::RenderFrameHost* rfh,
             mojo::PendingAssociatedReceiver<extensions::mojom::LocalFrameHost>
                 receiver) {
            extensions::ExtensionWebContentsObserver::BindLocalFrameHost(
                std::move(receiver), rfh);
          },
          &frame_host));
}

void RegisterFrameBinders(
    content::RenderFrameHost* render_frame_host,
    mojo::BinderMapWithContext<content::RenderFrameHost*>* map) {
  content::BrowserContext* context =
      render_frame_host->GetProcess()->GetBrowserContext();
  if (Disabled(context)) return;
  const extensions::Extension* extension = EnabledExtensionFor(
      context, render_frame_host->GetSiteInstance()->GetSecurityPrincipal());
  if (!extension) return;
  extensions::ExtensionsBrowserClient::Get()
      ->RegisterBrowserInterfaceBindersForFrame(map, render_frame_host,
                                                extension);
}

void OverrideURLLoaderFactoryParams(
    content::BrowserContext* browser_context,
    const url::Origin& origin,
    bool is_for_isolated_world,
    bool is_for_service_worker,
    network::mojom::URLLoaderFactoryParams* factory_params) {
  if (Disabled(browser_context)) return;
  extensions::URLLoaderFactoryManager::OverrideURLLoaderFactoryParams(
      browser_context, origin, is_for_isolated_world, is_for_service_worker,
      factory_params);
}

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
    scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner) {
  if (Disabled(browser_context)) return false;
  auto* web_request_api = extensions::BrowserContextKeyedAPIFactory<
      extensions::WebRequestAPI>::Get(browser_context);
  if (!web_request_api) return false;
  return web_request_api->MaybeProxyURLLoaderFactory(
      browser_context, frame, render_process_id, type, std::move(navigation_id),
      ukm_source_id, factory_builder, header_client,
      std::move(navigation_response_task_runner), request_initiator);
}

bool ShouldUseProcessPerSite(content::BrowserContext* browser_context,
                             const content::SecurityPrincipal& principal) {
  if (Disabled(browser_context)) return false;
  return EnabledExtensionFor(browser_context, principal) != nullptr;
}

}  // namespace velocity::extension_hooks
