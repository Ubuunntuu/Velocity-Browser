#include "velocity/renderer/scriptlet_agent.h"

#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "base/json/json_writer.h"
#include "base/no_destructor.h"
#include "base/values.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "third_party/blink/public/platform/web_security_origin.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "v8/include/v8.h"
#include "velocity/common/scriptlets.h"
#include "velocity/renderer/scriptlets_js.h"
#include "velocity/renderer/tracker_filter_agent.h"

namespace velocity {

namespace {

// The parsed scriptlet table for the process's current ad list (main
// thread only; rebuilt when the browser sends a new list).
const ScriptletTable* TableFor(const scoped_refptr<const AdList>& list) {
  struct Cache {
    scoped_refptr<const AdList> list;
    std::unique_ptr<ScriptletTable> table;
  };
  static base::NoDestructor<Cache> cache;
  if (cache->list != list) {
    cache->list = list;
    cache->table = std::make_unique<ScriptletTable>(
        DeserializeScriptlets(list->view.scriptlets));
  }
  return cache->table.get();
}

void Run(v8::Local<v8::Context> context, const std::string& calls_json) {
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  v8::HandleScope handles(isolate);
  v8::Context::Scope scope(context);
  v8::MicrotasksScope microtasks(context,
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::TryCatch try_catch(isolate);  // a failure must never reach the page
  v8::Local<v8::String> source, json;
  v8::Local<v8::Script> script;
  v8::Local<v8::Value> fn, calls;
  if (!v8::String::NewFromUtf8(isolate, kScriptletsJs).ToLocal(&source) ||
      !v8::Script::Compile(context, source).ToLocal(&script) ||
      !script->Run(context).ToLocal(&fn) || !fn->IsFunction() ||
      !v8::String::NewFromUtf8(isolate, calls_json.c_str()).ToLocal(&json) ||
      !v8::JSON::Parse(context, json).ToLocal(&calls)) {
    return;
  }
  v8::Local<v8::Value> args[] = {calls};
  std::ignore = fn.As<v8::Function>()->Call(context, context->Global(),
                                            std::size(args), args);
}

class ScriptletAgent : public content::RenderFrameObserver {
 public:
  explicit ScriptletAgent(content::RenderFrame* frame)
      : content::RenderFrameObserver(frame) {}

  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override {
    if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) return;  // page world
    blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
    const GURL url = frame->GetDocument().Url();
    if (!url.SchemeIsHTTPOrHTTPS()) return;
    scoped_refptr<const AdList> list =
        AdListForPage(url::Origin(frame->Top()->GetSecurityOrigin()).GetURL());
    if (!list || list->view.scriptlets.empty()) return;
    const std::vector<std::vector<std::string>> calls =
        TableFor(list)->ForHost(url.host());
    if (calls.empty()) return;
    base::ListValue json;
    for (const auto& call : calls) {
      base::ListValue c;
      for (const std::string& part : call) c.Append(part);
      json.Append(std::move(c));
    }
    std::string text;
    if (!base::JSONWriter::Write(json, &text)) return;
    Run(context, text);
  }

  void OnDestruct() override { delete this; }
};

}  // namespace

void AttachScriptletAgent(content::RenderFrame* frame) {
  new ScriptletAgent(frame);  // deletes itself with the frame
}

}  // namespace velocity
