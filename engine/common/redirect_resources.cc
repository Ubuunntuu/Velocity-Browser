#include "velocity/common/redirect_resources.h"

#include <map>
#include <string>

#include "base/base64.h"
#include "base/containers/fixed_flat_map.h"
#include "base/no_destructor.h"
#include "base/synchronization/lock.h"

namespace velocity {

namespace {

struct Resource {
  std::string_view mime;
  std::string_view body;
  bool base64 = false;  // `body` is already base64 (binary files)
};

// Google Publisher Tag: queued callbacks run, every call is a harmless
// no-op that returns something of the right shape.
constexpr char kGptJs[] = R"JS((function () {
  'use strict';
  const chain = (o, names) => { for (const n of names) o[n] = function () { return o; }; return o; };
  const slot = chain({}, ['addService', 'clearCategoryExclusions', 'clearTargeting',
      'defineSizeMapping', 'setCategoryExclusion', 'setClickUrl', 'setCollapseEmptyDiv',
      'setConfig', 'setForceSafeFrame', 'setSafeFrameConfig', 'setTargeting', 'updateTargetingFromMap']);
  Object.assign(slot, {
    get: () => null, getAdUnitPath: () => '', getAttributeKeys: () => [], getCategoryExclusions: () => [],
    getConfig: () => ({}), getDomId: () => '', getResponseInformation: () => null,
    getSlotElementId: () => '', getSizes: () => [], getTargeting: () => [], getTargetingKeys: () => [],
  });
  const pubads = chain({}, ['addEventListener', 'clear', 'clearCategoryExclusions', 'clearTagForChildDirectedTreatment',
      'clearTargeting', 'collapseEmptyDivs', 'defineOutOfPagePassback', 'definePassback', 'disableInitialLoad',
      'display', 'enableAsyncRendering', 'enableLazyLoad', 'enableSingleRequest', 'enableSyncRendering',
      'enableVideoAds', 'refresh', 'removeEventListener', 'set', 'setCategoryExclusion', 'setCentering',
      'setConfig', 'setCookieOptions', 'setForceSafeFrame', 'setLocation', 'setPrivacySettings',
      'setPublisherProvidedId', 'setRequestNonPersonalizedAds', 'setSafeFrameConfig',
      'setTagForChildDirectedTreatment', 'setTargeting', 'setVideoContent', 'updateCorrelator']);
  Object.assign(pubads, {
    get: () => null, getAttributeKeys: () => [], getCorrelator: () => '', getSlots: () => [],
    getTargeting: () => [], getTargetingKeys: () => [], isInitialLoadDisabled: () => true,
  });
  const sizeMapping = { addSize() { return sizeMapping; }, build: () => [] };
  const companion = chain({}, ['addEventListener', 'removeEventListener', 'setRefreshUnfilledSlots']);
  const content = chain({}, ['addEventListener', 'removeEventListener', 'setContent']);
  const queue = { push(fn) { try { if (typeof fn === 'function') fn(); } catch (e) {} return 1; } };
  const old = window.googletag && window.googletag.cmd;
  const gt = window.googletag = window.googletag || {};
  Object.assign(gt, {
    apiReady: true, pubadsReady: true, cmd: queue,
    companionAds: () => companion, content: () => content, defineOutOfPageSlot: () => slot,
    defineSlot: () => slot, destroySlots: () => true, disablePublisherConsole() {}, display() {},
    enableServices() {}, getVersion: () => '', onPubAdsApiLoad(fn) { queue.push(fn); },
    openConsole() {}, pubads: () => pubads, setAdIframeTitle() {}, setConfig() {},
    sizeMapping: () => sizeMapping,
  });
  if (Array.isArray(old)) for (const fn of old) queue.push(fn);
})();
)JS";

// AdSense: pushes are accepted and dropped.
constexpr char kAdsByGoogleJs[] = R"JS((function () {
  'use strict';
  const old = window.adsbygoogle;
  window.adsbygoogle = { loaded: true, push() {} };
  if (Array.isArray(old)) old.length = 0;
})();
)JS";

