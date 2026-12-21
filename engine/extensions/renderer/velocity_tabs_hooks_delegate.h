#ifndef VELOCITY_EXTENSIONS_RENDERER_VELOCITY_TABS_HOOKS_DELEGATE_H_
#define VELOCITY_EXTENSIONS_RENDERER_VELOCITY_TABS_HOOKS_DELEGATE_H_

#include <string>

#include "base/memory/raw_ptr.h"
#include "extensions/renderer/bindings/api_binding_hooks_delegate.h"
#include "extensions/renderer/bindings/api_signature.h"
#include "v8/include/v8.h"

namespace extensions {
class NativeRendererMessagingService;
class ScriptContext;
}  // namespace extensions

// chrome.tabs.sendMessage and chrome.tabs.connect run in the renderer, over
// //extensions' messaging (the browser side finds the tab through
// VelocityMessagingDelegate::GetWebContentsByTabId). Modeled on Chromium's
// chrome/renderer/extensions/api/tabs_hooks_delegate.cc (BSD license), which
// //velocity can't depend on.
namespace velocity {

class VelocityTabsHooksDelegate : public extensions::APIBindingHooksDelegate {
 public:
  explicit VelocityTabsHooksDelegate(
      extensions::NativeRendererMessagingService* messaging_service);
  VelocityTabsHooksDelegate(const VelocityTabsHooksDelegate&) = delete;
  VelocityTabsHooksDelegate& operator=(const VelocityTabsHooksDelegate&) =
      delete;
  ~VelocityTabsHooksDelegate() override;

  // extensions::APIBindingHooksDelegate:
  extensions::APIBindingHooks::RequestResult HandleRequest(
      const std::string& method_name,
      const extensions::APISignature* signature,
      v8::Local<v8::Context> context,
      v8::LocalVector<v8::Value>* arguments,
      const extensions::APITypeReferenceMap& refs) override;

 private:
  extensions::APIBindingHooks::RequestResult SendMessage(
      extensions::ScriptContext* script_context,
      const extensions::APISignature::V8ParseResult& parse_result);
  extensions::APIBindingHooks::RequestResult Connect(
      extensions::ScriptContext* script_context,
      const extensions::APISignature::V8ParseResult& parse_result);

  raw_ptr<extensions::NativeRendererMessagingService> messaging_service_;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_RENDERER_VELOCITY_TABS_HOOKS_DELEGATE_H_
