// End-to-end checks for Phase 4 (privacy). Run via scripts/e2e/run.sh, which
// provides a hidden KWin session. Starts the developer build with a
// throwaway profile and the test-automation hook, serves test pages from
// two local "sites" (localhost and 127.0.0.1 are different sites), and
// drives VELOCITY over the DevTools protocol.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const results = [];

// --- test pages ----------------------------------------------------------
const PAGES = {
  // Top-level page on localhost embedding a frame from 127.0.0.1 (another
  // site) that sets and reads back a SameSite=None cookie.
  '/third-party.html': `<!doctype html><title>3p</title>
    <iframe src="http://127.0.0.1:PORT/set-cookie.html"></iframe>
    <script>
      window.result = new Promise((r) => addEventListener('message', (e) => r(e.data)));
    </script>`,
  '/set-cookie.html': `<!doctype html><script>
      document.cookie = 'tp' + Date.now() + '=1; SameSite=None; Secure; max-age=600';
      parent.postMessage(document.cookie.includes('tp') ? 'stored' : 'blocked', '*');
    </script>`,
  '/tracker.html': `<!doctype html><title>tracker</title><script>
      window.result = new Promise((r) => {
        const s = document.createElement('script');
        s.src = 'https://www.google-analytics.com/analytics.js';
        // The real script defines gaplugins; VELOCITY's ad stand-in (uBO
        // $redirect rule for analytics.js) doesn't.
        s.onload = () => r(window.gaplugins ? 'loaded' : 'stand-in');
        s.onerror = () => r('blocked');
        document.head.append(s);
      });
    </script>`,
  '/store.html': `<!doctype html><title>store</title><script>
      document.cookie = 'kept=1; max-age=3600';
      localStorage.setItem('blob', 'x'.repeat(40000));
      window.result = Promise.resolve('stored');
    </script>`,
  // Local (host) ICE candidates a page can gather without any server.
  '/webrtc.html': `<!doctype html><script>
      window.result = (async () => {
        const pc = new RTCPeerConnection();
        const found = [];
        pc.onicecandidate = (e) => { if (e.candidate) found.push(e.candidate.candidate); };
        pc.createDataChannel('x');
        await pc.setLocalDescription(await pc.createOffer());
        await new Promise((r) => setTimeout(r, 3000));
        pc.close();
        return found.filter((c) => c.includes(' typ host')).length;
      })();
    </script>`,
  // Synchronous loads: a page's sync XHR and a service worker's
  // importScripts() (both detach URL loader throttles to another thread).
  '/sync.html': `<!doctype html><title>sync</title><script>
      window.result = (async () => {
        const x = new XMLHttpRequest();
        x.open('GET', '/read.html', false);
        x.send();
        const reg = await navigator.serviceWorker.register('/sw.js');
        const sw = reg.installing || reg.waiting || reg.active;
        await new Promise((r) => { if (sw.state === 'activated') r();
          sw.addEventListener('statechange', () => sw.state === 'activated' && r()); });
        return 'xhr ' + x.status + ', worker ' + sw.state;
      })();
    </script>`,
  '/read.html': `<!doctype html><script>
      window.result = Promise.resolve(
          (document.cookie.includes('kept') ? 'cookie ' : '') +
          (localStorage.getItem('blob') ? 'storage' : ''));
    </script>`,
};
const server = http.createServer((req, res) => {
  if (req.url === '/sw.js') {
    res.writeHead(200, {'content-type': 'text/javascript'});
    res.end("importScripts('/lib.js'); self.addEventListener('install', () => self.skipWaiting());");
    return;
  }
  if (req.url === '/lib.js') {
    res.writeHead(200, {'content-type': 'text/javascript'});
    res.end('self.libLoaded = true;');
    return;
  }
  const body = PAGES[req.url.split('?')[0]];
  if (!body) { res.writeHead(404); res.end(); return; }
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(body.replaceAll('PORT', String(server.address().port)));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PORT = server.address().port;
const LOCAL = `http://localhost:${PORT}`;
// A "site" whose https never answers: connections are accepted and left
// hanging (what a firewall that drops port 443 looks like to the browser).
const hanging = [];
const hangServer = net.createServer((sock) => { hanging.push(sock); });
await new Promise((r) => hangServer.listen(0, '127.0.0.1', r));
const HANG_RULE = `MAP hang.example:443 127.0.0.1:${hangServer.address().port}`;

// --- browser ---------------------------------------------------------------
const browser = spawn(BIN, [
  `--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--no-first-run', `--host-resolver-rules=${HANG_RULE}`, 'about:blank'],
  {stdio: ['ignore', 'ignore', 'pipe']});
let log = '';
browser.stderr.on('data', (d) => { log += d; if (process.env.VELOCITY_E2E_LOG) fs.appendFileSync(process.env.VELOCITY_E2E_LOG, d); });

async function check(name, fn) {
  console.error('>> ' + name);
  try {
    const detail = await fn();
    results.push({name, ok: true, detail});
  } catch (e) {
    results.push({name, ok: false, detail: e.message});
  }
}
const expect = (cond, msg) => { if (!cond) throw new Error(msg); };

let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  const load = async (url) => {
    await tab.go(url);
    await sleep(300);
    await until(async () => (await tab.eval('document.readyState')) === 'complete',
                20000, `load of ${url}`);
  };
  const settings = async (js) => {
    await load('chrome://settings/');
    await until(() => tab.eval(`!!document.getElementById('https_only')?.isConnected`),
                10000, 'settings page');
    await sleep(500);  // init() fills the controls
    return tab.eval(js);
  };

  // HTTPS-only -------------------------------------------------------------
  await check('HTTPS-only upgrades http to https', async () => {
    await tab.go('http://example.com/');
    const url = await until(async () => {
      const u = await tab.url();
      return u.startsWith('https://example.com') && u;
    }, 20000, 'https://example.com');
    return url;
  });
  await check('HTTPS-only warns for a site without https', async () => {
    // neverssl.com's servers occasionally answer over https after all; then
    // the upgrade (correctly) succeeds and there's nothing to warn about.
    // Retry until a visit really falls back to http.
    const httpsLoaded = () => tab.eval(
        `location.protocol === 'https:' && document.readyState === 'complete'`).catch(() => false);
    for (let attempt = 1; attempt <= 4; attempt++) {
      await tab.go('http://neverssl.com/');
      const u = await until(async () => {
        const u = await tab.url();
        return (u.includes('not-secure') || (u.startsWith('https://') && await httpsLoaded())) && u;
      }, 25000, 'warning page');
      if (u.includes('not-secure')) return attempt > 1 ? `${u} (attempt ${attempt})` : u;
      console.error(`   - site answered over https (${u}); retrying`);
      await tab.go('about:blank');
      await sleep(500);
    }
    throw new Error('neverssl.com kept serving https');
  });
  await check('"Continue to site" opens the http page and remembers it', async () => {
    await until(() => tab.eval(`!!document.getElementById('proceed')`), 5000, 'button');
    await tab.eval(`document.getElementById('proceed').click()`);
    // neverssl.com hops to random subdomains of itself.
    await until(async () => /^http:\/\/([a-z0-9-]+\.)?neverssl\.com/.test(await tab.url()),
                20000, 'http://*.neverssl.com');
    await tab.go('about:blank');
    await sleep(300);
    await tab.go('http://neverssl.com/');
    await sleep(4000);
    const u = await tab.url();
    // neverssl.com hops to random subdomains: the whole site is allowed.
    expect(/^http:\/\/([a-z0-9-]+\.)?neverssl\.com/.test(u), `second visit went to ${u}`);
    return 'allowed for the session';
  });
  await check('HTTPS-only gives up on an https attempt that hangs (3 s) and warns', async () => {
    const t0 = Date.now();
    await tab.go('http://hang.example/');
    const u = await until(async () => { const u = await tab.url(); return u.includes('not-secure') && u; },
                          15000, 'warning page');
    const ms = Date.now() - t0;
    expect(hanging.length > 0, 'the https attempt never connected');
    expect(ms >= 2800 && ms < 8000, `warning after ${ms} ms`);
    return `warning after ${(ms / 1000).toFixed(1)} s`;
  });
  await check('HTTPS-only leaves localhost alone', async () => {
    await load(`${LOCAL}/read.html`);
    const u = await tab.url();
    expect(u.startsWith('http://localhost'), u);
    return u;
  });

  // Third-party cookies ----------------------------------------------------
  await check('Third-party cookies blocked by default', async () => {
    await load(`${LOCAL}/third-party.html`);
    const r = await tab.eval('window.result');
    expect(r === 'blocked', `iframe says: ${r}`);
    return r;
  });
  await check('Turning blocking off in Settings applies immediately', async () => {
    await settings(`(() => { const b = document.getElementById('block_third_party_cookies');
                             b.click(); return b.checked; })()`);
    await sleep(800);
    await load(`${LOCAL}/third-party.html`);
    const r = await tab.eval('window.result');
    expect(r === 'stored', `iframe says: ${r}`);
    // Back on, and blocked again.
    await settings(`document.getElementById('block_third_party_cookies').click()`);
    await sleep(800);
    await load(`${LOCAL}/third-party.html`);
    const again = await tab.eval('window.result');
    expect(again === 'blocked', `after re-enabling: ${again}`);
    return 'off: stored, on again: blocked';
  });

  // Tracker blocking ------------------------------------------------------
  await check('Tracker list downloaded', async () => {
    const file = `${PROFILE}/Tracker Lists/easyprivacy.txt`;
    await until(() => fs.existsSync(file) && fs.statSync(file).size > 100000,
                60000, 'tracker list file');
    await sleep(2000);  // indexed and sent to page processes
    return `${Math.round(fs.statSync(file).size / 1024)} KB`;
  });
  await check('EasyList + uBlock Origin lists downloaded, indexed and cached', async () => {
    const dir = `${PROFILE}/Tracker Lists`;
    const lists = ['easylist', 'ublock-filters', 'ublock-privacy', 'ublock-badware',
                   'ublock-quick-fixes', 'ublock-unbreak'];
    await until(() => lists.every((l) => fs.existsSync(`${dir}/${l}.txt`)), 90000, 'all ad lists');
    // Built after the last download (rebuilds are coalesced).
    const m = await until(() => {
      const all = [...log.matchAll(/ad blocking: (\d+) URL rules, (\d+) hiding rules/g)];
      const last = all.at(-1);
      return last && fs.existsSync(`${dir}/ads.index`) &&
          fs.statSync(`${dir}/ads.index`).mtimeMs >= Math.max(...lists.map((l) => fs.statSync(`${dir}/${l}.txt`).mtimeMs)) && last;
    }, 60000, 'combined index');
    const urlRules = Number(m[1]), hiding = Number(m[2]);
    expect(urlRules > 20000 && hiding > 10000, `only ${urlRules} URL / ${hiding} hiding rules`);
    const kb = lists.reduce((t, l) => t + fs.statSync(`${dir}/${l}.txt`).size, 0) / 1024;
    return `${lists.length} lists (${Math.round(kb)} KB): ${urlRules} URL rules, ${hiding} hiding rules, ` +
           `${Math.round(fs.statSync(`${dir}/ads.index`).size / 1024)} KB index`;
  });
  await check('Google Analytics blocked on a third-party page', async () => {
    await load(`${LOCAL}/tracker.html`);
    const r = await tab.eval('window.result');
    // Blocked, or (with uBlock Origin's lists) replaced by a harmless
    // stand-in; never the real script.
    expect(r === 'blocked' || r === 'stand-in', `script ${r}`);
    return r;
  });
  await check('Synchronous loads (sync XHR, worker importScripts) work with tracker blocking on', async () => {
    await load(`${LOCAL}/sync.html`);
    // If the page's process dies the promise never settles: fail, don't hang.
    const r = await Promise.race([tab.eval('window.result'),
        sleep(15000).then(() => 'no answer in 15 s (page process died?)')]);
    expect(r === 'xhr 200, worker activated', r);
    return r;
  });

  await check('Tracker blocking off in Settings lets it load', async () => {
    // Ad blocking also covers analytics.js (stand-in), so turn both off.
    await settings(`['block_trackers', 'block_ads'].forEach((id) => document.getElementById(id).click())`);
    await sleep(800);
    await load(`${LOCAL}/tracker.html`);
    const r = await tab.eval('window.result');
    expect(r === 'loaded', `script ${r}`);
    await settings(`['block_trackers', 'block_ads'].forEach((id) => document.getElementById(id).click())`);
    return 'real script loads when both are off';
  });

  // Secure DNS ------------------------------------------------------------
  await check('Secure DNS: Strict + Cloudflare saved and pages still load', async () => {
    await settings(`(() => {
      const sel = document.getElementById('dns_provider');
      sel.value = 'cloudflare'; sel.dispatchEvent(new Event('change'));
      document.querySelector('input[name="dns_mode"][value="strict"]').click();
    })()`);
    await sleep(1500);
    const state = JSON.parse(fs.readFileSync(`${PROFILE}/Local State`, 'utf8'));
    const dns = state?.velocity?.dns;
    expect(dns?.mode === 'strict' && dns?.provider === 'cloudflare',
           `Local State has ${JSON.stringify(dns)}`);
    await tab.go('https://example.org/');
    await until(async () => (await tab.eval('document.title')).includes('Example'),
                20000, 'example.org over strict DoH');
    return 'strict/cloudflare, example.org loaded';
  });

  // Fingerprinting --------------------------------------------------------
  await check('Client hints look like Chromium, without the kernel build', async () => {
    await load(`${LOCAL}/read.html`);
    const h = JSON.parse(await tab.eval(`navigator.userAgentData
        .getHighEntropyValues(['platformVersion', 'fullVersionList', 'architecture'])
        .then((v) => JSON.stringify(v))`));
    const brands = h.fullVersionList.map((b) => b.brand).join(', ');
    expect(h.platform === 'Linux', `platform ${h.platform}`);
    expect(h.platformVersion === '', `platformVersion "${h.platformVersion}"`);
    expect(brands.includes('Chromium'), `brands ${brands}`);
    return `${brands}; platformVersion ""; ${h.architecture}`;
  });
  await check('WebRTC hides local interfaces; off restores them', async () => {
    await load(`${LOCAL}/webrtc.html`);
    const on = await tab.eval('window.result');
    expect(on === 0, `${on} host candidates with the setting on`);
    await settings(`document.getElementById('reduce_fingerprinting').click()`);
    await sleep(800);
    await load(`${LOCAL}/webrtc.html`);
    const off = await tab.eval('window.result');
    expect(off > 0, `${off} host candidates with the setting off`);
    await settings(`document.getElementById('reduce_fingerprinting').click()`);
    return `host candidates: on ${on}, off ${off}`;
  });

  // Site data page --------------------------------------------------------
  await check('Site data page lists a site and removes its data', async () => {
    await load(`${LOCAL}/store.html`);
    await tab.eval('window.result');
    await load('chrome://site-data/');
    const listed = await until(() => tab.eval(
        `[...document.querySelectorAll('.site')].map((e) => e.textContent).join(',')`),
        15000, 'site list');
    expect(listed.includes('localhost'), `listed: ${listed}`);
    // Two clicks (arm, then confirm) on localhost's Remove.
    const click = `[...document.querySelectorAll('.row')]
        .find((r) => r.querySelector('.site').textContent === 'localhost')
        .querySelector('button').click()`;
    await tab.eval(click);
    await tab.eval(click);
    await until(async () => !(await tab.eval(
        `[...document.querySelectorAll('.site')].some((e) => e.textContent === 'localhost')`)),
        15000, 'localhost gone from the list');
    await load(`${LOCAL}/read.html`);
    const left = await tab.eval('window.result');
    expect(left === '', `still there: ${left}`);
    return `listed [${listed}], removed, cookie and storage gone`;
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  cdp?.close();
  browser.kill('SIGTERM');
  await sleep(1500);
  server.close();
  for (const sock of hanging) sock.destroy();
  hangServer.close();
}

const crashed = /FATAL|Check failed/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
