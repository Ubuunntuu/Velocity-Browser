#include "velocity/extensions/browser/api/web_navigation_api.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/fixed_flat_set.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/url_constants.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_api_frame_id_map.h"
#include "extensions/browser/extension_event_histogram_value.h"
#include "extensions/common/api/extension_types.h"
#include "extensions/common/mojom/event_dispatcher.mojom.h"
#include "net/base/net_errors.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/url_constants.h"
#include "velocity/extensions/api/web_navigation.h"
#include "velocity/extensions/browser/tabs_bridge.h"

namespace velocity {

namespace wn = extensions::api::web_navigation;
using extensions::ExtensionApiFrameIdMap;
namespace events = extensions::events;

namespace {

double Now() {
  return base::Time::Now().InMillisecondsFSinceUnixEpoch();
}

// Pages extensions hear about (Chrome's list; VELOCITY's own pages report
// as chrome://, as in Chrome).
bool IsValidUrl(const GURL& url) {
  static constexpr auto kSchemes = base::MakeFixedFlatSet<std::string_view>({
      content::kChromeUIScheme, url::kHttpScheme, url::kHttpsScheme,
      url::kFileScheme, url::kFtpScheme, url::kJavaScriptScheme,
      url::kDataScheme, url::kFileSystemScheme});
  return kSchemes.contains(url.scheme()) || url.IsAboutBlank() ||
         url.IsAboutSrcdoc();
}

// Per document: what the frame is loading (Chrome's FrameNavigationState).
class FrameState : public content::DocumentUserData<FrameState> {
 public:
  ~FrameState() override = default;

  bool CanSendEvents() const { return !error_ && IsValidUrl(url_); }
  void Start(const GURL& url, bool same_document, bool from_bfcache,
             bool error_page) {
    error_ = error_page;
    url_ = url;
    if (!same_document && !from_bfcache) {
      loading_ = true;
      parsing_ = true;
    }
  }
  const GURL& url() const { return url_; }
  bool error() const { return error_; }
  void set_error() { error_ = true; }
  bool load_completed() const { return !loading_; }
  void set_load_completed() { loading_ = false; }
  bool parsing_finished() const { return !parsing_; }
  void set_parsing_finished() { parsing_ = false; }

 private:
  explicit FrameState(content::RenderFrameHost* host)
      : content::DocumentUserData<FrameState>(host) {}
  friend class content::DocumentUserData<FrameState>;
  DOCUMENT_USER_DATA_KEY_DECL();

