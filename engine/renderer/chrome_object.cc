#include "velocity/renderer/chrome_object.h"

#include <string>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/chrome_object_extensions_utils.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "net/http/http_connection_info.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/platform/web_url_response.h"
#include "third_party/blink/public/web/web_document_loader.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_navigation_type.h"
#include "third_party/blink/public/web/web_performance_timings.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-isolate.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-object.h"
#include "v8/include/v8-primitive.h"

namespace velocity {

namespace {

// chrome.csi()'s "tran" codes and chrome.loadTimes()'s navigationType.
int TransitionCode(blink::WebNavigationType type) {
  switch (type) {
    case blink::kWebNavigationTypeLinkClicked:
    case blink::kWebNavigationTypeFormSubmitted:
    case blink::kWebNavigationTypeFormResubmittedBackForward:
    case blink::kWebNavigationTypeFormResubmittedReload:
      return 0;
    case blink::kWebNavigationTypeBackForward:
    case blink::kWebNavigationTypeRestore:
      return 6;
    case blink::kWebNavigationTypeReload:
      return 16;
    case blink::kWebNavigationTypeOther:
      return 15;
  }
  return 15;
}

std::string_view NavigationTypeName(blink::WebNavigationType type) {
  switch (type) {
    case blink::kWebNavigationTypeLinkClicked:
      return "LinkClicked";
    case blink::kWebNavigationTypeFormSubmitted:
      return "FormSubmitted";
    case blink::kWebNavigationTypeBackForward:
    case blink::kWebNavigationTypeRestore:
      return "BackForward";
    case blink::kWebNavigationTypeReload:
      return "Reload";
    case blink::kWebNavigationTypeFormResubmittedBackForward:
    case blink::kWebNavigationTypeFormResubmittedReload:
      return "Resubmitted";
    case blink::kWebNavigationTypeOther:
      return "Other";
  }
  return "";
}

class ObjectBuilder {
 public:
  ObjectBuilder(v8::Isolate* isolate, v8::Local<v8::Context> context)
      : isolate_(isolate), context_(context), object_(v8::Object::New(isolate)) {}

  void Set(std::string_view name, v8::Local<v8::Value> value) {
    object_
        ->CreateDataProperty(context_,
                             v8::String::NewFromUtf8(isolate_, name.data(),
                                                     v8::NewStringType::kNormal,
                                                     name.size())
                                 .ToLocalChecked(),
                             value)
        .Check();
  }
  void Num(std::string_view name, double v) {
    Set(name, v8::Number::New(isolate_, v));
  }
  void Bool(std::string_view name, bool v) {
    Set(name, v8::Boolean::New(isolate_, v));
  }
  void Str(std::string_view name, std::string_view v) {
    Set(name, v8::String::NewFromUtf8(isolate_, v.data(),
                                      v8::NewStringType::kNormal, v.size())
                  .ToLocalChecked());
  }
  v8::Local<v8::Object> object() const { return object_; }

