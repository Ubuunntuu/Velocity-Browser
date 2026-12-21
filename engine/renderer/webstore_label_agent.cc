#include "velocity/renderer/webstore_label_agent.h"

#include <tuple>

#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "url/gurl.h"
#include "v8/include/v8.h"

namespace velocity {

namespace {

constexpr char kStoreHost[] = "chromewebstore.google.com";

// Rewrites the text of the store's own buttons, now and whenever its page
// script renders them again (only text inside <button>s that is exactly
// "Add to Chrome" or "Remove from Chrome"), and makes "Add to VELOCITY"
// add the page's extension.
constexpr char kLabelJs[] = R"JS((() => {
  const exact = /^(Add to|Remove from) Chrome$/;
  const fix = (root) => {
    const walk = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
    let t = root.nodeType === Node.TEXT_NODE ? root : walk.nextNode();
    for (; t; t = walk.nextNode()) {
      const text = t.nodeValue.trim();
      if (exact.test(text) && t.parentElement?.closest('button'))
        t.nodeValue = text.replace(/Chrome$/, 'VELOCITY');
    }
  };
  // Watches the document itself from the start, so the button is relabelled
  // as the parser adds it, before it is ever drawn as "Add to Chrome".
  new MutationObserver((changes) => {
    for (const c of changes) {
      if (c.type === 'characterData') fix(c.target);
      else for (const n of c.addedNodes) fix(n);
    }
  }).observe(document, {childList: true, subtree: true, characterData: true});
  if (document.documentElement) fix(document.documentElement);
  // Clicking it asks VELOCITY to add this page's extension (the store's own
  // click handling decides differently per browser and may do nothing).
  // The browser checks the click was the user's, that the id is this
  // page's, and the package's signature; it then waits for approval.
  document.addEventListener('click', (e) => {
    const b = e.target instanceof Element && e.target.closest('button');
    if (!b || !e.isTrusted || b.innerText.trim() !== 'Add to VELOCITY') return;
    const m = location.pathname.match(/^\/detail\/(?:[^/]+\/)?([a-p]{32})(?:\/|$)/);
    const api = window.chrome && chrome.webstorePrivate;
    if (!m || !api || !api.beginInstallWithManifest3) return;
    e.preventDefault();
    e.stopImmediatePropagation();
    api.beginInstallWithManifest3({id: m[1], manifest: '{}'}, () => {});
  }, true);
})())JS";

class WebStoreLabelAgent : public content::RenderFrameObserver {
 public:
  explicit WebStoreLabelAgent(content::RenderFrame* frame)
      : content::RenderFrameObserver(frame) {}

  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override {
    if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) return;  // page world
    if (!render_frame()->IsMainFrame()) return;
    const GURL url = render_frame()->GetWebFrame()->GetDocument().Url();
    if (!url.SchemeIs("https") || url.host() != kStoreHost) return;
    v8::Isolate* isolate = v8::Isolate::GetCurrent();
    v8::HandleScope handles(isolate);
    v8::Context::Scope scope(context);
    v8::MicrotasksScope microtasks(context,
                                   v8::MicrotasksScope::kDoNotRunMicrotasks);
    v8::TryCatch try_catch(isolate);  // a failure must never reach the page
    v8::Local<v8::String> source;
    v8::Local<v8::Script> script;
    if (!v8::String::NewFromUtf8(isolate, kLabelJs).ToLocal(&source) ||
        !v8::Script::Compile(context, source).ToLocal(&script)) {
      return;
    }
    std::ignore = script->Run(context);
  }

  void OnDestruct() override { delete this; }
};

}  // namespace

void AttachWebStoreLabelAgent(content::RenderFrame* frame) {
  new WebStoreLabelAgent(frame);  // deletes itself with the frame
}

}  // namespace velocity
