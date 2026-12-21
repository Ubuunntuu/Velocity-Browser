#include "velocity/extensions/browser/api/context_menus_api.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/supports_user_data.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "extensions/common/mojom/api_permission_id.mojom-shared.h"
#include "extensions/common/permissions/permissions_data.h"
#include "extensions/common/event_args.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/browser/pref_types.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/url_pattern.h"
#include "extensions/common/url_pattern_set.h"
#include "velocity/extensions/api/context_menus.h"
#include "velocity/extensions/browser/tabs_bridge.h"

namespace velocity {

namespace {

namespace menus = extensions::api::context_menus;
using extensions::ExtensionId;

constexpr extensions::PrefMap kMenusPref = {
    "velocity_context_menus", extensions::PrefType::kList,
    extensions::PrefScope::kExtensionSpecific};
constexpr size_t kMaxItemsPerExtension = 1000;
constexpr char kStoreKey[] = "velocity_context_menu_store";

extensions::URLPatternSet Patterns(const std::vector<std::string>& patterns) {
  extensions::URLPatternSet set;
  for (const std::string& p : patterns) {
    URLPattern pattern(URLPattern::SCHEME_ALL);
    if (pattern.Parse(p) == URLPattern::ParseResult::kSuccess)
      set.AddPattern(pattern);
  }
  return set;
}

bool ValidPatterns(const std::vector<std::string>& patterns,
                   std::string* error) {
  for (const std::string& p : patterns) {
    URLPattern pattern(URLPattern::SCHEME_ALL);
    if (pattern.Parse(p) != URLPattern::ParseResult::kSuccess) {
      *error = "Invalid url pattern '" + p + "'";
      return false;
    }
  }
  return true;
}

// Per-profile items, loaded from and saved to each extension's prefs.
class MenuStore : public base::SupportsUserData::Data,
                  public extensions::ExtensionRegistryObserver {
 public:
  static MenuStore* Get(content::BrowserContext* context) {
    context =
        extensions::ExtensionsBrowserClient::Get()->GetOriginalContext(context);
    auto* store = static_cast<MenuStore*>(context->GetUserData(kStoreKey));
    if (!store) {
      auto owned = std::make_unique<MenuStore>(context);
      store = owned.get();
      context->SetUserData(kStoreKey, std::move(owned));
    }
    return store;
  }

  explicit MenuStore(content::BrowserContext* context) : context_(context) {
    observation_.Observe(extensions::ExtensionRegistry::Get(context));
  }

  std::vector<ExtensionMenuItem>& ItemsOf(const ExtensionId& id) {
    auto it = items_.find(id);
    if (it != items_.end()) return it->second;
    std::vector<ExtensionMenuItem>& items = items_[id];
    if (const base::ListValue* saved =
            extensions::ExtensionPrefs::Get(context_)->ReadPrefAsList(
                id, kMenusPref)) {
      for (const auto& v : *saved) {
        if (!v.is_dict()) continue;
        if (auto item = ExtensionMenuItem::FromValue(v.GetDict())) {
          item->extension_id = id;
          items.push_back(std::move(*item));
        }
      }
    }
    return items;
  }

  void Save(const ExtensionId& id) {
    base::ListValue list;
    for (const ExtensionMenuItem& item : ItemsOf(id)) list.Append(item.ToValue());
    extensions::ExtensionPrefs::Get(context_)->SetListPref(id, kMenusPref,
                                                           std::move(list));
  }

  int NextGeneratedId() { return ++generated_; }

  // extensions::ExtensionRegistryObserver: a new version starts without
  // menus (its onInstalled recreates them).
  void OnExtensionWillBeInstalled(content::BrowserContext*,
                                  const extensions::Extension* extension,
                                  bool is_update,
                                  const std::string&) override {
    items_[extension->id()].clear();
    Save(extension->id());
  }
  // The registry (a keyed service) goes before the profile's user data.
  void OnShutdown(extensions::ExtensionRegistry*) override {
    observation_.Reset();
  }
  void OnExtensionUninstalled(content::BrowserContext*,
                              const extensions::Extension* extension,
                              extensions::UninstallReason) override {
    items_.erase(extension->id());
  }

 private:
  raw_ptr<content::BrowserContext> context_;
  std::map<ExtensionId, std::vector<ExtensionMenuItem>> items_;
  int generated_ = 0;
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      observation_{this};
};

std::string IdString(const std::optional<int>& number,
                     const std::optional<std::string>& text) {
  return number ? base::NumberToString(*number) : text.value_or("");
}

ExtensionMenuItem* Find(std::vector<ExtensionMenuItem>& items,
                        const std::string& id) {
  for (auto& item : items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

// Removes `id` and its descendants.
void RemoveTree(std::vector<ExtensionMenuItem>& items, const std::string& id) {
  std::vector<std::string> doomed = {id};
  for (size_t i = 0; i < doomed.size(); ++i) {
    for (const auto& item : items) {
      if (item.parent_id == doomed[i]) doomed.push_back(item.id);
    }
  }
  std::erase_if(items, [&](const ExtensionMenuItem& item) {
    return std::find(doomed.begin(), doomed.end(), item.id) != doomed.end();
  });
}

std::set<std::string> ContextNames(
    const std::optional<std::vector<menus::ContextType>>& contexts) {
  std::set<std::string> out;
  if (contexts) {
    for (auto c : *contexts) out.insert(menus::ToString(c));
  }
  return out;
}

base::Value IdValue(const ExtensionMenuItem& item) {
  int number = 0;
  if (item.generated && base::StringToInt(item.id, &number))
    return base::Value(number);
  return base::Value(item.id);
}

}  // namespace

base::DictValue ExtensionMenuItem::ToValue() const {
  base::DictValue d;
  d.Set("id", id);
  d.Set("generated", generated);
  d.Set("parentId", parent_id);
  d.Set("title", title);
  d.Set("type", type);
  base::ListValue c, docs, targets;
  for (const auto& x : contexts) c.Append(x);
  for (const auto& x : document_url_patterns) docs.Append(x);
  for (const auto& x : target_url_patterns) targets.Append(x);
  d.Set("contexts", std::move(c));
  d.Set("documentUrlPatterns", std::move(docs));
  d.Set("targetUrlPatterns", std::move(targets));
  d.Set("checked", checked);
  d.Set("enabled", enabled);
  d.Set("visible", visible);
  return d;
}

// static
std::optional<ExtensionMenuItem> ExtensionMenuItem::FromValue(
    const base::DictValue& d) {
  const std::string* id = d.FindString("id");
  if (!id || id->empty()) return std::nullopt;
  ExtensionMenuItem item;
  item.id = *id;
  item.generated = d.FindBool("generated").value_or(false);
  if (const std::string* s = d.FindString("parentId")) item.parent_id = *s;
  if (const std::string* s = d.FindString("title")) item.title = *s;
  if (const std::string* s = d.FindString("type")) item.type = *s;
  auto strings = [&](const char* key, auto* out) {
    if (const base::ListValue* list = d.FindList(key)) {
      for (const auto& v : *list) {
        if (v.is_string()) out->insert(out->end(), v.GetString());
      }
    }
  };
  if (d.FindList("contexts")) {
    item.contexts.clear();
    strings("contexts", &item.contexts);
  }
  strings("documentUrlPatterns", &item.document_url_patterns);
  strings("targetUrlPatterns", &item.target_url_patterns);
  item.checked = d.FindBool("checked").value_or(false);
  item.enabled = d.FindBool("enabled").value_or(true);
  item.visible = d.FindBool("visible").value_or(true);
  return item;
}

bool MenuItemMatches(const ExtensionMenuItem& item, const MenuContext& c) {
  if (!item.visible) return false;
  if (c.action) {
    bool on_icon = false;
    for (const char* name : {"action", "browser_action", "page_action"})
      on_icon |= item.contexts.contains(name);
    if (!on_icon) return false;
    return item.document_url_patterns.empty() ||
           Patterns(item.document_url_patterns).MatchesURL(c.page_url);
  }
  std::set<std::string> here;
  if (c.link_url.is_valid()) here.insert("link");
  if (!c.media_type.empty()) here.insert(c.media_type);
  if (!c.selection_text.empty()) here.insert("selection");
  if (c.editable) here.insert("editable");
  if (c.frame_url.is_valid()) here.insert("frame");
  if (here.empty() || (here.size() == 1 && here.contains("frame")))
    here.insert("page");
  bool context_ok = item.contexts.contains("all");
  for (const auto& name : item.contexts) context_ok |= here.contains(name);
  if (!context_ok) return false;
  if (!item.document_url_patterns.empty()) {
    const GURL& document = c.frame_url.is_valid() ? c.frame_url : c.page_url;
    if (!Patterns(item.document_url_patterns).MatchesURL(document)) return false;
  }
  if (!item.target_url_patterns.empty()) {
    const GURL& target = c.link_url.is_valid() ? c.link_url : c.src_url;
    if (target.is_valid() &&
        !Patterns(item.target_url_patterns).MatchesURL(target)) {
      return false;
    }
  }
  return true;
}

namespace {

// Never in private windows, never on VELOCITY's own pages.
bool MenusAllowedIn(content::WebContents* contents, const GURL& page_url) {
  return !contents->GetBrowserContext()->IsOffTheRecord() &&
         tabs_bridge::TabIdOf(contents) != tabs_bridge::kNone &&
         page_url.SchemeIsHTTPOrHTTPS();
}

// `items` (one extension's) that show for `context`, in order; an item
// shows only if its parent does.
void AppendShown(const std::vector<ExtensionMenuItem>& items,
                 const MenuContext& context,
                 std::vector<ExtensionMenuItem>* out) {
  std::set<std::string> shown;
  for (int depth = 0; depth < 8; ++depth) {
    for (const auto& item : items) {
      if (shown.contains(item.id)) continue;
      if (!item.parent_id.empty() && !shown.contains(item.parent_id))
        continue;
      if (!MenuItemMatches(item, context)) continue;
      shown.insert(item.id);
    }
  }
  for (const auto& item : items) {
    if (shown.contains(item.id)) out->push_back(item);
  }
}

}  // namespace

std::vector<ExtensionMenuItem> ActionMenuItemsFor(
    content::WebContents* contents,
    const extensions::ExtensionId& extension_id) {
  std::vector<ExtensionMenuItem> out;
  MenuContext context;
  context.page_url = contents->GetLastCommittedURL();
  context.action = true;
  if (!MenusAllowedIn(contents, context.page_url)) return out;
  content::BrowserContext* browser_context = contents->GetBrowserContext();
  const extensions::Extension* e =
      extensions::ExtensionRegistry::Get(browser_context)
          ->enabled_extensions()
          .GetByID(extension_id);
  if (!e || !e->permissions_data()->HasAPIPermission(
                extensions::mojom::APIPermissionID::kContextMenus)) {
    return out;
  }
  std::vector<ExtensionMenuItem> all;
  AppendShown(MenuStore::Get(browser_context)->ItemsOf(e->id()), context,
              &all);
  size_t top_level = 0;
  std::set<std::string> kept;
  for (auto& item : all) {
    if (item.parent_id.empty()) {
      if (top_level == kMaxActionMenuItems) continue;
      ++top_level;
    } else if (!kept.contains(item.parent_id)) {
      continue;
    }
    kept.insert(item.id);
    out.push_back(std::move(item));
  }
  return out;
}

std::vector<ExtensionMenuItem> MenuItemsFor(content::WebContents* contents,
                                            const MenuContext& context) {
  std::vector<ExtensionMenuItem> out;
  content::BrowserContext* browser_context = contents->GetBrowserContext();
  if (context.action || !MenusAllowedIn(contents, context.page_url))
    return out;
  MenuStore* store = MenuStore::Get(browser_context);
  std::vector<const extensions::Extension*> extensions;
  for (const auto& e : extensions::ExtensionRegistry::Get(browser_context)
                           ->enabled_extensions()) {
    if (e->permissions_data()->HasAPIPermission(
            extensions::mojom::APIPermissionID::kContextMenus)) {
      extensions.push_back(e.get());
    }
  }
  std::sort(extensions.begin(), extensions.end(),
            [](auto* a, auto* b) { return a->name() < b->name(); });
  for (const auto* e : extensions)
    AppendShown(store->ItemsOf(e->id()), context, &out);
  return out;
}

void OnMenuItemClicked(content::WebContents* contents,
                       const MenuContext& context,
                       const ExtensionMenuItem& clicked) {
  content::BrowserContext* browser_context = contents->GetBrowserContext();
  const extensions::Extension* extension =
      extensions::ExtensionRegistry::Get(browser_context)
          ->enabled_extensions()
          .GetByID(clicked.extension_id);
  if (!extension) return;
  MenuStore* store = MenuStore::Get(browser_context);
  std::vector<ExtensionMenuItem>& items = store->ItemsOf(extension->id());
  ExtensionMenuItem* item = Find(items, clicked.id);
  if (!item || !item->enabled) return;
  const bool was_checked = item->checked;
  if (item->type == "checkbox") {
    item->checked = !item->checked;
  } else if (item->type == "radio") {
    for (auto& other : items) {
      if (other.type == "radio" && other.parent_id == item->parent_id)
        other.checked = false;
    }
    item->checked = true;
  }
  store->Save(extension->id());

  tabs_bridge::GrantActiveTab(extension, contents);
  base::DictValue info;
  info.Set("menuItemId", IdValue(*item));
  if (!item->parent_id.empty()) {
    if (ExtensionMenuItem* parent = Find(items, item->parent_id))
      info.Set("parentMenuItemId", IdValue(*parent));
  }
  info.Set("editable", context.editable);
  if (!context.media_type.empty()) info.Set("mediaType", context.media_type);
  if (context.link_url.is_valid()) info.Set("linkUrl", context.link_url.spec());
  if (context.src_url.is_valid()) info.Set("srcUrl", context.src_url.spec());
  info.Set("pageUrl", context.page_url.spec());
  if (context.frame_url.is_valid())
    info.Set("frameUrl", context.frame_url.spec());
  if (!context.selection_text.empty())
    info.Set("selectionText", context.selection_text);
  if (item->type == "checkbox" || item->type == "radio") {
    info.Set("wasChecked", was_checked);
    info.Set("checked", item->checked);
  }
  base::Value tab(tabs_bridge::MakeTab(contents, extension).ToValue());
  auto* router = extensions::EventRouter::Get(browser_context);
  for (auto [histogram, name] :
       {std::pair{extensions::events::CONTEXT_MENUS_ON_CLICKED,
                  std::string(menus::OnClicked::kEventName)},
        // Internal event behind `onclick` handlers given to create().
        std::pair{extensions::events::CONTEXT_MENUS,
                  std::string("contextMenus")}}) {
    base::ListValue args;
    args.Append(info.Clone());
    args.Append(tab.Clone());
    auto event = std::make_unique<extensions::Event>(
        histogram, name,
        base::MakeRefCounted<extensions::EventArgs>(std::move(args)),
                                                     browser_context);
    event->user_gesture = extensions::EventRouter::UserGestureState::kEnabled;
    router->DispatchEventToExtension(extension->id(), std::move(event));
  }
}

// Functions -----------------------------------------------------------------

namespace {

// Fills `item` from create()/update() properties (raw dict: the bindings
// add fields the schema doesn't list, e.g. generatedId).
template <typename Props>
bool Apply(const Props& p, ExtensionMenuItem* item, std::string* error) {
  if (p.type != menus::ItemType::kNone) item->type = menus::ToString(p.type);
  if (p.title) item->title = *p.title;
  if (p.checked) item->checked = *p.checked;
  if (p.contexts) item->contexts = ContextNames(p.contexts);
  if (p.visible) item->visible = *p.visible;
  if (p.enabled) item->enabled = *p.enabled;
  if (p.document_url_patterns) {
    if (!ValidPatterns(*p.document_url_patterns, error)) return false;
    item->document_url_patterns = *p.document_url_patterns;
  }
  if (p.target_url_patterns) {
    if (!ValidPatterns(*p.target_url_patterns, error)) return false;
    item->target_url_patterns = *p.target_url_patterns;
  }
  if (item->type != "separator" && item->title.empty()) {
    *error = "Title is required for non-separator items.";
    return false;
  }
  if (item->contexts.empty()) {
    *error = "Menu items must have at least one context.";
    return false;
  }
  return true;
}

}  // namespace

ExtensionFunction::ResponseAction ContextMenusCreateFunction::Run() {
  auto params = menus::Create::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  const auto& p = params->create_properties;
  MenuStore* store = MenuStore::Get(browser_context());
  std::vector<ExtensionMenuItem>& items = store->ItemsOf(extension_id());
  if (items.size() >= kMaxItemsPerExtension)
    return RespondNow(Error("Too many context menu items."));
  ExtensionMenuItem item;
  item.extension_id = extension_id();
  if (p.id) {
    item.id = *p.id;
  } else {
    // The bindings number items created without an id.
    std::optional<int> generated = args()[0].GetDict().FindInt("generatedId");
    item.id = base::NumberToString(generated.value_or(store->NextGeneratedId()));
    item.generated = true;
  }
  if (Find(items, item.id)) {
    return RespondNow(
        Error("Cannot create item with duplicate id " + item.id));
  }
  if (p.parent_id) {
    item.parent_id = IdString(p.parent_id->as_integer, p.parent_id->as_string);
    if (!Find(items, item.parent_id)) {
      return RespondNow(
          Error("Cannot find menu item with id " + item.parent_id));
    }
  }
  std::string error;
  if (!Apply(p, &item, &error)) return RespondNow(Error(error));
  items.push_back(std::move(item));
  store->Save(extension_id());
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ContextMenusUpdateFunction::Run() {
  auto params = menus::Update::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  MenuStore* store = MenuStore::Get(browser_context());
  std::vector<ExtensionMenuItem>& items = store->ItemsOf(extension_id());
  const std::string id =
      IdString(params->id.as_integer, params->id.as_string);
  ExtensionMenuItem* item = Find(items, id);
  if (!item) return RespondNow(Error("Cannot find menu item with id " + id));
  ExtensionMenuItem updated = *item;
  const auto& p = params->update_properties;
  if (p.parent_id) {
    updated.parent_id =
        IdString(p.parent_id->as_integer, p.parent_id->as_string);
    if (updated.parent_id == id || !Find(items, updated.parent_id)) {
      return RespondNow(
          Error("Cannot find menu item with id " + updated.parent_id));
    }
  }
  std::string error;
  if (!Apply(p, &updated, &error)) return RespondNow(Error(error));
  *item = std::move(updated);
  store->Save(extension_id());
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ContextMenusRemoveFunction::Run() {
  auto params = menus::Remove::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  MenuStore* store = MenuStore::Get(browser_context());
  std::vector<ExtensionMenuItem>& items = store->ItemsOf(extension_id());
  const std::string id = IdString(params->menu_item_id.as_integer,
                                  params->menu_item_id.as_string);
  if (!Find(items, id))
    return RespondNow(Error("Cannot find menu item with id " + id));
  RemoveTree(items, id);
  store->Save(extension_id());
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ContextMenusRemoveAllFunction::Run() {
  MenuStore* store = MenuStore::Get(browser_context());
  store->ItemsOf(extension_id()).clear();
  store->Save(extension_id());
  return RespondNow(NoArguments());
}

}  // namespace velocity
