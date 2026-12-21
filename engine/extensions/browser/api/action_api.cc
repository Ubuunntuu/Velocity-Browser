#include "velocity/extensions/browser/api/action_api.h"

#include <optional>
#include <string>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "content/public/common/color_parser.h"
#include "extensions/browser/extension_action.h"
#include "extensions/browser/extension_action_manager.h"
#include "extensions/browser/icon_util.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "velocity/extensions/api/action.h"
#include "velocity/extensions/browser/extensions_toolbar.h"
#include "velocity/extensions/browser/tabs_bridge.h"

namespace velocity {

namespace {

namespace action = extensions::api::action;
using extensions::ExtensionAction;

constexpr char kNoAction[] = "This extension has no action specified.";

ExtensionAction* ActionOf(ExtensionFunction* f) {
  if (!f->extension()) return nullptr;
  return extensions::ExtensionActionManager::Get(f->browser_context())
      ->GetExtensionAction(*f->extension());
}

// Tab id for per-tab state: the given tab (which must exist) or the
// default for every tab.
bool TabIdFor(ExtensionFunction* f,
              std::optional<int> tab_id,
              int* out,
              std::string* error) {
  if (!tab_id) {
    *out = ExtensionAction::kDefaultTabId;
    return true;
  }
  if (!tabs_bridge::FindTab(f->browser_context(), *tab_id)) {
    *error = "No tab with id: " + base::NumberToString(*tab_id) + ".";
    return false;
  }
  *out = *tab_id;
  return true;
}

bool ParseColor(const std::optional<std::string>& css,
                const std::optional<std::vector<int>>& rgba,
                SkColor* color) {
  if (css) return content::ParseCssColorString(*css, color);
  if (!rgba || rgba->size() != 4) return false;
  for (int c : *rgba) {
    if (c < 0 || c > 255) return false;
  }
  *color = SkColorSetARGB((*rgba)[3], (*rgba)[0], (*rgba)[1], (*rgba)[2]);
  return true;
}

std::vector<int> ColorArray(SkColor color) {
  return {static_cast<int>(SkColorGetR(color)),
          static_cast<int>(SkColorGetG(color)),
          static_cast<int>(SkColorGetB(color)),
          static_cast<int>(SkColorGetA(color))};
}

void Changed(ExtensionFunction* f) {
  ExtensionsToolbar::ActionChanged(f->browser_context(), f->extension_id());
}

}  // namespace

#define ACTION_OR_ERROR()                                     \
  ExtensionAction* a = ActionOf(this);                        \
  if (!a) return RespondNow(Error(kNoAction));                \
  std::string error;                                          \
  int tab = ExtensionAction::kDefaultTabId

ExtensionFunction::ResponseAction ActionSetTitleFunction::Run() {
  auto params = action::SetTitle::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  a->SetTitle(tab, params->details.title);
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionGetTitleFunction::Run() {
  auto params = action::GetTitle::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  return RespondNow(
      ArgumentList(action::GetTitle::Results::Create(a->GetTitle(tab))));
}

ExtensionFunction::ResponseAction ActionSetIconFunction::Run() {
  // The renderer's setIcon binding turns paths and ImageData into
  // serialized bitmaps under "imageData" ({size: bitmap}).
  EXTENSION_FUNCTION_VALIDATE(!args().empty() && args()[0].is_dict());
  const base::DictValue& details = args()[0].GetDict();
  ACTION_OR_ERROR();
  if (std::optional<int> tab_id = details.FindInt("tabId")) {
    if (!TabIdFor(this, tab_id, &tab, &error)) return RespondNow(Error(error));
  }
  const base::DictValue* canvas_set = details.FindDict("imageData");
  EXTENSION_FUNCTION_VALIDATE(canvas_set);
  gfx::ImageSkia icon;
  if (extensions::ParseIconFromCanvasDictionary(*canvas_set, &icon) !=
          extensions::IconParseResult::kSuccess ||
      icon.isNull()) {
    return RespondNow(Error("Icon invalid."));
  }
  a->SetIcon(tab, gfx::Image(icon));
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionSetPopupFunction::Run() {
  auto params = action::SetPopup::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  GURL popup;
  if (!params->details.popup.empty()) {
    popup = extension()->ResolveExtensionURL(params->details.popup);
    // Only the extension's own pages.
    if (!popup.is_valid() || popup.host() != extension()->id())
      return RespondNow(Error("Invalid popup: it must be one of the "
                              "extension's own pages."));
  }
  a->SetPopupUrl(tab, popup);
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionGetPopupFunction::Run() {
  auto params = action::GetPopup::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  const GURL popup = a->GetPopupUrl(tab);
  return RespondNow(ArgumentList(action::GetPopup::Results::Create(
      popup.is_valid() ? popup.spec() : std::string())));
}

ExtensionFunction::ResponseAction ActionSetBadgeTextFunction::Run() {
  auto params = action::SetBadgeText::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  if (params->details.text) {
    a->SetBadgeText(tab, *params->details.text);
  } else if (tab == ExtensionAction::kDefaultTabId) {
    a->SetBadgeText(tab, std::string());
  } else {
    a->ClearBadgeText(tab);  // back to the default text
  }
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionGetBadgeTextFunction::Run() {
  auto params = action::GetBadgeText::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  return RespondNow(ArgumentList(
      action::GetBadgeText::Results::Create(a->GetDisplayBadgeText(tab))));
}

ExtensionFunction::ResponseAction ActionSetBadgeBackgroundColorFunction::Run() {
  auto params = action::SetBadgeBackgroundColor::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  SkColor color;
  if (!ParseColor(params->details.color.as_string,
                  params->details.color.as_extension_types__color_array,
                  &color)) {
    return RespondNow(Error("The color specification could not be parsed."));
  }
  a->SetBadgeBackgroundColor(tab, color);
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionGetBadgeBackgroundColorFunction::Run() {
  auto params = action::GetBadgeBackgroundColor::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  return RespondNow(
      ArgumentList(action::GetBadgeBackgroundColor::Results::Create(
          ColorArray(a->GetBadgeBackgroundColor(tab)))));
}

ExtensionFunction::ResponseAction ActionSetBadgeTextColorFunction::Run() {
  auto params = action::SetBadgeTextColor::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  SkColor color;
  if (!ParseColor(params->details.color.as_string,
                  params->details.color.as_extension_types__color_array,
                  &color)) {
    return RespondNow(Error("The color specification could not be parsed."));
  }
  if (SkColorGetA(color) == SK_AlphaTRANSPARENT)
    return RespondNow(Error("Color with alpha equal to 0 is not supported."));
  a->SetBadgeTextColor(tab, color);
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionGetBadgeTextColorFunction::Run() {
  auto params = action::GetBadgeTextColor::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->details.tab_id, &tab, &error))
    return RespondNow(Error(error));
  return RespondNow(ArgumentList(action::GetBadgeTextColor::Results::Create(
      ColorArray(a->GetBadgeTextColor(tab)))));
}

ExtensionFunction::ResponseAction ActionEnableFunction::Run() {
  auto params = action::Enable::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->tab_id, &tab, &error))
    return RespondNow(Error(error));
  a->SetIsVisible(tab, true);
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionDisableFunction::Run() {
  auto params = action::Disable::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->tab_id, &tab, &error))
    return RespondNow(Error(error));
  a->SetIsVisible(tab, false);
  Changed(this);
  return RespondNow(NoArguments());
}

ExtensionFunction::ResponseAction ActionIsEnabledFunction::Run() {
  auto params = action::IsEnabled::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  ACTION_OR_ERROR();
  if (!TabIdFor(this, params->tab_id, &tab, &error))
    return RespondNow(Error(error));
  return RespondNow(ArgumentList(
      action::IsEnabled::Results::Create(a->GetIsVisible(tab))));
}

}  // namespace velocity
