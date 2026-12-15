#ifndef VELOCITY_RENDERER_SCRIPTLETS_JS_H_
#define VELOCITY_RENDERER_SCRIPTLETS_JS_H_

// VELOCITY's implementations of the data-only uBlock Origin scriptlets
// (velocity/common/scriptlets.h). Evaluates to a function taking
// [[name, ...args], ...]; it runs in the page's main world before any page
// script. Arguments are only ever used as data (strings, regexes, property
// paths) — never evaluated as code.
namespace velocity {

inline constexpr char kScriptletsJs[] = R"JS(
(function (calls) {
  'use strict';
  const toRegex = (s) => {
    if (s === undefined || s === '' || s === '*') return /^/;
    const m = /^\/(.+)\/([gimsu]*)$/.exec(s);
    if (m) { try { return new RegExp(m[1], m[2]); } catch (e) { return /(?!)/; } }
    return new RegExp(s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'));
  };
  // Needle with an optional "!" (not).
  const matcher = (s) => {
    let not = false;
    if (s && s.startsWith('!')) { not = true; s = s.slice(1); }
    const re = toRegex(s);
    return (text) => re.test(String(text)) !== not;
  };
  const fnText = (f) => {
    try { return typeof f === 'function' ? Function.prototype.toString.call(f) : String(f); }
    catch (e) { return ''; }
  };
  // Wrapped functions keep their native-looking source (one shared
  // toString wrapper, installed only when a scriptlet runs).
  const originals = new WeakMap();
  const nativeToString = Function.prototype.toString;
  Function.prototype.toString = new Proxy(nativeToString, {
    apply(target, self, args) {
      return Reflect.apply(target, originals.get(self) ?? self, args);
    },
  });
  originals.set(Function.prototype.toString, nativeToString);
  const disguise = (wrapper, original) => {
    originals.set(wrapper, original);
    try { Object.defineProperty(wrapper, 'name', {value: original.name}); } catch (e) {}
    return wrapper;
  };
  const constantFor = (raw) => {
    const table = {
      'undefined': undefined, 'false': false, 'true': true, 'null': null,
      "''": '', '""': '', 'emptyStr': '', 'noopFunc': function () {},
      'trueFunc': () => true, 'falseFunc': () => false,
      'emptyObj': {}, 'emptyArr': [], '{}': {}, '[]': [],
      'noopCallbackFunc': () => function () {}, 'throwFunc': () => { throw new Error(); },
      'yes': 'yes', 'no': 'no', 'on': 'on', 'off': 'off', 'accept': 'accept',
      'reject': 'reject', 'ok': 'ok', 'NaN': NaN, 'Infinity': Infinity,
    };
    if (Object.prototype.hasOwnProperty.call(table, raw)) return {ok: true, value: table[raw]};
    if (/^-?\d{1,6}(\.\d+)?$/.test(raw)) return {ok: true, value: Number(raw)};
    return {ok: false};
  };
  // Calls back with (owner, prop) once every object on `chain` exists, even
  // if the page creates them later.
  const onChain = (root, chain, apply) => {
    const parts = chain.split('.');
    const walk = (owner, i) => {
      const prop = parts[i];
      if (i === parts.length - 1) {
        try { apply(owner, prop); } catch (e) {}
        return;
      }
      const value = owner[prop];
      if (value instanceof Object) { walk(value, i + 1); return; }
      // Not there yet: wait for it to be assigned.
      let stored = value;
      try {
        Object.defineProperty(owner, prop, {
          configurable: true,
          get() { return stored; },
          set(v) { stored = v; if (v instanceof Object) walk(v, i + 1); },
        });
      } catch (e) {}
    };
    walk(root, 0);
  };
  const abortError = () => new ReferenceError('blocked by VELOCITY');

  const scriptlets = {
    'abort-on-property-read'(chain) {
      if (!chain) return;
      onChain(window, chain, (owner, prop) => {
        Object.defineProperty(owner, prop, {
          configurable: false,
          get() { throw abortError(); },
          set() {},
        });
      });
    },
    'abort-on-property-write'(chain) {
      if (!chain) return;
      onChain(window, chain, (owner, prop) => {
        const value = owner[prop];
        Object.defineProperty(owner, prop, {
          configurable: false,
          get() { return value; },
          set() { throw abortError(); },
        });
      });
    },
    'set-constant'(chain, raw) {
      if (!chain) return;
      const c = constantFor(raw ?? '');
      if (!c.ok) return;
      onChain(window, chain, (owner, prop) => {
        try {
          Object.defineProperty(owner, prop, {
            configurable: false,
            get() { return c.value; },
            set() {},
          });
        } catch (e) {}
      });
    },
    'abort-current-script'(chain, needle) {
      if (!chain) return;
      const match = matcher(needle);
      const thisScript = document.currentScript;
      const shouldAbort = () => {
        // The script running now, if it's a page script matching `needle`.
        const s = document.currentScript;
        if (!(s instanceof HTMLScriptElement) || s === thisScript) return false;
        return match(s.src ? s.src : s.textContent);
      };
      onChain(window, chain, (owner, prop) => {
        let value = owner[prop];
        try {
          Object.defineProperty(owner, prop, {
            configurable: true,
            get() { if (shouldAbort()) throw abortError(); return value; },
            set(v) { if (shouldAbort()) throw abortError(); value = v; },
          });
        } catch (e) {}
      });
    },
    'addEventListener-defuser'(type, needle) {
      const matchType = matcher(type);
      const matchFn = matcher(needle);
      const original = EventTarget.prototype.addEventListener;
      EventTarget.prototype.addEventListener = disguise(function (t, listener, ...rest) {
        if (matchType(t) && matchFn(fnText(listener))) return undefined;
        return original.call(this, t, listener, ...rest);
      }, original);
    },
    'no-setTimeout-if'(needle, delay) {
      const matchFn = matcher(needle);
      const matchDelay = delay ? matcher(delay.startsWith('!') ? delay : `/^${delay}$/`) : null;
      const original = window.setTimeout;
      window.setTimeout = disguise(function (fn, ms, ...rest) {
        if (matchFn(fnText(fn)) && (!matchDelay || matchDelay(String(ms ?? 0)))) {
          return original.call(window, () => {}, ms);
        }
        return original.call(window, fn, ms, ...rest);
      }, original);
    },
    'no-setInterval-if'(needle, delay) {
      const matchFn = matcher(needle);
      const matchDelay = delay ? matcher(delay.startsWith('!') ? delay : `/^${delay}$/`) : null;
      const original = window.setInterval;
      window.setInterval = disguise(function (fn, ms, ...rest) {
        if (matchFn(fnText(fn)) && (!matchDelay || matchDelay(String(ms ?? 0)))) {
          return original.call(window, () => {}, 1e9);
        }
        return original.call(window, fn, ms, ...rest);
      }, original);
    },
    'no-window-open-if'(needle) {
      const match = matcher(needle);
      const original = window.open;
      window.open = disguise(function (url, ...rest) {
        if (match(url ?? '')) return null;
        return original.call(window, url, ...rest);
      }, original);
    },
    'json-prune'(paths, required) {
      if (!paths) return;
      const remove = paths.split(/\s+/).filter(Boolean);
      const need = (required || '').split(/\s+/).filter(Boolean);
      const has = (obj, path) => {
        const parts = path.split('.');
        for (const p of parts) {
          if (obj === null || typeof obj !== 'object' || !(p in obj)) return false;
          obj = obj[p];
        }
        return true;
      };
      const prune = (obj, parts) => {
        if (obj === null || typeof obj !== 'object') return;
        const [head, ...rest] = parts;
        if (head === '[]' || head === '*') {
          for (const k of Object.keys(obj)) {
            if (rest.length) prune(obj[k], rest);
          }
          return;
        }
        if (!rest.length) { delete obj[head]; return; }
        if (head in obj) prune(obj[head], rest);
      };
      const apply = (obj) => {
        if (obj === null || typeof obj !== 'object') return obj;
        if (need.length && !need.every((p) => has(obj, p))) return obj;
        for (const p of remove) prune(obj, p.split('.'));
        return obj;
      };
      const parse = JSON.parse;
      JSON.parse = disguise(function (...args) { return apply(parse.apply(this, args)); }, parse);
      const json = Response.prototype.json;
      Response.prototype.json = disguise(function (...args) {
        return json.apply(this, args).then(apply);
      }, json);
    },
    'no-fetch-if'(needle) {
      const tests = (needle || '').split(/\s+/).filter(Boolean).map((t) => {
        const m = /^(\w+):(.+)$/.exec(t);
        return m ? [m[1], matcher(m[2])] : ['url', matcher(t)];
      });
      const original = window.fetch;
      window.fetch = disguise(function (resource, init) {
        const req = resource instanceof Request ? resource : null;
        const props = {
          url: req ? req.url : String(resource),
          method: (init && init.method) || (req && req.method) || 'GET',
        };
        if (tests.length && tests.every(([k, m]) => m(props[k] ?? ''))) {
          return Promise.resolve(new Response('', {status: 200, statusText: 'OK'}));
        }
        return original.apply(this, arguments);
      }, original);
    },
    'no-xhr-if'(needle) {
      const tests = (needle || '').split(/\s+/).filter(Boolean).map((t) => {
        const m = /^(\w+):(.+)$/.exec(t);
        return m ? [m[1], matcher(m[2])] : ['url', matcher(t)];
      });
      if (!tests.length) return;
      const proto = XMLHttpRequest.prototype;
      const open = proto.open, send = proto.send;
      const blocked = new WeakSet();
      proto.open = disguise(function (method, url, ...rest) {
        const props = {method: String(method), url: String(url)};
        if (tests.every(([k, m]) => m(props[k] ?? ''))) blocked.add(this);
        return open.call(this, method, url, ...rest);
      }, open);
      proto.send = disguise(function (...args) {
        if (!blocked.has(this)) return send.apply(this, args);
        const xhr = this;
        for (const [k, v] of [['readyState', 4], ['status', 200], ['statusText', 'OK'],
                              ['response', ''], ['responseText', '']]) {
          try { Object.defineProperty(xhr, k, {value: v, configurable: true}); } catch (e) {}
        }
        setTimeout(() => {
          for (const t of ['readystatechange', 'load', 'loadend']) xhr.dispatchEvent(new Event(t));
        }, 1);
      }, send);
    },
    'remove-attr'(attrs, selector, behavior) {
      const names = (attrs || '').split(/\s*\|\s*/).filter(Boolean);
      if (!names.length) return;
      const sel = selector || names.map((n) => `[${CSS.escape(n)}]`).join(',');
      const run = () => {
        try {
          for (const el of document.querySelectorAll(sel)) {
            for (const n of names) el.removeAttribute(n);
          }
        } catch (e) {}
      };
      observe(run, behavior);
    },
    'remove-class'(classes, selector, behavior) {
      const names = (classes || '').split(/\s*\|\s*/).filter(Boolean);
      if (!names.length) return;
      const sel = selector || names.map((n) => `.${CSS.escape(n)}`).join(',');
      const run = () => {
        try {
          for (const el of document.querySelectorAll(sel)) el.classList.remove(...names);
        } catch (e) {}
      };
      observe(run, behavior);
    },
    'remove-node-text'(nodeName, needle) {
      if (!nodeName || !needle) return;
      const matchName = matcher(nodeName.startsWith('/') ? nodeName : `/^${nodeName}$/i`);
      const match = matcher(needle);
      const check = (node) => {
        if (matchName(node.nodeName) && match(node.textContent)) node.textContent = '';
      };
      new MutationObserver((records) => {
        for (const r of records) for (const n of r.addedNodes) check(n);
      }).observe(document, {childList: true, subtree: true});
    },
    'set-local-storage-item'(key, raw) {
      if (!key) return;
      try {
        if (raw === '$remove$') { localStorage.removeItem(key); return; }
        const c = constantFor(raw ?? '');
        if (!c.ok || typeof c.value === 'function' || typeof c.value === 'object' && c.value !== null) {
          if (raw === 'emptyObj' || raw === '{}') localStorage.setItem(key, '{}');
          else if (raw === 'emptyArr' || raw === '[]') localStorage.setItem(key, '[]');
          return;
        }
        localStorage.setItem(key, String(c.value ?? ''));
      } catch (e) {}
    },
    'remove-cookie'(needle) {
      const match = matcher(needle);
      const run = () => {
        for (const part of document.cookie.split(';')) {
          const name = part.split('=')[0].trim();
          if (!name || !match(name)) continue;
          const expire = `${name}=; expires=Thu, 01 Jan 1970 00:00:00 GMT`;
          document.cookie = `${expire}; path=/`;
          document.cookie = `${expire}; path=/; domain=${location.hostname}`;
          document.cookie = `${expire}; path=/; domain=.${location.hostname.replace(/^www\./, '')}`;
        }
      };
      run();
      addEventListener('beforeunload', run);
    },
    'noeval'() {
      const original = window.eval;
      window.eval = disguise(function () {}, original);
    },
  };
  // Runs `fn` now (or when the document is ready) and again as the page
  // changes; "stay" keeps watching after load, default stops then.
  function observe(fn, behavior) {
    const stay = /stay/.test(behavior || '');
    const start = () => {
      fn();
      const mo = new MutationObserver(fn);
      mo.observe(document.documentElement, {childList: true, subtree: true, attributes: true});
      if (!stay) addEventListener('load', () => setTimeout(() => mo.disconnect(), 3000), {once: true});
    };
    if (document.documentElement) start();
    else document.addEventListener('DOMContentLoaded', start, {once: true});
  }

  for (const [name, ...args] of calls) {
    const s = scriptlets[name];
    if (!s) continue;
    try { s(...args); } catch (e) {}
  }
})
)JS";

}  // namespace velocity

#endif  // VELOCITY_RENDERER_SCRIPTLETS_JS_H_
