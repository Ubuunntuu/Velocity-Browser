#include "velocity/extensions/renderer/velocity_extensions_renderer_api_provider.h"

#include <memory>
#include <string_view>

#include "base/containers/fixed_flat_map.h"
#include "extensions/renderer/bindings/api_bindings_system.h"
#include "extensions/renderer/native_extension_bindings_system.h"
#include "extensions/renderer/resource_bundle_source_map.h"
#include "velocity/extensions/renderer/grit/velocity_extensions_renderer_resources.h"
#include "velocity/extensions/renderer/velocity_extension_hooks_delegate.h"
#include "velocity/extensions/renderer/velocity_tabs_hooks_delegate.h"

namespace velocity {

void VelocityExtensionsRendererAPIProvider::AddBindingsSystemHooks(
    extensions::Dispatcher* dispatcher,
    extensions::NativeExtensionBindingsSystem* bindings_system) const {
  bindings_system->api_system()->RegisterHooksDelegate(
      "extension", std::make_unique<extensions::VelocityExtensionHooksDelegate>(
                       bindings_system->messaging_service()));
  bindings_system->api_system()->RegisterHooksDelegate(
      "tabs", std::make_unique<VelocityTabsHooksDelegate>(
                  bindings_system->messaging_service()));
}

void VelocityExtensionsRendererAPIProvider::PopulateSourceMap(
    extensions::ResourceBundleSourceMap* source_map) const {
  static constexpr auto kSources =
      base::MakeFixedFlatMap<std::string_view, int>({
          {"action", IDR_VELOCITY_ACTION_CUSTOM_BINDINGS_JS},
      });
  source_map->RegisterSources(kSources);
}

}  // namespace velocity