 private:
  raw_ptr<v8::Isolate> isolate_;
  v8::Local<v8::Context> context_;
  v8::Local<v8::Object> object_;
};

void LoadTimes(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* isolate = info.GetIsolate();
  blink::WebLocalFrame* frame = blink::WebLocalFrame::FrameForCurrentContext();
  blink::WebDocumentLoader* loader = frame ? frame->GetDocumentLoader() : nullptr;
  if (!loader) {
    info.GetReturnValue().SetNull();
    return;
  }
  const blink::WebURLResponse& response = loader->GetWebResponse();
  const blink::WebPerformanceTimings t = frame->PerformanceTimings();
  const double start = t.ToEpochTime().InSecondsF();
  // Copy everything out before creating JS objects (setters could run).
  const double commit = t.ToEpochTime(t.response_start).InSecondsF();
  const double dom_done = t.ToEpochTime(t.dom_content_loaded_event_end).InSecondsF();
  const double load_done = t.ToEpochTime(t.load_event_end).InSecondsF();
  const double first_paint = t.ToEpochTime(t.first_paint).InSecondsF();
  const std::string nav(NavigationTypeName(loader->GetNavigationType()));
  const bool spdy = response.WasFetchedViaSPDY();
  const bool alpn = response.WasAlpnNegotiated();
  const std::string protocol = response.AlpnNegotiatedProtocol().Utf8();
  const bool alt = response.WasAlternateProtocolAvailable();
  const std::string connection(
      net::HttpConnectionInfoToString(response.ConnectionInfo()));

  ObjectBuilder o(isolate, isolate->GetCurrentContext());
  o.Num("requestTime", start);
  o.Num("startLoadTime", start);
  o.Num("commitLoadTime", commit);
  o.Num("finishDocumentLoadTime", dom_done);
  o.Num("finishLoadTime", load_done);
  o.Num("firstPaintTime", first_paint);
  o.Num("firstPaintAfterLoadTime", 0.0);
  o.Str("navigationType", nav);
  o.Bool("wasFetchedViaSpdy", spdy);
  o.Bool("wasNpnNegotiated", alpn);
  o.Str("npnNegotiatedProtocol", protocol);
  o.Bool("wasAlternateProtocolAvailable", alt);
  o.Str("connectionInfo", connection);
  info.GetReturnValue().Set(o.object());
}

void Csi(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* isolate = info.GetIsolate();
  blink::WebLocalFrame* frame = blink::WebLocalFrame::FrameForCurrentContext();
  blink::WebDocumentLoader* loader = frame ? frame->GetDocumentLoader() : nullptr;
  if (!loader) {
    info.GetReturnValue().SetNull();
    return;
  }
  const blink::WebPerformanceTimings t = frame->PerformanceTimings();
  const double start = t.ToEpochTime().InMilliseconds();  // whole ms
  const double onload =
      t.ToEpochTime(t.dom_content_loaded_event_end).InMilliseconds();
  const double page = t.now;  // ms since navigation start, as Chromium
  const int tran = TransitionCode(loader->GetNavigationType());

  ObjectBuilder o(isolate, isolate->GetCurrentContext());
  o.Num("startE", start);
  o.Num("onloadT", onload);
  o.Num("pageT", page);
  o.Num("tran", tran);
  info.GetReturnValue().Set(o.object());
}

// chrome.app, as a normal web page sees it in Chromium (the page is never an
// installed app).
void AppGetDetails(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().SetNull();
}
void AppGetIsInstalled(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(false);
}
void AppRunningState(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      v8::String::NewFromUtf8Literal(info.GetIsolate(), "cannot_run"));
}
void AppInstallState(const v8::FunctionCallbackInfo<v8::Value>& info) {
  if (info.Length() < 1 || !info[0]->IsFunction()) return;
  v8::Isolate* isolate = info.GetIsolate();
  v8::Local<v8::Value> arg =
      v8::String::NewFromUtf8Literal(isolate, "not_installed");
  (void)info[0].As<v8::Function>()->Call(isolate->GetCurrentContext(),
                                          v8::Undefined(isolate), 1, &arg);
}

v8::Local<v8::Object> MakeApp(v8::Isolate* isolate,
                              v8::Local<v8::Context> context) {
  ObjectBuilder app(isolate, context);
  app.Bool("isInstalled", false);
  for (auto [name, cb] :
       {std::pair{"getDetails", &AppGetDetails},
        std::pair{"getIsInstalled", &AppGetIsInstalled},
        std::pair{"installState", &AppInstallState},
        std::pair{"runningState", &AppRunningState}}) {
    v8::Local<v8::Function> fn;
    if (v8::Function::New(context, cb).ToLocal(&fn)) app.Set(name, fn);
  }
  ObjectBuilder install(isolate, context);
  install.Str("DISABLED", "disabled");
  install.Str("INSTALLED", "installed");
  install.Str("NOT_INSTALLED", "not_installed");
  app.Set("InstallState", install.object());
  ObjectBuilder running(isolate, context);
  running.Str("CANNOT_RUN", "cannot_run");
  running.Str("READY_TO_RUN", "ready_to_run");
  running.Str("RUNNING", "running");
  app.Set("RunningState", running.object());
  return app.object();
}

class ChromeObjectAgent : public content::RenderFrameObserver {
 public:
  explicit ChromeObjectAgent(content::RenderFrame* frame)
      : content::RenderFrameObserver(frame) {}

  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override {
    if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) return;  // page world
    v8::Isolate* isolate = v8::Isolate::GetCurrent();
    v8::HandleScope handles(isolate);
    v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                   v8::MicrotasksScope::kDoNotRunMicrotasks);
    v8::Context::Scope scope(context);
    v8::Local<v8::Object> chrome =
        content::GetOrCreateChromeObject(isolate, context);
    chrome
        ->Set(context, v8::String::NewFromUtf8Literal(isolate, "app"),
              MakeApp(isolate, context))
        .Check();
    for (auto [name, callback] :
         {std::pair{"loadTimes", &LoadTimes}, std::pair{"csi", &Csi}}) {
      v8::Local<v8::Function> fn;
      if (v8::Function::New(context, callback).ToLocal(&fn)) {
        chrome
            ->Set(context,
                  v8::String::NewFromUtf8(isolate, name).ToLocalChecked(), fn)
            .Check();
      }
    }
  }

  void OnDestruct() override { delete this; }
};

}  // namespace

void AttachChromeObject(content::RenderFrame* render_frame) {
  new ChromeObjectAgent(render_frame);  // deletes itself with the frame
}

}  // namespace velocity
