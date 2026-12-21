#include "velocity/extensions/browser/api/tabs_windows_api.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/strings/pattern.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/url_pattern.h"
#include "extensions/common/url_pattern_set.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "url/url_constants.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/extensions/api/tabs.h"
#include "velocity/extensions/api/windows.h"
#include "velocity/extensions/browser/tabs_bridge.h"

namespace velocity {

namespace {

namespace tabs = extensions::api::tabs;
namespace windows = extensions::api::windows;
using tabs_bridge::kNone;

constexpr char kNoTab[] = "No tab with id: *.";
constexpr char kNoWindow[] = "No window with id: *.";
constexpr char kNoCurrentWindow[] = "No current window";

std::string WithId(const char* pattern, int id) {
  std::string out = pattern;
  out.replace(out.find('*'), 1, base::NumberToString(id));
  return out;
}

// The window the caller is in (a tab or a popup over a window), else the
// last focused one.
VelocityWindow* CurrentWindow(ExtensionFunction* f) {
  if (content::WebContents* sender = f->GetSenderWebContents()) {
    if (VelocityWindow* w = tabs_bridge::WindowOf(sender)) return w;
  }
  return tabs_bridge::LastFocusedWindow(f->browser_context());
}

// A tab by id, or the active tab of the current window when `tab_id` is
// unset.
content::WebContents* TabOrActive(ExtensionFunction* f,
                                  std::optional<int> tab_id,
                                  VelocityWindow** window,
                                  int* index,
                                  std::string* error) {
  if (tab_id) {
    content::WebContents* tab =
        tabs_bridge::FindTab(f->browser_context(), *tab_id, window, index);
    if (!tab) *error = WithId(kNoTab, *tab_id);
    return tab;
  }
  VelocityWindow* w = CurrentWindow(f);
  if (!w || !w->tab_at(w->active_tab_index())) {
    *error = kNoCurrentWindow;
    return nullptr;
  }
  *window = w;
  *index = static_cast<int>(w->active_tab_index());
  return w->tab_at(w->active_tab_index());
}

bool MatchesUrl(const std::vector<std::string>& patterns, const GURL& url) {
  extensions::URLPatternSet set;
  for (const std::string& p : patterns) {
    URLPattern pattern(URLPattern::SCHEME_ALL);
    if (pattern.Parse(p) == URLPattern::ParseResult::kSuccess)
      set.AddPattern(pattern);
  }
  return set.MatchesURL(url);
}

VelocityWindow* WindowFor(ExtensionFunction* f, int window_id) {
  if (window_id == windows::WINDOW_ID_CURRENT) return CurrentWindow(f);
  return tabs_bridge::FindWindow(f->browser_context(), window_id);
}

}  // namespace

GURL ExtensionNavigationTarget(const extensions::Extension* extension,
                               const std::string& url,
                               std::string* error) {
  GURL target = extension ? extension->ResolveExtensionURL(url) : GURL();
  if (!target.is_valid() || target.SchemeIs(extensions::kExtensionScheme)) {
    // Relative paths resolve inside the extension; absolute URLs stay.
    GURL absolute(url);
    if (absolute.is_valid()) target = absolute;
  }
  if (!target.is_valid()) {
    *error = "Invalid url: \"" + url + "\".";
    return GURL();
  }
  const bool own_page = target.SchemeIs(extensions::kExtensionScheme) &&
                        extension && target.host() == extension->id();
  if (target.SchemeIsHTTPOrHTTPS() || own_page ||
      target == GURL(url::kAboutBlankURL)) {
    return target;
  }
  *error = "Extensions can't open \"" + url +
           "\" (only web pages and the extension's own pages).";
  return GURL();
}

// tabs --------------------------------------------------------------------

ExtensionFunction::ResponseAction TabsGetFunction::Run() {
  auto params = tabs::Get::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  content::WebContents* tab =
      tabs_bridge::FindTab(browser_context(), params->tab_id);
  if (!tab) return RespondNow(Error(WithId(kNoTab, params->tab_id)));
  return RespondNow(ArgumentList(
      tabs::Get::Results::Create(tabs_bridge::MakeTab(tab, extension()))));
}

ExtensionFunction::ResponseAction TabsGetCurrentFunction::Run() {
  content::WebContents* sender = GetSenderWebContents();
  if (!sender || tabs_bridge::TabIdOf(sender) == kNone ||
      !tabs_bridge::WindowOf(sender)) {
    return RespondNow(NoArguments());  // not called from a tab
  }
  return RespondNow(ArgumentList(tabs::GetCurrent::Results::Create(
      tabs_bridge::MakeTab(sender, extension()))));
}

ExtensionFunction::ResponseAction TabsQueryFunction::Run() {
  auto params = tabs::Query::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  const tabs::Query::Params::QueryInfo& q = params->query_info;
  std::vector<std::string> url_patterns;
  if (q.url) {
    if (q.url->as_string) url_patterns.push_back(*q.url->as_string);
    if (q.url->as_strings) url_patterns = *q.url->as_strings;
  }
  VelocityWindow* current = nullptr;
  if (q.current_window.value_or(false) ||
      q.window_id == windows::WINDOW_ID_CURRENT) {
    current = CurrentWindow(this);
  }
  VelocityWindow* focused = q.last_focused_window.value_or(false)
                                ? tabs_bridge::LastFocusedWindow(browser_context())
                                : nullptr;
  std::vector<tabs::Tab> result;
  for (VelocityWindow* w : tabs_bridge::WindowsFor(browser_context())) {
    if (q.current_window && *q.current_window != (w == current)) continue;
    if (q.last_focused_window && *q.last_focused_window != (w == focused))
      continue;
    if (q.window_id && *q.window_id != windows::WINDOW_ID_CURRENT &&
        *q.window_id != tabs_bridge::WindowIdOf(w)) {
      continue;
    }
    if (q.window_id == windows::WINDOW_ID_CURRENT && w != current) continue;
    if (q.window_type != tabs::WindowType::kNone &&
        q.window_type != tabs::WindowType::kNormal) {
      continue;
    }
    for (size_t i = 0; i < w->tab_count(); ++i) {
      content::WebContents* tab = w->tab_at(i);
      if (tabs_bridge::TabIdOf(tab) == kNone) continue;
      if (q.index && *q.index != static_cast<int>(i)) continue;
      const bool active = i == w->active_tab_index();
      if (q.active && *q.active != active) continue;
      if (q.highlighted && *q.highlighted != active) continue;
      if (q.pinned && *q.pinned) continue;
      if (q.audible && *q.audible != tab->IsCurrentlyAudible()) continue;
      if (q.muted && *q.muted != tab->IsAudioMuted()) continue;
      if (q.discarded && *q.discarded) continue;
      if (q.frozen && *q.frozen) continue;
      if (q.status != tabs::TabStatus::kNone &&
          q.status != (tab->IsLoading() ? tabs::TabStatus::kLoading
                                        : tabs::TabStatus::kComplete)) {
        continue;
      }
      // URL and title filters only match what the extension may see.
      if (!url_patterns.empty() || q.title) {
        if (!tabs_bridge::CanSeeUrl(extension(), tab)) continue;
        if (!url_patterns.empty() &&
            !MatchesUrl(url_patterns, tab->GetLastCommittedURL())) {
          continue;
        }
        if (q.title && !base::MatchPattern(base::UTF16ToUTF8(tab->GetTitle()),
                                           *q.title)) {
          continue;
        }
      }
      result.push_back(tabs_bridge::MakeTab(tab, extension()));
    }
  }
  return RespondNow(ArgumentList(tabs::Query::Results::Create(result)));
}

ExtensionFunction::ResponseAction TabsCreateFunction::Run() {
  auto params = tabs::Create::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  const auto& p = params->create_properties;
  VelocityWindow* window =
      p.window_id ? WindowFor(this, *p.window_id) : CurrentWindow(this);
  if (!window) {
    return RespondNow(Error(p.window_id ? WithId(kNoWindow, *p.window_id)
                                        : kNoCurrentWindow));
  }
  GURL url = GURL(url::kAboutBlankURL);
  if (p.url) {
    std::string error;
    url = ExtensionNavigationTarget(extension(), *p.url, &error);
    if (!url.is_valid()) return RespondNow(Error(error));
  }
  const bool active = p.active.value_or(p.selected.value_or(true));
  const size_t index = p.index && *p.index >= 0
                           ? static_cast<size_t>(*p.index)
                           : window->tab_count();
  content::WebContents* tab = window->OpenTabForExtension(url, index, active);
  if (!tab) return RespondNow(Error("Couldn't open the tab."));
  return RespondNow(ArgumentList(
      tabs::Create::Results::Create(tabs_bridge::MakeTab(tab, extension()))));
}

ExtensionFunction::ResponseAction TabsUpdateFunction::Run() {
  auto params = tabs::Update::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  const auto& p = params->update_properties;
  VelocityWindow* window = nullptr;
  int index = -1;
  std::string error;
  content::WebContents* tab =
      TabOrActive(this, params->tab_id, &window, &index, &error);
  if (!tab) return RespondNow(Error(error));
  if (p.url) {
    GURL url = ExtensionNavigationTarget(extension(), *p.url, &error);
    if (!url.is_valid()) return RespondNow(Error(error));
    tab->GetController().LoadURL(url, content::Referrer(),
                                 ui::PAGE_TRANSITION_LINK, std::string());
  }
  if (p.muted) tab->SetAudioMuted(*p.muted);
  if (p.active.value_or(false) || p.highlighted.value_or(false) ||
      p.selected.value_or(false)) {
    window->SelectTab(static_cast<size_t>(index));
  }
  return RespondNow(ArgumentList(
      tabs::Update::Results::Create(tabs_bridge::MakeTab(tab, extension()))));
}

ExtensionFunction::ResponseAction TabsRemoveFunction::Run() {
  auto params = tabs::Remove::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  std::vector<int> ids;
  if (params->tab_ids.as_integer) ids.push_back(*params->tab_ids.as_integer);
  if (params->tab_ids.as_integers) ids = *params->tab_ids.as_integers;
  for (int id : ids) {  // check all first: remove none if one is unknown
    if (!tabs_bridge::FindTab(browser_context(), id))
      return RespondNow(Error(WithId(kNoTab, id)));
  }
  for (int id : ids) {
    VelocityWindow* window = nullptr;
    int index = -1;
    if (tabs_bridge::FindTab(browser_context(), id, &window, &index))
      window->CloseTab(static_cast<size_t>(index));
  }
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction TabsReloadFunction::Run() {
  auto params = tabs::Reload::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = nullptr;
  int index = -1;
  std::string error;
  content::WebContents* tab =
      TabOrActive(this, params->tab_id, &window, &index, &error);
  if (!tab) return RespondNow(Error(error));
  const bool bypass = params->reload_properties &&
                      params->reload_properties->bypass_cache.value_or(false);
  tab->GetController().Reload(bypass ? content::ReloadType::BYPASSING_CACHE
                                     : content::ReloadType::NORMAL,
                              /*check_for_repost=*/true);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction TabsGoBackFunction::Run() {
  auto params = tabs::GoBack::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = nullptr;
  int index = -1;
  std::string error;
  content::WebContents* tab =
      TabOrActive(this, params->tab_id, &window, &index, &error);
  if (!tab) return RespondNow(Error(error));
  if (!tab->GetController().CanGoBack())
    return RespondNow(Error("Cannot find a next page in history."));
  tab->GetController().GoBack();
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction TabsGoForwardFunction::Run() {
  auto params = tabs::GoForward::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = nullptr;
  int index = -1;
  std::string error;
  content::WebContents* tab =
      TabOrActive(this, params->tab_id, &window, &index, &error);
  if (!tab) return RespondNow(Error(error));
  if (!tab->GetController().CanGoForward())
    return RespondNow(Error("Cannot find a next page in history."));
  tab->GetController().GoForward();
  return RespondNow(NoArguments());
}

// windows -----------------------------------------------------------------

namespace {

bool Populate(const std::optional<windows::QueryOptions>& options) {
  return options && options->populate.value_or(false);
}

}  // namespace

ExtensionFunction::ResponseAction WindowsGetFunction::Run() {
  auto params = windows::Get::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = WindowFor(this, params->window_id);
  if (!window) return RespondNow(Error(WithId(kNoWindow, params->window_id)));
  return RespondNow(ArgumentList(windows::Get::Results::Create(
      tabs_bridge::MakeWindow(window, extension(),
                              Populate(params->query_options)))));
}

ExtensionFunction::ResponseAction WindowsGetCurrentFunction::Run() {
  auto params = windows::GetCurrent::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = CurrentWindow(this);
  if (!window) return RespondNow(Error(kNoCurrentWindow));
  return RespondNow(ArgumentList(windows::GetCurrent::Results::Create(
      tabs_bridge::MakeWindow(window, extension(),
                              Populate(params->query_options)))));
}

ExtensionFunction::ResponseAction WindowsGetLastFocusedFunction::Run() {
  auto params = windows::GetLastFocused::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = tabs_bridge::LastFocusedWindow(browser_context());
  if (!window) return RespondNow(Error(kNoCurrentWindow));
  return RespondNow(ArgumentList(windows::GetLastFocused::Results::Create(
      tabs_bridge::MakeWindow(window, extension(),
                              Populate(params->query_options)))));
}

ExtensionFunction::ResponseAction WindowsGetAllFunction::Run() {
  auto params = windows::GetAll::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  std::vector<windows::Window> result;
  for (VelocityWindow* w : tabs_bridge::WindowsFor(browser_context())) {
    result.push_back(tabs_bridge::MakeWindow(w, extension(),
                                             Populate(params->query_options)));
  }
  return RespondNow(ArgumentList(windows::GetAll::Results::Create(result)));
}

ExtensionFunction::ResponseAction WindowsCreateFunction::Run() {
  auto params = windows::Create::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  std::vector<GURL> urls;
  if (params->create_data) {
    const auto& d = *params->create_data;
    if (d.incognito.value_or(false)) {
      return RespondNow(
          Error("Extensions can't open private windows in VELOCITY."));
    }
    std::vector<std::string> raw;
    if (d.url && d.url->as_string) raw.push_back(*d.url->as_string);
    if (d.url && d.url->as_strings) raw = *d.url->as_strings;
    for (const std::string& u : raw) {
      std::string error;
      GURL url = ExtensionNavigationTarget(extension(), u, &error);
      if (!url.is_valid()) return RespondNow(Error(error));
      urls.push_back(url);
    }
  }
  // The extension's profile (never a private one: extensions don't run
  // there).
  VelocityWindow* window = VelocityWindow::Create(
      browser_context(), urls.empty() ? GURL(url::kAboutBlankURL) : urls[0]);
  for (size_t i = 1; i < urls.size(); ++i)
    window->OpenTabForExtension(urls[i], window->tab_count(), false);
  if (params->create_data && params->create_data->focused.value_or(true) &&
      window->widget()) {
    window->widget()->Activate();
  }
  return RespondNow(ArgumentList(windows::Create::Results::Create(
      tabs_bridge::MakeWindow(window, extension(), /*populate=*/true))));
}

ExtensionFunction::ResponseAction WindowsUpdateFunction::Run() {
  auto params = windows::Update::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = WindowFor(this, params->window_id);
  if (!window || !window->widget())
    return RespondNow(Error(WithId(kNoWindow, params->window_id)));
  views::Widget* widget = window->widget();
  const auto& u = params->update_info;
  switch (u.state) {
    case windows::WindowState::kMinimized:
      widget->Minimize();
      break;
    case windows::WindowState::kMaximized:
      widget->Maximize();
      break;
    case windows::WindowState::kFullscreen:
    case windows::WindowState::kLockedFullscreen:
      widget->SetFullscreen(true);
      break;
    case windows::WindowState::kNormal:
      if (widget->IsFullscreen()) widget->SetFullscreen(false);
      widget->Restore();
      break;
    default:
      break;
  }
  if (u.width || u.height || u.left || u.top) {
    gfx::Rect bounds = widget->GetWindowBoundsInScreen();
    if (u.left) bounds.set_x(*u.left);
    if (u.top) bounds.set_y(*u.top);
    if (u.width) bounds.set_width(std::max(*u.width, 200));
    if (u.height) bounds.set_height(std::max(*u.height, 150));
    widget->SetBounds(bounds);
  }
  if (u.focused.value_or(false)) widget->Activate();
  return RespondNow(ArgumentList(windows::Update::Results::Create(
      tabs_bridge::MakeWindow(window, extension(), false))));
}

ExtensionFunction::ResponseAction WindowsRemoveFunction::Run() {
  auto params = windows::Remove::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  VelocityWindow* window = WindowFor(this, params->window_id);
  if (!window || !window->widget())
    return RespondNow(Error(WithId(kNoWindow, params->window_id)));
  window->widget()->Close();
  return RespondNow(NoArguments());
}

}  // namespace velocity
