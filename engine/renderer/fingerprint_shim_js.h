#ifndef VELOCITY_RENDERER_FINGERPRINT_SHIM_JS_H_
#define VELOCITY_RENDERER_FINGERPRINT_SHIM_JS_H_

// The page-side half of "Randomize fingerprints" (fingerprint_agent.h).
// Evaluates to a function that the renderer calls with (key_hi, key_lo,
// site or null for workers) before any page script runs, in every window
// and worker.
//
// What it changes (readouts only; what the user sees is untouched):
//  - Canvas: getImageData / toDataURL / toBlob / convertToBlob return the
//    image with a few lowest-bit pixel changes.
//  - WebGL: readPixels gets the same treatment; the unmasked GPU vendor and
//    renderer strings become generic.
//  - Audio: rendered sample buffers and analyser output get inaudible noise.
//  - navigator.hardwareConcurrency reports 4 or 8.
// The noise is a pure function of (session key, top-level site, input), so
// a site sees stable values within a session (no reload-to-reload jitter to
// detect), but different sites, and the same site after a restart, see
// different values. Wrapped functions keep their native toString().
namespace velocity {

inline constexpr char kFingerprintShimJs[] = R"JS((function (keyHi, keyLo, site) {
'use strict';
const G = globalThis;

// Per-site seed: FNV-1a of the site, mixed with the 64-bit session key.
// Windows get the top-level site from the browser. Workers get null and
// use their own host, read on first use: their URL isn't set yet when this
// script runs.
let SEED;
function seed() {
  if (SEED !== undefined) return SEED;
  let s = site;
  if (s === null) {
    try { s = new URL(G.origin).hostname; } catch { s = ''; }
  }
  let h = 0x811c9dc5 ^ keyLo;
  for (let i = 0; i < s.length; i++) {
    h ^= s.charCodeAt(i);
    h = Math.imul(h, 0x01000193);
  }
  return SEED = (h ^ keyHi) >>> 0;
}
function rng(salt) {             // mulberry32
  let a = (seed() ^ Math.imul(salt | 0, 0x9e3779b1)) >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

// Native-looking wrappers: the replacement is a Proxy of the original, and
// Function.prototype.toString answers for the original.
const originals = new WeakMap();
const fnToString = Function.prototype.toString;
const toStringProxy = new Proxy(fnToString, {
  apply(target, thisArg, args) {
    return Reflect.apply(target, originals.get(thisArg) ?? thisArg, args);
  },
});
originals.set(toStringProxy, fnToString);
Object.defineProperty(Function.prototype, 'toString',
    {value: toStringProxy, writable: true, configurable: true, enumerable: false});

function wrap(proto, name, handler) {
  if (!proto) return;
  const d = Object.getOwnPropertyDescriptor(proto, name);
  if (!d || typeof d.value !== 'function') return;
  const original = d.value;
  const proxy = new Proxy(original, {
    apply(target, thisArg, args) {
      return handler(target, thisArg, args);
    },
  });
  originals.set(proxy, original);
  Object.defineProperty(proto, name, {...d, value: proxy});
}
function wrapGetter(proto, name, handler) {
  if (!proto) return;
  const d = Object.getOwnPropertyDescriptor(proto, name);
  if (!d || typeof d.get !== 'function') return;
  const original = d.get;
  const proxy = new Proxy(original, {
    apply(target, thisArg, args) {
      return handler(Reflect.apply(target, thisArg, args));
    },
  });
  originals.set(proxy, original);
  Object.defineProperty(proto, name, {...d, get: proxy});
}

// Flip the lowest bit of a colour channel in a few pixels chosen from the
// seed, the image size and the image itself (same image -> same output).
function noisePixels(data, width, height) {
  const pixels = (data.length / 4) | 0;
  if (!pixels || pixels > 16777216) return;
  let sum = 0;
  for (let i = 0; i < data.length; i += Math.max(4, (data.length >> 8) & ~3))
    sum = (sum + data[i]) | 0;
  const r = rng(width * 65537 + height + sum);
  const count = Math.min(64, Math.max(1, pixels >> 8));
  for (let n = 0; n < count; n++) {
    const p = Math.floor(r() * pixels) * 4 + Math.floor(r() * 3);
    data[p] ^= 1;
  }
}

try {
  // --- Canvas 2D ----------------------------------------------------------
  const C2D = G.CanvasRenderingContext2D?.prototype;
  const OC2D = G.OffscreenCanvasRenderingContext2D?.prototype;
  // Originals, kept before wrapping, for reading our own copies.
  const rawGet = new Map([[C2D, C2D?.getImageData], [OC2D, OC2D?.getImageData]]);
  const readPixels2D = (ctx, w, h) =>
      Reflect.apply(rawGet.get(Object.getPrototypeOf(ctx)), ctx, [0, 0, w, h]);
  for (const proto of [C2D, OC2D]) {
    wrap(proto, 'getImageData', (orig, ctx, args) => {
      const img = Reflect.apply(orig, ctx, args);
      try { noisePixels(img.data, img.width, img.height); } catch {}
      return img;
    });
  }

  // A noised copy of a canvas, or null to use the canvas as is.
  function noisedCopy(canvas) {
    const w = canvas.width, h = canvas.height;
    if (!w || !h || w * h > 16777216) return null;
    const copy = G.OffscreenCanvas ? new OffscreenCanvas(w, h)
                                   : Object.assign(document.createElement('canvas'), {width: w, height: h});
    const ctx = copy.getContext('2d');
    if (!ctx) return null;
    ctx.drawImage(canvas, 0, 0);
    const img = readPixels2D(ctx, w, h);
    noisePixels(img.data, w, h);
    ctx.putImageData(img, 0, 0);
    return copy;
  }
  // toDataURL needs an HTMLCanvasElement to call the original on.
  function noisedElement(canvas) {
    const copy = noisedCopy(canvas);
    if (!copy || copy instanceof HTMLCanvasElement) return copy;
    const el = Object.assign(document.createElement('canvas'),
                             {width: canvas.width, height: canvas.height});
    el.getContext('2d').drawImage(copy, 0, 0);
    return el;
  }
  const HCE = G.HTMLCanvasElement?.prototype;
  wrap(HCE, 'toDataURL', (orig, canvas, args) => {
    let target = canvas;
    try { target = noisedElement(canvas) ?? canvas; } catch {}
    return Reflect.apply(orig, target, args);
  });
  wrap(HCE, 'toBlob', (orig, canvas, args) => {
    let target = canvas;
    try { target = noisedElement(canvas) ?? canvas; } catch {}
    return Reflect.apply(orig, target, args);
  });
  wrap(G.OffscreenCanvas?.prototype, 'convertToBlob', (orig, canvas, args) => {
    let target = canvas;
    try {
      const copy = noisedCopy(canvas);
      if (copy instanceof OffscreenCanvas) target = copy;
    } catch {}
    return Reflect.apply(orig, target, args);
  });

  // --- WebGL ----------------------------------------------------------------
  for (const proto of [G.WebGLRenderingContext?.prototype,
                       G.WebGL2RenderingContext?.prototype]) {
    wrap(proto, 'getParameter', (orig, gl, args) => {
      // Ask first: without WEBGL_debug_renderer_info enabled the real answer
      // is null (+ INVALID_ENUM), and a fake string there would stand out.
      const real = Reflect.apply(orig, gl, args);
      if (typeof real !== 'string') return real;
      if (args[0] === 0x9245) return 'Google Inc.';           // UNMASKED_VENDOR
      if (args[0] === 0x9246) return 'ANGLE (Generic GPU)';   // UNMASKED_RENDERER
      return real;
    });
    wrap(proto, 'readPixels', (orig, gl, args) => {
      const out = Reflect.apply(orig, gl, args);
      try {
        const buf = args[6];
        if (buf && ArrayBuffer.isView(buf) && buf.length >= 4 &&
            buf instanceof Uint8Array) {
          noisePixels(buf, args[2] | 0, args[3] | 0);
        }
      } catch {}
      return out;
    });
  }

  // --- Audio ----------------------------------------------------------------
  const noised = new WeakMap();  // AudioBuffer -> Set of noised channels
  function noiseSamples(samples, salt) {
    const r = rng(salt + samples.length);
    for (let i = (r() * 97) | 0; i < samples.length; i += 97)
      samples[i] += (r() - 0.5) * 1e-7;
  }
  const AB = G.AudioBuffer?.prototype;
  wrap(AB, 'getChannelData', (orig, buffer, args) => {
    const data = Reflect.apply(orig, buffer, args);
    try {
      let done = noised.get(buffer);
      if (!done) noised.set(buffer, done = new Set());
      const ch = args[0] | 0;
      if (!done.has(ch)) { done.add(ch); noiseSamples(data, ch + 1); }
    } catch {}
    return data;
  });
  wrap(AB, 'copyFromChannel', (orig, buffer, args) => {
    const out = Reflect.apply(orig, buffer, args);
    try { noiseSamples(args[0], (args[1] | 0) + 1); } catch {}
    return out;
  });
  const AN = G.AnalyserNode?.prototype;
  wrap(AN, 'getFloatFrequencyData', (orig, node, args) => {
    const out = Reflect.apply(orig, node, args);
    try { noiseSamples(args[0], 7); } catch {}
    return out;
  });

  // --- Hardware -------------------------------------------------------------
  for (const proto of [G.Navigator?.prototype, G.WorkerNavigator?.prototype]) {
    wrapGetter(proto, 'hardwareConcurrency', (n) => (n > 4 ? 8 : 4));
  }
} catch {
  // Never break the page.
}
}))JS";

}  // namespace velocity

#endif  // VELOCITY_RENDERER_FINGERPRINT_SHIM_JS_H_