  GURL url_;
  bool error_ = false;
  bool loading_ = false;
  bool parsing_ = false;
};

DOCUMENT_USER_DATA_KEY_IMPL(FrameState);

bool HasListeners(content::BrowserContext* context, const char* name) {
  auto* router = extensions::EventRouter::Get(context);
  return router && router->HasEventListener(name);
}

std::unique_ptr<extensions::Event> MakeEvent(events::HistogramValue histogram,
                                             const char* name,
                                             base::ListValue args,
                                             content::BrowserContext* context,
                                             const GURL& url) {
  auto event = std::make_unique<extensions::Event>(
      histogram, name,
      base::MakeRefCounted<extensions::EventArgs>(std::move(args)), context);
  auto info = extensions::mojom::EventFilteringInfo::New();
  info->url = url;
  event->filter_info = std::move(info);
  return event;
}

void Broadcast(content::BrowserContext* context,
               std::unique_ptr<extensions::Event> event) {
  if (auto* router = extensions::EventRouter::Get(context))
    router->BroadcastEvent(std::move(event));
}

std::optional<std::string> ParentDocumentId(content::RenderFrameHost* host) {
  if (content::RenderFrameHost* parent = host->GetParentOrOuterDocument())
    return ExtensionApiFrameIdMap::GetDocumentId(parent).ToString();
  return std::nullopt;
}

// The details every frame event shares (onDOMContentLoaded's type; the
// others have the same fields).
template <typename Details>
Details FrameDetails(content::WebContents* contents,
                     content::RenderFrameHost* host,
                     const GURL& url) {
  Details d;
  d.tab_id = tabs_bridge::TabIdOf(contents);
  d.url = url.spec();
  d.process_id = host->GetProcess()->GetDeprecatedID();
  d.frame_id = ExtensionApiFrameIdMap::GetFrameId(host);
  d.parent_frame_id = ExtensionApiFrameIdMap::GetParentFrameId(host);
  d.document_id = ExtensionApiFrameIdMap::GetDocumentId(host).ToString();
  d.parent_document_id = ParentDocumentId(host);
  d.frame_type = ExtensionApiFrameIdMap::GetFrameType(host);
  d.document_lifecycle = ExtensionApiFrameIdMap::GetDocumentLifecycle(host);
  d.time_stamp = Now();
  return d;
}

// A page opened a new tab: sent once that tab is attached.
struct PendingTarget {
  // Checked on use: a contents that never became a tab may be gone, and a
  // new one may have its address.
  base::WeakPtr<content::WebContents> target;
  int source_tab_id;
  int source_process_id;
  int source_frame_id;
  GURL url;
};
std::map<const content::WebContents*, PendingTarget>& PendingTargets() {
  static base::NoDestructor<std::map<const content::WebContents*, PendingTarget>>
      pending;
  return *pending;
}

class TabObserver : public content::WebContentsObserver,
                    public content::WebContentsUserData<TabObserver> {
 public:
  ~TabObserver() override { PendingTargets().erase(web_contents()); }

  // The tab got its id: what was held back can go out.
  void Attached() {
    content::WebContents* contents = web_contents();
    auto it = PendingTargets().find(contents);
    if (it != PendingTargets().end() && it->second.target.get() != contents) {
      PendingTargets().erase(it);
      it = PendingTargets().end();
    }
    if (it != PendingTargets().end()) {
      PendingTarget t = std::move(it->second);
      PendingTargets().erase(it);
      if (HasListeners(context(), wn::OnCreatedNavigationTarget::kEventName)) {
        wn::OnCreatedNavigationTarget::Details d;
        d.source_tab_id = t.source_tab_id;
        d.source_process_id = t.source_process_id;
        d.source_frame_id = t.source_frame_id;
        d.url = t.url.possibly_invalid_spec();
        d.tab_id = tabs_bridge::TabIdOf(contents);
        d.time_stamp = Now();
        Broadcast(context(),
                  MakeEvent(events::WEB_NAVIGATION_ON_CREATED_NAVIGATION_TARGET,
                            wn::OnCreatedNavigationTarget::kEventName,
                            wn::OnCreatedNavigationTarget::Create(d), context(),
                            t.url));
      }
    }
    SendPendingBeforeNavigate();
  }

 private:
  friend class content::WebContentsUserData<TabObserver>;
  explicit TabObserver(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<TabObserver>(*contents) {}

  content::BrowserContext* context() {
    return web_contents()->GetBrowserContext();
  }
  bool IsTab() {
    return tabs_bridge::TabIdOf(web_contents()) != tabs_bridge::kNone;
  }
  void SendPendingBeforeNavigate() {
    if (pending_before_navigate_ && IsTab())
      Broadcast(context(), std::move(pending_before_navigate_));
  }

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* nav) override {
    if (nav->IsSameDocument() || !IsValidUrl(nav->GetURL())) return;
    if (!HasListeners(context(), wn::OnBeforeNavigate::kEventName)) return;
    wn::OnBeforeNavigate::Details d;
    d.tab_id = tabs_bridge::TabIdOf(web_contents());
    d.url = nav->GetURL().spec();
    d.process_id = -1;
    d.frame_id = ExtensionApiFrameIdMap::GetFrameId(nav);
    d.parent_frame_id = ExtensionApiFrameIdMap::GetParentFrameId(nav);
    if (content::RenderFrameHost* parent = nav->GetParentFrameOrOuterDocument())
      d.parent_document_id = ExtensionApiFrameIdMap::GetDocumentId(parent).ToString();
    d.frame_type = ExtensionApiFrameIdMap::GetFrameType(nav);
    d.document_lifecycle = ExtensionApiFrameIdMap::GetDocumentLifecycle(nav);
    d.time_stamp = Now();
    pending_before_navigate_ =
        MakeEvent(events::WEB_NAVIGATION_ON_BEFORE_NAVIGATE,
                  wn::OnBeforeNavigate::kEventName,
                  wn::OnBeforeNavigate::Create(d), context(), nav->GetURL());
    SendPendingBeforeNavigate();  // else when the tab is attached
  }

  void DidFinishNavigation(content::NavigationHandle* nav) override {
    SendPendingBeforeNavigate();
    if (nav->HasCommitted() && !nav->IsErrorPage()) {
      Commit(nav);
      return;
    }
    if (nav->HasCommitted()) {
      FrameState::GetOrCreateForCurrentDocument(nav->GetRenderFrameHost())
          ->Start(nav->GetURL(), nav->IsSameDocument(), false,
                  /*error_page=*/true);
    }
    if (!IsValidUrl(nav->GetURL()) ||
        !HasListeners(context(), wn::OnErrorOccurred::kEventName)) {
      return;
    }
    wn::OnErrorOccurred::Details d;
    d.tab_id = tabs_bridge::TabIdOf(web_contents());
    d.url = nav->GetURL().spec();
    d.process_id = -1;
    d.frame_id = ExtensionApiFrameIdMap::GetFrameId(nav);
    d.parent_frame_id = ExtensionApiFrameIdMap::GetParentFrameId(nav);
    d.error = net::ErrorToString(nav->GetNetErrorCode() != net::OK
                                     ? nav->GetNetErrorCode()
                                     : net::ERR_ABORTED);
    d.document_id = ExtensionApiFrameIdMap::GetDocumentId(nav).ToString();
    if (content::RenderFrameHost* parent = nav->GetParentFrameOrOuterDocument())
      d.parent_document_id = ExtensionApiFrameIdMap::GetDocumentId(parent).ToString();
    d.frame_type = ExtensionApiFrameIdMap::GetFrameType(nav);
    d.document_lifecycle = ExtensionApiFrameIdMap::GetDocumentLifecycle(nav);
    d.time_stamp = Now();
    if (IsTab()) {
      Broadcast(context(),
                MakeEvent(events::WEB_NAVIGATION_ON_ERROR_OCCURRED,
                          wn::OnErrorOccurred::kEventName,
                          wn::OnErrorOccurred::Create(d), context(),
                          nav->GetURL()));
    }
  }

  void Commit(content::NavigationHandle* nav) {
    content::RenderFrameHost* host = nav->GetRenderFrameHost();
    FrameState* state = FrameState::GetOrCreateForCurrentDocument(host);
    const GURL& old_url = state->url();
    const bool fragment = nav->IsSameDocument() && old_url != nav->GetURL() &&
                          old_url.EqualsIgnoringRef(nav->GetURL());
    state->Start(nav->GetURL(), nav->IsSameDocument(),
                 nav->IsServedFromBackForwardCache(), /*error_page=*/false);
    if (!state->CanSendEvents() || !IsTab()) return;

    const char* name = fragment ? wn::OnReferenceFragmentUpdated::kEventName
                       : nav->IsSameDocument()
                           ? wn::OnHistoryStateUpdated::kEventName
                           : wn::OnCommitted::kEventName;
    const events::HistogramValue histogram =
        fragment ? events::WEB_NAVIGATION_ON_REFERENCE_FRAGMENT_UPDATED
        : nav->IsSameDocument() ? events::WEB_NAVIGATION_ON_HISTORY_STATE_UPDATED
                                : events::WEB_NAVIGATION_ON_COMMITTED;
    if (HasListeners(context(), name)) {
      // The three events share onCommitted's details.
      auto d = FrameDetails<wn::OnCommitted::Details>(web_contents(), host,
                                                      nav->GetURL());
      ui::PageTransition t = nav->GetPageTransition();
      if (nav->WasServerRedirect()) {
        t = ui::PageTransitionFromInt(t | ui::PAGE_TRANSITION_SERVER_REDIRECT);
      }
      d.transition_type = wn::ParseTransitionType(
          ui::PageTransitionCoreTypeIs(t, ui::PAGE_TRANSITION_AUTO_TOPLEVEL)
              ? "start_page"
              : ui::PageTransitionGetCoreTransitionString(t));
      if (t & ui::PAGE_TRANSITION_CLIENT_REDIRECT)
        d.transition_qualifiers.push_back(wn::TransitionQualifier::kClientRedirect);
      if (t & ui::PAGE_TRANSITION_SERVER_REDIRECT)
        d.transition_qualifiers.push_back(wn::TransitionQualifier::kServerRedirect);
      if (t & ui::PAGE_TRANSITION_FORWARD_BACK)
        d.transition_qualifiers.push_back(wn::TransitionQualifier::kForwardBack);
      if (t & ui::PAGE_TRANSITION_FROM_ADDRESS_BAR)
        d.transition_qualifiers.push_back(wn::TransitionQualifier::kFromAddressBar);
      Broadcast(context(),
                MakeEvent(histogram, name, wn::OnCommitted::Create(d), context(),
                          nav->GetURL()));
    }
    if (nav->IsServedFromBackForwardCache()) Completed(host, nav->GetURL());
  }

  void Completed(content::RenderFrameHost* host, const GURL& url) {
    if (!IsTab() || !HasListeners(context(), wn::OnCompleted::kEventName)) return;
    Broadcast(context(),
              MakeEvent(events::WEB_NAVIGATION_ON_COMPLETED,
                        wn::OnCompleted::kEventName,
                        wn::OnCompleted::Create(FrameDetails<wn::OnCompleted::Details>(
                            web_contents(), host, url)),
                        context(), url));
  }

  void ErrorInFrame(content::RenderFrameHost* host, const GURL& url,
                    int error) {
    if (!IsTab() || !HasListeners(context(), wn::OnErrorOccurred::kEventName))
      return;
    wn::OnErrorOccurred::Details d;
    d.tab_id = tabs_bridge::TabIdOf(web_contents());
    d.url = url.spec();
    d.process_id = host->GetProcess()->GetDeprecatedID();
    d.frame_id = ExtensionApiFrameIdMap::GetFrameId(host);
    d.parent_frame_id = ExtensionApiFrameIdMap::GetParentFrameId(host);
    d.error = net::ErrorToString(error);
    d.document_id = ExtensionApiFrameIdMap::GetDocumentId(host).ToString();
    d.parent_document_id = ParentDocumentId(host);
    d.frame_type = ExtensionApiFrameIdMap::GetFrameType(host);
    d.document_lifecycle = ExtensionApiFrameIdMap::GetDocumentLifecycle(host);
    d.time_stamp = Now();
    Broadcast(context(),
              MakeEvent(events::WEB_NAVIGATION_ON_ERROR_OCCURRED,
                        wn::OnErrorOccurred::kEventName,
                        wn::OnErrorOccurred::Create(d), context(), url));
  }

  void DOMContentLoaded(content::RenderFrameHost* host) override {
    FrameState* state = FrameState::GetForCurrentDocument(host);
    if (!state || !state->CanSendEvents()) return;
    state->set_parsing_finished();
    if (IsTab() && HasListeners(context(), wn::OnDOMContentLoaded::kEventName)) {
      Broadcast(context(),
                MakeEvent(events::WEB_NAVIGATION_ON_DOM_CONTENT_LOADED,
                          wn::OnDOMContentLoaded::kEventName,
                          wn::OnDOMContentLoaded::Create(
                              FrameDetails<wn::OnDOMContentLoaded::Details>(
                                  web_contents(), host, state->url())),
                          context(), state->url()));
    }
    if (state->load_completed()) Completed(host, state->url());
  }

  void DidFinishLoad(content::RenderFrameHost* host,
                     const GURL& validated_url) override {
    FrameState* state = FrameState::GetForCurrentDocument(host);
    if (!state) return;
    state->set_load_completed();
    if (!state->CanSendEvents() || state->url() != validated_url ||
        !state->parsing_finished()) {
      return;
    }
    Completed(host, state->url());
  }

  void DidFailLoad(content::RenderFrameHost* host,
                   const GURL& validated_url,
                   int error_code) override {
    FrameState* state = FrameState::GetForCurrentDocument(host);
    if (!state) return;
    if (state->CanSendEvents()) ErrorInFrame(host, state->url(), error_code);
    state->set_error();
  }

  void RenderFrameDeleted(content::RenderFrameHost* host) override {
    FrameState* state = FrameState::GetForCurrentDocument(host);
    if (state && state->CanSendEvents() && !state->load_completed()) {
      ErrorInFrame(host, state->url(), net::ERR_ABORTED);
      state->set_error();
    }
  }

  void RenderFrameHostChanged(content::RenderFrameHost* old_host,
                              content::RenderFrameHost* new_host) override {
    if (!old_host) return;
    old_host->ForEachRenderFrameHost([this](content::RenderFrameHost* host) {
      if (FrameState::GetForCurrentDocument(host)) {
        RenderFrameDeleted(host);
        FrameState::DeleteForCurrentDocument(host);
      }
    });
  }

  void DidOpenRequestedURL(content::WebContents* new_contents,
                           content::RenderFrameHost* source,
                           const GURL& url,
                           const content::Referrer& referrer,
                           WindowOpenDisposition disposition,
                           ui::PageTransition transition,
                           bool started_from_context_menu,
                           bool renderer_initiated) override {
    FrameState* state = FrameState::GetForCurrentDocument(source);
    if (!new_contents || !state || !state->CanSendEvents() || !IsTab()) return;
    switch (disposition) {
      case WindowOpenDisposition::kSingletonTab:
      case WindowOpenDisposition::kNewForegroundTab:
      case WindowOpenDisposition::kNewBackgroundTab:
      case WindowOpenDisposition::kNewPopup:
      case WindowOpenDisposition::kNewWindow:
        break;
      default:
        return;  // same tab, or a private window (never reported)
    }
    std::erase_if(PendingTargets(),
                  [](const auto& entry) { return !entry.second.target; });
    PendingTargets()[new_contents] = {
        new_contents->GetWeakPtr(), tabs_bridge::TabIdOf(web_contents()),
        source->GetProcess()->GetDeprecatedID(),
        ExtensionApiFrameIdMap::GetFrameId(source), url};
    // Already a tab (tabs are attached before they load): send it now.
    if (TabObserver* target = TabObserver::FromWebContents(new_contents);
        target && tabs_bridge::TabIdOf(new_contents) != tabs_bridge::kNone) {
      target->Attached();
    }
  }

  void WebContentsDestroyed() override {
    PendingTargets().erase(web_contents());
  }

  std::unique_ptr<extensions::Event> pending_before_navigate_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(TabObserver);

// The tab with `tab_id` among the caller's regular windows.
content::WebContents* Tab(content::BrowserContext* context, int tab_id) {
  return tabs_bridge::FindTab(context, tab_id);
}

}  // namespace

namespace web_navigation {

void TabAttached(content::WebContents* contents) {
  if (contents->GetBrowserContext()->IsOffTheRecord()) return;
  TabObserver::CreateForWebContents(contents);
  TabObserver::FromWebContents(contents)->Attached();
}

}  // namespace web_navigation

ExtensionFunction::ResponseAction WebNavigationGetFrameFunction::Run() {
  std::optional<wn::GetFrame::Params> params =
      wn::GetFrame::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  content::RenderFrameHost* host = nullptr;
  int tab_id = tabs_bridge::kNone;
  int frame_id = -1;
  if (params->details.document_id) {
    const auto document_id = ExtensionApiFrameIdMap::DocumentIdFromString(
        *params->details.document_id);
    if (!document_id) return RespondNow(Error("Invalid documentId."));
    host = ExtensionApiFrameIdMap::Get()->GetRenderFrameHostByDocumentId(
        document_id);
    if (!host) return RespondNow(WithArguments(base::Value()));
    content::WebContents* contents =
        content::WebContents::FromRenderFrameHost(host);
    tab_id = tabs_bridge::TabIdOf(contents);
    // Only the caller's own (regular) tabs.
    if (tab_id == tabs_bridge::kNone || Tab(browser_context(), tab_id) != contents)
      return RespondNow(WithArguments(base::Value()));
    frame_id = ExtensionApiFrameIdMap::GetFrameId(host);
    if ((params->details.tab_id && *params->details.tab_id != tab_id) ||
        (params->details.frame_id && *params->details.frame_id != frame_id)) {
      return RespondNow(WithArguments(base::Value()));
    }
  } else {
    if (!params->details.tab_id || !params->details.frame_id) {
      return RespondNow(Error(
          "Either documentId or both tabId and frameId must be specified."));
    }
    content::WebContents* contents =
        Tab(browser_context(), *params->details.tab_id);
    if (!contents) return RespondNow(WithArguments(base::Value()));
    host = ExtensionApiFrameIdMap::GetRenderFrameHostById(
        contents, *params->details.frame_id);
  }
  FrameState* state = host ? FrameState::GetForCurrentDocument(host) : nullptr;
  if (!state || !IsValidUrl(state->url()))
    return RespondNow(WithArguments(base::Value()));
  wn::GetFrame::Results::Details d;
  d.url = state->url().spec();
  d.error_occurred = state->error();
  d.parent_frame_id = ExtensionApiFrameIdMap::GetParentFrameId(host);
  d.document_id = ExtensionApiFrameIdMap::GetDocumentId(host).ToString();
  d.parent_document_id = ParentDocumentId(host);
  d.frame_type = ExtensionApiFrameIdMap::GetFrameType(host);
  d.document_lifecycle = ExtensionApiFrameIdMap::GetDocumentLifecycle(host);
  return RespondNow(ArgumentList(wn::GetFrame::Results::Create(d)));
}

ExtensionFunction::ResponseAction WebNavigationGetAllFramesFunction::Run() {
  std::optional<wn::GetAllFrames::Params> params =
      wn::GetAllFrames::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  content::WebContents* contents =
      Tab(browser_context(), params->details.tab_id);
  if (!contents) return RespondNow(WithArguments(base::Value()));
  std::vector<wn::GetAllFrames::Results::DetailsType> frames;
  contents->ForEachRenderFrameHostWithAction(
      [contents, &frames](content::RenderFrameHost* host) {
        using Action = content::RenderFrameHost::FrameIterationAction;
        if (content::WebContents::FromRenderFrameHost(host) != contents)
          return Action::kSkipChildren;
        FrameState* state = FrameState::GetForCurrentDocument(host);
        if (!state || !IsValidUrl(state->url())) return Action::kContinue;
        if (host->IsInLifecycleState(
                content::RenderFrameHost::LifecycleState::kInBackForwardCache)) {
          return Action::kSkipChildren;
        }
        wn::GetAllFrames::Results::DetailsType f;
        f.url = state->url().spec();
        f.frame_id = ExtensionApiFrameIdMap::GetFrameId(host);
        f.parent_frame_id = ExtensionApiFrameIdMap::GetParentFrameId(host);
        f.document_id = ExtensionApiFrameIdMap::GetDocumentId(host).ToString();
        f.parent_document_id = ParentDocumentId(host);
        f.frame_type = ExtensionApiFrameIdMap::GetFrameType(host);
        f.document_lifecycle =
            ExtensionApiFrameIdMap::GetDocumentLifecycle(host);
        f.process_id = host->GetProcess()->GetDeprecatedID();
        f.error_occurred = state->error();
        frames.push_back(std::move(f));
        return Action::kContinue;
      });
  return RespondNow(ArgumentList(wn::GetAllFrames::Results::Create(frames)));
}

}  // namespace velocity
