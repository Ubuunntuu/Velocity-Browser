#ifndef VELOCITY_EXTENSIONS_RENDERER_VELOCITY_EXTENSIONS_RENDERER_API_PROVIDER_H_
#define VELOCITY_EXTENSIONS_RENDERER_VELOCITY_EXTENSIONS_RENDERER_API_PROVIDER_H_

#include "extensions/renderer/extensions_renderer_api_provider.h"

// Renderer side of VELOCITY's own extension APIs (engine/extensions/api):
// tabs messaging hooks and the action.setIcon bindings.
namespace velocity {

class VelocityExtensionsRendererAPIProvider
    : public extensions::ExtensionsRendererAPIProvider {
 public:
  VelocityExtensionsRendererAPIProvider() = default;
  VelocityExtensionsRendererAPIProvider(
      const VelocityExtensionsRendererAPIProvider&) = delete;
  VelocityExtensionsRendererAPIProvider& operator=(
      const VelocityExtensionsRendererAPIProvider&) = delete;
  ~VelocityExtensionsRendererAPIProvider() override = default;

  void RegisterNativeHandlers(
      extensions::ModuleSystem* module_system,
      extensions::NativeExtensionBindingsSystem* bindings_system,
      extensions::V8SchemaRegistry* v8_schema_registry,
      extensions::ScriptContext* context) const override {}
  void AddBindingsSystemHooks(
      extensions::Dispatcher* dispatcher,
      extensions::NativeExtensionBindingsSystem* bindings_system)
      const override;
  void PopulateSourceMap(
      extensions::ResourceBundleSourceMap* source_map) const override;
  void EnableCustomElementAllowlist() const override {}
  void RequireWebViewModules(
      extensions::ScriptContext* context) const override {}
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_RENDERER_VELOCITY_EXTENSIONS_RENDERER_API_PROVIDER_H_
