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
  const procedural = [];  // selectors for startProcedural()

  const scriptlets = {
    'velocity-procedural'(selector) {
      if (typeof selector === 'string') procedural.push(selector);
    },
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

  // Procedural cosmetic filters (uBO syntax): a CSS prefix, then
  // operators that filter or move the set of elements, then an optional
  // action (default: hide). Arguments are matched as text or regexes,
  // never run. DOM methods are captured now, before page scripts.
  function startProcedural(sources) {
    const P = {
      qsa: Element.prototype.querySelectorAll, dqsa: Document.prototype.querySelectorAll,
      matches: Element.prototype.matches, closest: Element.prototype.closest,
      text: Object.getOwnPropertyDescriptor(Node.prototype, 'textContent').get,
      style: getComputedStyle, media: matchMedia, evaluate: Document.prototype.evaluate,
      setProp: CSSStyleDeclaration.prototype.setProperty, remove: Element.prototype.remove,
      attrNames: Element.prototype.getAttributeNames, removeAttr: Element.prototype.removeAttribute,
    };
    const OPS = new Set(['has-text', '-abp-contains', '-abp-has', 'has', 'not', 'if', 'if-not',
      'upward', 'nth-ancestor', 'matches-css', 'matches-css-before', 'matches-css-after',
      'min-text-length', 'matches-attr', 'matches-path', 'matches-media', 'xpath', 'watch-attr',
      'remove', 'remove-attr', 'remove-class', 'style']);
    const ACTIONS = new Set(['remove', 'remove-attr', 'remove-class', 'style']);
    const hasProceduralOp = (s) => [...s.matchAll(/:([-a-z]+)\(/g)].some((m) => OPS.has(m[1]) && m[1] !== 'has' && m[1] !== 'not');
    const textMatcher = (arg) => {
      const m = /^\/(.+)\/([imsu]*)$/.exec(arg);
      if (m) { const re = new RegExp(m[1], m[2]); return (t) => re.test(t); }
      return (t) => t.includes(arg);
    };
    const textOf = (n) => P.text.call(n) || '';
    // "a:op(x) > b" -> {prefix: 'a', steps: [['op','x'], ['css', ' > b']]}.
    function split(src) {
      const steps = [];
      let prefix = null, css = '', i = 0;
      while (i < src.length) {
        const c = src[i];
        if (c === '\\') { css += src.slice(i, i + 2); i += 2; continue; }
        if (c === '"' || c === "'") {
          const end = src.indexOf(c, i + 1);
          if (end < 0) throw new Error('quote');
          css += src.slice(i, end + 1); i = end + 1; continue;
        }
        if (c === '[') {
          const end = src.indexOf(']', i);
          if (end < 0) throw new Error('bracket');
          css += src.slice(i, end + 1); i = end + 1; continue;
        }
        const m = c === ':' ? /^:([-a-z]+)\(/.exec(src.slice(i)) : null;
        if (m) {
          // Matching ")" (nesting, quotes and escapes respected).
          let depth = 1, j = i + m[0].length, q = '';
          for (; j < src.length && depth; j++) {
            const d = src[j];
            if (d === '\\') { j++; continue; }
            if (q) { if (d === q) q = ''; continue; }
            if (d === '"' || d === "'") q = d;
            else if (d === '(') depth++;
            else if (d === ')') depth--;
          }
          if (depth) throw new Error('paren');
          const name = m[1], arg = src.slice(i + m[0].length, j - 1);
          const procedural = OPS.has(name) &&
              ((name !== 'has' && name !== 'not') || hasProceduralOp(arg));
          if (procedural) {
            if (prefix === null) prefix = css; else if (css.trim()) steps.push(['css', css]);
            css = '';
            steps.push([name, arg]);
          } else {
            css += src.slice(i, j);
          }
          i = j; continue;
        }
        css += c; i++;
      }
      if (prefix === null) return {prefix: css, steps};
      if (css.trim()) steps.push(['css', css]);
      return {prefix, steps};
    }
    let watchAttrs = false;
    // Compiles to (roots) -> elements. `relative`: the prefix is relative
    // to each root (inside :has); `subject`: it must match the root itself
    // (inside :not).
    function compile(src, mode) {
      const {prefix, steps} = split(src.trim());
      const fns = [];
      let action = null;
      steps.forEach(([name, arg], k) => {
        if (ACTIONS.has(name)) {
          if (k !== steps.length - 1 || mode) throw new Error('action');
          action = [name, arg];
          return;
        }
        fns.push(step(name, arg));
      });
      const p = prefix.trim();
      const start = (roots) => {
        if (mode === 'subject') return p ? roots.filter((n) => P.matches.call(n, p)) : roots;
        if (mode === 'relative') {
          const out = [];
          for (const n of roots) {
            if (/^[+~]/.test(p)) {
              const rest = p.slice(1).trim();
              for (let s = n.nextElementSibling; s; s = p[0] === '+' ? null : s.nextElementSibling)
                if (!rest || P.matches.call(s, rest)) out.push(s);
            } else {
              out.push(...P.qsa.call(n, ':scope ' + (p || '*')));
            }
          }
          return out;
        }
        return p ? [...P.dqsa.call(document, p)] : (document.documentElement ? [document.documentElement] : []);
      };
      return {
        action,
        run(roots) {
          let nodes = start(roots);
          for (const fn of fns) { if (!nodes.length) break; nodes = fn(nodes); }
          return nodes;
        },
      };
    }
    const unique = (list) => [...new Set(list)];
    function step(name, arg) {
      switch (name) {
        case 'has-text': case '-abp-contains': {
          const m = textMatcher(arg);
          return (ns) => ns.filter((n) => m(textOf(n)));
        }
        case 'has': case '-abp-has': case 'if': {
          const sub = compile(arg, 'relative');
          return (ns) => ns.filter((n) => sub.run([n]).length > 0);
        }
        case 'if-not': {
          const sub = compile(arg, 'relative');
          return (ns) => ns.filter((n) => sub.run([n]).length === 0);
        }
        case 'not': {
          const sub = compile(arg, 'subject');
          return (ns) => ns.filter((n) => sub.run([n]).length === 0);
        }
        case 'upward': case 'nth-ancestor': {
          if (/^\d+$/.test(arg.trim())) {
            const count = Number(arg);
            if (count < 1 || count > 256) throw new Error('upward');
            return (ns) => unique(ns.map((n) => {
              for (let i = 0; i < count && n; i++) n = n.parentElement;
              return n;
            }).filter(Boolean));
          }
          return (ns) => unique(ns.map((n) => n.parentElement && P.closest.call(n.parentElement, arg))
              .filter(Boolean));
        }
        case 'matches-css': case 'matches-css-before': case 'matches-css-after': {
          const colon = arg.indexOf(':');
          if (colon < 0) throw new Error('css');
          const prop = arg.slice(0, colon).trim(), value = arg.slice(colon + 1).trim();
          const m = /^\/.+\/[imsu]*$/.test(value) ? textMatcher(value) : (t) => t === value;
          const pseudo = name === 'matches-css' ? null : '::' + name.slice(12);
          return (ns) => ns.filter((n) => m(P.style(n, pseudo).getPropertyValue(prop)));
        }
        case 'min-text-length': {
          const min = Number(arg);
          return (ns) => ns.filter((n) => textOf(n).length >= min);
        }
        case 'matches-attr': {
          const mm = /^\s*("?)(.+?)\1\s*(?:=\s*"?(.*?)"?\s*)?$/.exec(arg);
          if (!mm) throw new Error('attr');
          const nameM = textMatcher(mm[2]), valueM = mm[3] === undefined ? null : textMatcher(mm[3]);
          return (ns) => ns.filter((n) => P.attrNames.call(n).some((a) =>
              nameM(a) && (!valueM || valueM(n.getAttribute(a) ?? ''))));
        }
        case 'matches-path': {
          const m = textMatcher(arg);
          return (ns) => (m(location.pathname + location.search) ? ns : []);
        }
        case 'matches-media': return (ns) => (P.media(arg).matches ? ns : []);
        case 'xpath': return (ns) => {
          const out = [];
          for (const n of ns) {
            const r = P.evaluate.call(document, arg, n, null, XPathResult.ORDERED_NODE_SNAPSHOT_TYPE, null);
            for (let i = 0; i < r.snapshotLength; i++) {
              const e = r.snapshotItem(i);
              if (e instanceof Element) out.push(e);
            }
          }
          return unique(out);
        };
        case 'watch-attr': watchAttrs = true; return (ns) => ns;
        case 'css': {
          const seg = arg.trim();
          if (/^[>+~]/.test(seg) || /^\s/.test(arg)) {
            const sub = compile(seg, 'relative');  // "> x", "+ x", "~ x" or " x"
            return (ns) => unique(ns.flatMap((n) => sub.run([n])));
          }
          return (ns) => ns.filter((n) => P.matches.call(n, '*' + seg));
        }
      }
      throw new Error('unsupported ' + name);
    }
    const rules = [];
    for (const src of sources) {
      try { rules.push({src, c: compile(src), done: new WeakSet()}); } catch (e) {}
    }
    if (!rules.length) return;
    const apply = (rule, n) => {
      const [name, arg] = rule.c.action || ['hide', ''];
      if (name === 'hide') { P.setProp.call(n.style, 'display', 'none', 'important'); return; }
      if (name === 'remove') { P.remove.call(n); return; }
      if (name === 'remove-attr' || name === 'remove-class') {
        const m = textMatcher(arg.trim());
        if (name === 'remove-attr') {
          for (const a of P.attrNames.call(n)) if (m(a)) P.removeAttr.call(n, a);
        } else {
          for (const c of [...n.classList]) if (m(c)) n.classList.remove(c);
        }
        return;
      }
      if (name === 'style' && !rule.done.has(n)) {
        rule.done.add(n);
        for (const decl of arg.split(';')) {
          const colon = decl.indexOf(':');
          if (colon < 0) continue;
          let value = decl.slice(colon + 1).trim();
          const important = /!\s*important$/i.test(value);
          if (important) value = value.replace(/!\s*important$/i, '').trim();
          P.setProp.call(n.style, decl.slice(0, colon).trim(), value, important ? 'important' : '');
        }
      }
    };
    let busy = 0;  // ms the last pass took (backs off on heavy pages)
    const runAll = () => {
      const t0 = performance.now();
      for (const rule of rules) {
        try { for (const n of rule.c.run([])) apply(rule, n); } catch (e) {}
      }
      busy = performance.now() - t0;
    };
    let timer = 0;
    const schedule = () => {
      if (timer) return;
      timer = setTimeout(() => { timer = 0; runAll(); }, Math.min(1000, 50 + busy * 10));
    };
    const mo = new MutationObserver(schedule);
    mo.observe(document, {childList: true, subtree: true, attributes: watchAttrs});
    if (document.readyState === 'loading') {
      document.addEventListener('DOMContentLoaded', runAll, {once: true});
    } else {
      runAll();
    }
  }

  for (const [name, ...args] of calls) {
    const s = scriptlets[name];
    if (!s) continue;
    try { s(...args); } catch (e) {}
  }
  if (procedural.length) { try { startProcedural(procedural); } catch (e) {} }
})
)JS";

}  // namespace velocity

#endif  // VELOCITY_RENDERER_SCRIPTLETS_JS_H_
