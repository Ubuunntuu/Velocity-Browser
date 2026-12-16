// End-to-end checks for "Randomize fingerprints". Run via
// scripts/e2e/run.sh fingerprint (hidden KWin session, throwaway profile).
// Two local "sites" (localhost and 127.0.0.1) run the usual fingerprinting
// techniques; with the setting on each site gets its own stable values,
// with it off both see the real (identical) ones.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const results = [];

const PROBE = `<!doctype html><title>fp</title><canvas id=c width=220 height=40></canvas><script>
async function hash(s) {
  const d = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(s));
  return [...new Uint8Array(d)].slice(0, 6).map((b) => b.toString(16).padStart(2, '0')).join('');
}
window.result = (async () => {
  const c = document.getElementById('c'), x = c.getContext('2d');
  x.textBaseline = 'top'; x.font = '16px sans-serif'; x.fillStyle = '#f60';
  x.fillRect(100, 1, 62, 20); x.fillStyle = '#069'; x.fillText('VELOCITY fp 😃', 2, 15);
  const canvas = await hash(c.toDataURL());
  const pixels = await hash(Array.from(x.getImageData(0, 0, 220, 40).data).join());
  // Worker + OffscreenCanvas.
  const worker = await new Promise((r) => {
    const w = new Worker(URL.createObjectURL(new Blob([\`
      const o = new OffscreenCanvas(60, 20), x = o.getContext('2d');
      x.fillStyle = '#c33'; x.fillRect(0, 0, 30, 20); x.fillText('w', 35, 12);
      postMessage(Array.from(x.getImageData(0, 0, 60, 20).data).join());\`])));
    w.onmessage = (e) => r(e.data);
  });
  const gl = document.createElement('canvas').getContext('webgl');
  const dbg = gl && gl.getExtension('WEBGL_debug_renderer_info');
  const renderer = dbg ? gl.getParameter(dbg.UNMASKED_RENDERER_WEBGL) : 'none';
  const ac = new OfflineAudioContext(1, 5000, 44100);
  const osc = ac.createOscillator(); osc.type = 'triangle'; osc.frequency.value = 1e4;
  const comp = ac.createDynamicsCompressor(); osc.connect(comp); comp.connect(ac.destination);
  osc.start(0);
  const buf = await ac.startRendering();
  let audio = 0; const d = buf.getChannelData(0);
  for (let i = 4500; i < 5000; i++) audio += Math.abs(d[i]);
  return {canvas, pixels, worker: await hash(worker), renderer, audio: audio.toString(),
          cores: navigator.hardwareConcurrency,
          native: HTMLCanvasElement.prototype.toDataURL.toString().includes('[native code]') &&
                  Function.prototype.toString.toString().includes('[native code]'),
          drawn: x.getImageData(110, 5, 1, 1).data[0] > 200};
})();
</script>`;
let lastHeaders = {};
const server = http.createServer((req, res) => {
  lastHeaders = req.headers;
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(PROBE);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PORT = server.address().port;
const SITE_A = `http://localhost:${PORT}/`;
const SITE_B = `http://127.0.0.1:${PORT}/`;

const browser = spawn(BIN, [
  `--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--no-first-run', 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe']});
let log = '';
browser.stderr.on('data', (d) => { log += d; });

async function check(name, fn) {
  console.error('>> ' + name);
  try {
    results.push({name, ok: true, detail: await fn()});
  } catch (e) {
    results.push({name, ok: false, detail: e.message});
  }
}
const expect = (cond, msg) => { if (!cond) throw new Error(msg); };

let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  const probe = async (url) => {
    await tab.go(url);
    await sleep(300);
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 20000, url);
    return Promise.race([tab.eval('window.result'),
                         sleep(15000).then(() => { throw new Error('probe timed out'); })]);
  };
  const setting = async (on) => {
    await tab.go('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('randomize_fingerprints')`), 10000, 'setting');
    await sleep(500);
    await tab.eval(`(() => { const b = document.getElementById('randomize_fingerprints');
                             if (b.checked !== ${on}) b.click(); return b.checked; })()`);
    await sleep(800);
  };

  let a1, a2, b1;
  await check('On by default: canvas, worker canvas and audio differ between sites', async () => {
    a1 = await probe(SITE_A);
    b1 = await probe(SITE_B);
    for (const k of ['canvas', 'pixels', 'worker', 'audio'])
      expect(a1[k] !== b1[k], `${k} identical across sites: ${a1[k]}`);
    return `canvas ${a1.canvas} vs ${b1.canvas}; audio ${a1.audio.slice(0, 10)} vs ${b1.audio.slice(0, 10)}`;
  });
  await check('Stable for a site across reloads', async () => {
    a2 = await probe(SITE_A);
    for (const k of ['canvas', 'pixels', 'worker', 'audio'])
      expect(a1[k] === a2[k], `${k} changed on reload`);
    return 'same values on reload';
  });
  await check('GPU name generic, CPU count common, functions look native, drawing intact', async () => {
    expect(a1.renderer === 'ANGLE (Generic GPU)' || a1.renderer === 'none', `renderer ${a1.renderer}`);
    expect(a1.cores === 4 || a1.cores === 8, `cores ${a1.cores}`);
    expect(a1.native, 'wrapped functions reveal themselves');
    expect(a1.drawn, 'canvas drawing changed');
    return `renderer "${a1.renderer}", cores ${a1.cores}`;
  });
  await check('Looks like Chromium to bot checks: window.chrome with native loadTimes()/csi()', async () => {
    const c = await tab.eval(`({type: typeof window.chrome, keys: Object.keys(window.chrome || {}).sort().join(),
      native: /\\[native code\\]/.test(String(window.chrome?.loadTimes)) && /\\[native code\\]/.test(String(window.chrome?.csi)),
      lt: typeof window.chrome?.loadTimes()?.requestTime, csi: Number.isInteger(window.chrome?.csi()?.startE),
      webdriver: navigator.webdriver})`);
    expect(c.type === 'object' && c.keys === 'app,csi,loadTimes', `window.chrome ${c.type} [${c.keys}]`);
    expect(c.native && c.lt === 'number' && c.csi, JSON.stringify(c));
    expect(c.webdriver === false, 'navigator.webdriver is true');
    // Request headers as Chromium sends them: UA client hints and its
    // Accept-Language/Accept-Encoding forms.
    const h = lastHeaders;
    expect(/"Chromium";v="\d+"/.test(h['sec-ch-ua'] || '') && h['sec-ch-ua-mobile'] === '?0' &&
           h['sec-ch-ua-platform'] === '"Linux"', `client hints: ${JSON.stringify({ua: h['sec-ch-ua'], m: h['sec-ch-ua-mobile'], p: h['sec-ch-ua-platform']})}`);
    expect(h['accept-language'] === 'en-US,en;q=0.9', `accept-language ${h['accept-language']}`);
    expect((h['accept-encoding'] || '').includes('zstd'), `accept-encoding ${h['accept-encoding']}`);
    return 'window.chrome {app, loadTimes, csi}, native; webdriver false; Sec-CH-UA sent; headers as Chromium';
  });
  await check('Off in Settings: both sites see the real, identical values', async () => {
    await setting(false);
    const a = await probe(SITE_A);
    const b = await probe(SITE_B);
    for (const k of ['canvas', 'pixels', 'worker', 'audio'])
      expect(a[k] === b[k], `${k} still differs with the setting off`);
    expect(a.canvas !== a1.canvas, 'value with setting off equals the noised one');
    await setting(true);
    const again = await probe(SITE_A);
    expect(again.canvas === a1.canvas, 'back on: value differs from before');
    return `real canvas ${a.canvas}; on again → ${again.canvas}`;
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  cdp?.close();
  browser.kill('SIGTERM');
  await sleep(1500);
  server.close();
}

const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
