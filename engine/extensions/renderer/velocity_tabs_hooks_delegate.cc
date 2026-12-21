#include "velocity/extensions/renderer/velocity_tabs_hooks_delegate.h"

#include <optional>
#include <utility>

#include "extensions/common/api/messaging/message.h"
#include "extensions/common/api/messaging/messaging_util.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/message_port.mojom-shared.h"
#include "extensions/renderer/api/messaging/message_target.h"
#include "extensions/renderer/api/messaging/messaging_util.h"
#include "extensions/renderer/api/messaging/native_renderer_messaging_service.h"
#include "extensions/renderer/bindings/api_binding_types.h"
#include "extensions/renderer/get_script_context.h"
#include "extensions/renderer/script_context.h"

namespace velocity {

namespace {

using extensions::APISignature;
using extensions::MessageTarget;
using extensions::ScriptContext;
using RequestResult = extensions::APIBindingHooks::RequestResult;
namespace messaging_util = extensions::messaging_util;

}  // namespace

VelocityTabsHooksDelegate::VelocityTabsHooksDelegate(
    extensions::NativeRendererMessagingService* messaging_service)
    : messaging_service_(messaging_service) {}

VelocityTabsHooksDelegate::~VelocityTabsHooksDelegate() = default;

RequestResult VelocityTabsHooksDelegate::HandleRequest(
    const std::string& method_name,
    const APISignature* signature,
    v8::Local<v8::Context> context,
    v8::LocalVector<v8::Value>* arguments,
    const extensions::APITypeReferenceMap& refs) {
  const bool send = method_name == "tabs.sendMessage";
  if (!send && method_name != "tabs.connect")
    return RequestResult(RequestResult::NOT_HANDLED);

  ScriptContext* script_context =
      extensions::GetScriptContextFromV8ContextChecked(context);
  APISignature::V8ParseResult parse_result =
      signature->ParseArgumentsToV8(context, *arguments, refs);
  if (!parse_result.succeeded()) {
    RequestResult result(RequestResult::INVALID_INVOCATION);
    result.error = std::move(*parse_result.error);
    return result;
  }
  return send ? SendMessage(script_context, parse_result)
              : Connect(script_context, parse_result);
}

// tabs.sendMessage(tabId, message, options?, callback?)
RequestResult VelocityTabsHooksDelegate::SendMessage(
    ScriptContext* script_context,
    const APISignature::V8ParseResult& parse_result) {
  const v8::LocalVector<v8::Value>& arguments = *parse_result.arguments;
  CHECK_EQ(4u, arguments.size());

  const int tab_id = messaging_util::ExtractIntegerId(arguments[0]);
  messaging_util::MessageOptions options;
  if (!arguments[2]->IsNull()) {
    options = messaging_util::ParseMessageOptions(
        script_context->v8_context(), arguments[2].As<v8::Object>(),
        messaging_util::PARSE_FRAME_ID);
  }

  const auto channel_type = extensions::mojom::ChannelType::kSendMessage;
  std::string error;
  std::optional<extensions::Message> message = messaging_util::MessageFromV8(
      script_context->v8_context(), arguments[1],
      messaging_util::GetSerializationFormat(script_context->extension(),
                                             channel_type),
      &error);
  if (!message) {
    RequestResult result(RequestResult::INVALID_INVOCATION);
    result.error = std::move(error);
    return result;
  }

  v8::Local<v8::Function> response_callback;
  if (!arguments[3]->IsNull())
    response_callback = arguments[3].As<v8::Function>();

  v8::Local<v8::Promise> promise = messaging_service_->SendOneTimeMessage(
      script_context,
      MessageTarget::ForTab(tab_id, options.frame_id, options.document_id),
      channel_type, std::move(*message), parse_result.async_type,
      response_callback);

  RequestResult result(RequestResult::HANDLED);
  if (parse_result.async_type == extensions::binding::AsyncResponseType::kPromise)
    result.return_value = promise;
  return result;
}

// tabs.connect(tabId, connectInfo?) -> Port
RequestResult VelocityTabsHooksDelegate::Connect(
    ScriptContext* script_context,
    const APISignature::V8ParseResult& parse_result) {
  const v8::LocalVector<v8::Value>& arguments = *parse_result.arguments;
  CHECK_EQ(2u, arguments.size());

  const int tab_id = messaging_util::ExtractIntegerId(arguments[0]);
  messaging_util::MessageOptions options;
  if (!arguments[1]->IsNull()) {
    options = messaging_util::ParseMessageOptions(
        script_context->v8_context(), arguments[1].As<v8::Object>(),
        messaging_util::PARSE_FRAME_ID | messaging_util::PARSE_CHANNEL_NAME);
  }

  extensions::GinPort* port = messaging_service_->Connect(
      script_context,
      MessageTarget::ForTab(tab_id, options.frame_id, options.document_id),
      options.channel_name,
      messaging_util::GetSerializationFormat(
          script_context->extension(), extensions::mojom::ChannelType::kConnect));
  CHECK(port);

  RequestResult result(RequestResult::HANDLED);
  result.return_value =
      port->GetWrapper(script_context->isolate()).ToLocalChecked();
  return result;
}

}  // namespace velocity
