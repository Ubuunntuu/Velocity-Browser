// Dumps what a page can see (globals, navigator, window.chrome, plugins, WebGL,
// permission states, request headers) so VELOCITY can be compared with stock
// Chromium: PROBE_BIN=<browser> PROBE_OUT=<file.json> scripts/e2e/run.sh compare_browsers
import {spawn} from 'node:child_process';
import fs from 'node:fs'; import http from 'node:http'; import os from 'node:os'; import path from 'node:path';
import {attachPage, connect, sleep} from './cdp.mjs';
const BIN = process.env.PROBE_BIN;
const OUT = process.env.PROBE_OUT;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-probe-'));
const headers = {};
const server = http.createServer((req, res) => {
  headers[req.url] = req.headers;
  if (req.url === '/x.json') { res.writeHead(200, {'content-type': 'application/json'}); res.end('{}'); return; }
  res.writeHead(200, {'content-type': 'text/html',
    'accept-ch': 'Sec-CH-UA-Full-Version-List,Sec-CH-UA-Platform-Version,Sec-CH-UA-Arch,Sec-CH-UA-Model,Sec-CH-UA-Bitness,Sec-CH-UA-WoW64,Sec-CH-UA-Form-Factors'});
  res.end('<!doctype html><title>probe</title><p>probe');
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const port = server.address().port;
const isVelocity = !BIN.includes('chrome-linux64');
const args = [`--user-data-dir=${PROFILE}`, '--no-first-run', '--no-default-browser-check', 'about:blank',
  isVelocity ? '--velocity-test-automation-port=0' : '--remote-debugging-port=0'];
const browser = spawn(BIN, args, {stdio: ['ignore', 'ignore', 'pipe']});
let result = {};
try {
  const cdp = await connect(PROFILE); const tab = await attachPage(cdp);
  await tab.go(`http://localhost:${port}/`); await sleep(1500);
  await tab.go(`http://localhost:${port}/`); await sleep(1500);
  result = await tab.eval(`(async () => {
    const r = {};
    const safe = async (k, f) => { try { r[k] = await f(); } catch (e) { r[k] = 'ERR ' + e.name; } };
    await safe('globals', () => Object.getOwnPropertyNames(window).sort());
    await safe('navigatorProto', () => Object.getOwnPropertyNames(Navigator.prototype).sort());
    await safe('navigator', () => { const o = {}; for (const k in navigator) { const v = navigator[k];
      if (v === null || ['string','number','boolean'].includes(typeof v)) o[k] = v; else o[k] = typeof v; } return o; });
    await safe('uaHigh', () => navigator.userAgentData.getHighEntropyValues(['architecture','bitness','model','platformVersion','fullVersionList','wow64','formFactors']));
    await safe('chrome', () => window.chrome ? Object.keys(window.chrome).sort() : null);
    await safe('chromeApp', () => window.chrome?.app ? Object.keys(window.chrome.app) : null);
    await safe('plugins', () => [...navigator.plugins].map((p) => p.name));
    await safe('mimeTypes', () => [...navigator.mimeTypes].map((m) => m.type));
    await safe('gpuAdapter', async () => { const a = await navigator.gpu?.requestAdapter(); return a ? (a.info ? a.info.vendor + '/' + a.info.architecture : 'yes') : 'null'; });
    await safe('webgl', () => { const g = document.createElement('canvas').getContext('webgl');
      const d = g.getExtension('WEBGL_debug_renderer_info');
      return {vendor: g.getParameter(g.VENDOR), renderer: g.getParameter(g.RENDERER),
              uv: d && g.getParameter(d.UNMASKED_VENDOR_WEBGL), ur: d && g.getParameter(d.UNMASKED_RENDERER_WEBGL),
              ext: g.getSupportedExtensions().length}; });
    await safe('perms', async () => { const o = {}; for (const n of ['geolocation','notifications','camera','microphone','clipboard-read','persistent-storage','midi','background-sync','local-fonts','storage-access','window-management'])
      { try { o[n] = (await navigator.permissions.query({name: n})).state; } catch (e) { o[n] = 'ERR ' + e.name; } } return o; });
    await safe('notification', () => Notification.permission);
    await safe('media', async () => (await navigator.mediaDevices.enumerateDevices()).map((d) => d.kind).join(','));
    await safe('voices', () => speechSynthesis.getVoices().length);
    await safe('screen', () => ({w: screen.width, h: screen.height, aw: screen.availWidth, ah: screen.availHeight, cd: screen.colorDepth, dpr: devicePixelRatio, ow: outerWidth, oh: outerHeight, iw: innerWidth, ih: innerHeight}));
    await safe('intl', () => Intl.DateTimeFormat().resolvedOptions());
    await safe('storage', async () => (await navigator.storage.estimate()).quota);
    await safe('features', () => document.featurePolicy ? document.featurePolicy.features().sort() : null);
    await safe('credentials', () => typeof navigator.credentials?.get);
    await safe('fnToString', () => [Function.prototype.toString.call(HTMLCanvasElement.prototype.toDataURL), Function.prototype.toString.call(navigator.permissions.query)]);
    await fetch('/x.json'); return r; })()`);
} catch (e) { result.error = e.message; }
result.headers = headers;
fs.writeFileSync(OUT, JSON.stringify(result, null, 1));
browser.kill('SIGTERM'); await sleep(1500); server.close(); fs.rmSync(PROFILE, {recursive: true, force: true});
console.log('wrote', OUT, Object.keys(result).length, result.error || '');