// Google Analytics (analytics.js) and Tag Manager: hit callbacks still run
// so pages waiting on them (e.g. before following a link) continue.
constexpr char kAnalyticsJs[] = R"JS((function () {
  'use strict';
  const run = (o) => {
    if (!o || typeof o !== 'object') return;
    for (const k of ['hitCallback', 'eventCallback']) {
      if (typeof o[k] === 'function') { try { setTimeout(o[k], 1); } catch (e) {} }
    }
  };
  const tracker = { get() {}, set() {}, send() {} };
  const queue = window[window.GoogleAnalyticsObject || 'ga'];
  const ga = function () {
    for (const a of arguments) {
      if (typeof a === 'function') { try { a(tracker); } catch (e) {} }
      else run(a);
    }
  };
  ga.create = () => tracker; ga.getByName = () => tracker; ga.getAll = () => [tracker];
  ga.remove = () => {}; ga.loaded = true;
  window[window.GoogleAnalyticsObject || 'ga'] = ga;
  if (queue && Array.isArray(queue.q)) for (const args of queue.q) { try { ga(...args); } catch (e) {} }
  const dl = window.dataLayer;
  if (dl && typeof dl.push === 'function') {
    const push = dl.push;
    dl.push = function (...items) { for (const i of items) run(i); return push.apply(this, items); };
    if (Array.isArray(dl)) for (const i of dl) run(i);
  }
  window.google_tag_manager = window.google_tag_manager || {};
})();
)JS";

// Legacy ga.js.
constexpr char kGaJs[] = R"JS((function () {
  'use strict';
  const tracker = new Proxy({}, { get: (t, k) => (k === '_getName' ? () => '' : () => {}) });
  const run = (a) => {
    if (typeof a === 'function') { try { a(); } catch (e) {} }
    else if (Array.isArray(a) && a[0] === '_set' && a[1] === 'hitCallback' && typeof a[2] === 'function') {
      try { setTimeout(a[2], 1); } catch (e) {}
    }
  };
  const old = window._gaq;
  window._gaq = { push(...items) { items.forEach(run); return 0; }, _getAsyncTracker: () => tracker,
                  _createAsyncTracker: () => tracker };
  window._gat = { _getTracker: () => tracker, _getTrackerByName: () => tracker,
                  _createTracker: () => tracker, _anonymizeIP() {}, _forceSSL() {} };
  if (Array.isArray(old)) old.forEach(run);
})();
)JS";

// Amazon Publisher Services: bid requests "complete" with no bids.
constexpr char kApstagJs[] = R"JS((function () {
  'use strict';
  window.apstag = {
    _Q: [], init() {}, setDisplayBids() {}, targetingKeys: () => [], renderImp() {},
    fetchBids(config, cb) { if (typeof cb === 'function') { try { setTimeout(() => cb([]), 1); } catch (e) {} } },
  };
})();
)JS";

constexpr char kInstreamAdStatusJs[] = "window.google_ad_status = 1;\n";

constexpr char kScorecardJs[] = R"JS((function () {
  'use strict';
  window.COMSCORE = { purge() { window._comscore = []; }, beacon() {} };
})();
)JS";

// FuckAdBlock / BlockAdBlock: always "not detected".
constexpr char kNoFabJs[] = R"JS((function () {
  'use strict';
  const Fab = function () {};
  Fab.prototype.check = function () { return false; };
  Fab.prototype.clearEvent = function () {};
  Fab.prototype.emitEvent = function () { return this; };
  Fab.prototype.on = function (detected, fn) { if (!detected && typeof fn === 'function') { try { setTimeout(fn, 1); } catch (e) {} } return this; };
  Fab.prototype.onDetected = function () { return this; };
  Fab.prototype.onNotDetected = function (fn) { return this.on(false, fn); };
  Fab.prototype.setOption = function () { return this; };
  const fab = new Fab();
  for (const name of ['FuckAdBlock', 'BlockAdBlock', 'SniffAdBlock']) window[name] = Fab;
  for (const name of ['fuckAdBlock', 'blockAdBlock', 'sniffAdBlock']) window[name] = fab;
})();
)JS";

