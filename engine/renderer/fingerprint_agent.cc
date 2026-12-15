#include "velocity/renderer/fingerprint_agent.h"

#include <atomic>

#include "base/command_line.h"
#include "base/strings/string_number_conversions.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "third_party/blink/public/platform/web_security_origin.h"
#include "third_party/blink/public/web/web_frame.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "url/origin.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-exception.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-isolate.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-object.h"
#include "v8/include/v8-primitive.h"
#include "v8/include/v8-script.h"
#include "velocity/renderer/fingerprint_shim_js.h"

namespace velocity {

namespace {

std::atomic<bool> g_enabled{false};
std::atomic<uint64_t> g_key{0};

// `site` null: a worker (the page script reads its own origin later).
void Install(v8::Local<v8::Context> context, const std::string* site) {
  if (!g_enabled.load(std::memory_order_relaxed)) return;
  const uint64_t key = g_key.load(std::memory_order_relaxed);
  if (!key) return;  // no key from the browser: never noise with a fixed seed
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  v8::HandleScope handles(isolate);
  v8::Context::Scope scope(context);
  v8::MicrotasksScope microtasks(context,
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::TryCatch try_catch(isolate);  // a failure must never reach the page
  v8::Local<v8::String> source;
  v8::Local<v8::Script> script;
  v8::Local<v8::Value> fn;
  if (!v8::String::NewFromUtf8(isolate, kFingerprintShimJs).ToLocal(&source) ||
      !v8::Script::Compile(context, source).ToLocal(&script) ||
      !script->Run(context).ToLocal(&fn) || !fn->IsFunction()) {
    return;
  }
  v8::Local<v8::Value> site_v8 = v8::Null(isolate);
  if (site) {
    v8::Local<v8::String> str;
    if (!v8::String::NewFromUtf8(isolate, site->c_str()).ToLocal(&str)) return;
    site_v8 = str;
  }
  v8::Local<v8::Value> args[] = {
      v8::Integer::NewFromUnsigned(isolate, static_cast<uint32_t>(key >> 32)),
      v8::Integer::NewFromUnsigned(isolate, static_cast<uint32_t>(key)),
      site_v8};
  std::ignore = fn.As<v8::Function>()->Call(context, context->Global(),
                                            std::size(args), args);
}

class FingerprintAgent : public content::RenderFrameObserver {
 public:
  explicit FingerprintAgent(content::RenderFrame* frame)
      : content::RenderFrameObserver(frame) {}

  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override {
    if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) return;  // page world
    blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
    const std::string site =
        FingerprintSiteFor(url::Origin(frame->Top()->GetSecurityOrigin()));
    Install(context, &site);
  }
  void OnDestruct() override { delete this; }
};

}  // namespace

void InitFingerprintProtection() {
  const base::CommandLine& cl = *base::CommandLine::ForCurrentProcess();
  uint64_t key = 0;
  if (base::HexStringToUInt64(cl.GetSwitchValueASCII(kFingerprintKeySwitch),
                              &key)) {
    g_key.store(key);
  }
  g_enabled.store(cl.HasSwitch(kFingerprintRandomizeSwitch));
}

void SetFingerprintRandomization(bool enabled) {
  g_enabled.store(enabled);
}

void AttachFingerprintAgent(content::RenderFrame* frame) {
  new FingerprintAgent(frame);  // deletes itself with the frame
}

void ProtectWorkerContext(v8::Local<v8::Context> context) {
  if (!g_enabled.load(std::memory_order_relaxed)) return;
  // Never touch the worker's location here: its URL isn't set yet, and
  // reading it fails a CHECK (WorkerGlobalScope::Url) that kills the page.
  Install(context, nullptr);
}

std::string FingerprintSiteFor(const url::Origin& top_origin) {
  if (top_origin.opaque()) return std::string();
  const std::string site =
      net::registry_controlled_domains::GetDomainAndRegistry(
          top_origin,
          net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return site.empty() ? top_origin.host() : site;
}

}  // namespace velocity