constexpr auto kResources = base::MakeFixedFlatMap<std::string_view, Resource>({
    {"1x1.gif", {"image/gif", "R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7", true}},
    {"2x2.png", {"image/png", "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAC0lEQVR42mNgQAcAABIAAeRVjecAAAAASUVORK5CYII=", true}},
    {"3x2.png", {"image/png", "iVBORw0KGgoAAAANSUhEUgAAAAMAAAACCAYAAACddGYaAAAAC0lEQVR42mNgwAUAABoAAS+Yl6YAAAAASUVORK5CYII=", true}},
    {"32x32.png", {"image/png", "iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAGklEQVR42u3BAQEAAACCIP+vbkhAAQAAAO8GECAAAcm1w7EAAAAASUVORK5CYII=", true}},
    {"amazon_apstag.js", {"text/javascript", kApstagJs}},
    {"doubleclick_instream_ad_status.js", {"text/javascript", kInstreamAdStatusJs}},
    {"empty", {"text/plain", ""}},
    {"google-analytics_analytics.js", {"text/javascript", kAnalyticsJs}},
    {"google-analytics_ga.js", {"text/javascript", kGaJs}},
    {"googlesyndication_adsbygoogle.js", {"text/javascript", kAdsByGoogleJs}},
    {"googletagmanager_gtm.js", {"text/javascript", kAnalyticsJs}},
    {"googletagservices_gpt.js", {"text/javascript", kGptJs}},
    {"nofab.js", {"text/javascript", kNoFabJs}},
    {"noop-vast2.xml", {"text/xml", "<VAST version=\"2.0\"></VAST>"}},
    {"noop-vast3.xml", {"text/xml", "<VAST version=\"3.0\"></VAST>"}},
    {"noop-vast4.xml", {"text/xml", "<VAST version=\"4.0\"></VAST>"}},
    {"noop-vmap1.0.xml", {"text/xml", "<vmap:VMAP xmlns:vmap=\"http://www.iab.net/videoadvertising/vmap\" version=\"1.0\"></vmap:VMAP>"}},
    {"noop.css", {"text/css", ""}},
    {"noop.html", {"text/html", "<!DOCTYPE html><html><head></head><body></body></html>"}},
    {"noop.js", {"text/javascript", "(function () {})();\n"}},
    {"noop.json", {"application/json", "{}"}},
    {"noop.txt", {"text/plain", ""}},
    {"scorecardresearch_beacon.js", {"text/javascript", kScorecardJs}},
});

constexpr auto kAliases = base::MakeFixedFlatMap<std::string_view, std::string_view>({
    {"1x1-transparent.gif", "1x1.gif"},
    {"2x2-transparent.png", "2x2.png"},
    {"32x32-transparent.png", "32x32.png"},
    {"3x2-transparent.png", "3x2.png"},
    {"abp-resource:blank-css", "noop.css"},
    {"abp-resource:blank-html", "noop.html"},
    {"abp-resource:blank-js", "noop.js"},
    {"abp-resource:blank-text", "noop.txt"},
    {"abp-resource:1x1-transparent-gif", "1x1.gif"},
    {"abp-resource:2x2-transparent-png", "2x2.png"},
    {"abp-resource:3x2-transparent-png", "3x2.png"},
    {"abp-resource:32x32-transparent-png", "32x32.png"},
    {"amazon-adsystem.com/aax2/amzn_ads.js", "amazon_apstag.js"},
    {"doubleclick.net/instream/ad_status.js", "doubleclick_instream_ad_status.js"},
    {"fuckadblock.js-3.2.0", "nofab.js"},
    {"google-analytics.com/analytics.js", "google-analytics_analytics.js"},
    {"google-analytics.com/ga.js", "google-analytics_ga.js"},
    {"googlesyndication.com/adsbygoogle.js", "googlesyndication_adsbygoogle.js"},
    {"googletagmanager.com/gtm.js", "googletagmanager_gtm.js"},
    {"googletagservices.com/gpt.js", "googletagservices_gpt.js"},
    {"noopcss", "noop.css"},
    {"noopframe", "noop.html"},
    {"noopjs", "noop.js"},
    {"noopjson", "noop.json"},
    {"nooptext", "noop.txt"},
    {"noopvast-2.0", "noop-vast2.xml"},
    {"noopvast-3.0", "noop-vast3.xml"},
    {"noopvast-4.0", "noop-vast4.xml"},
    {"noopvmap-1.0", "noop-vmap1.0.xml"},
    {"scorecardresearch.com/beacon.js", "scorecardresearch_beacon.js"},
});

}  // namespace

std::optional<std::string_view> CanonicalRedirectResource(std::string_view name) {
  if (auto it = kResources.find(name); it != kResources.end()) return it->first;
  if (auto it = kAliases.find(name); it != kAliases.end()) return it->second;
  return std::nullopt;
}

const std::string* RedirectResourceDataUrl(std::string_view canonical_name) {
  const auto it = kResources.find(canonical_name);
  if (it == kResources.end()) return nullptr;
  // Built on first use; page processes look these up from any thread.
  struct Cache {
    base::Lock lock;
    std::map<std::string_view, std::string> urls;
  };
  static base::NoDestructor<Cache> cache;
  base::AutoLock lock(cache->lock);
  auto [entry, inserted] = cache->urls.try_emplace(it->first);
  if (inserted) {
    const Resource& r = it->second;
    entry->second = "data:" + std::string(r.mime) + ";base64," +
                    (r.base64 ? std::string(r.body) : base::Base64Encode(r.body));
  }
  return &entry->second;  // std::map nodes never move
}

}  // namespace velocity
