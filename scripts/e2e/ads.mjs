// End-to-end checks for ad blocking (EasyList). Run via
// scripts/e2e/run.sh ads (hidden KWin session, throwaway profile).
// The profile is seeded with a small EasyList-format list (plus filler
// rules to pass the "real list" size check) dated now, so nothing is
// downloaded and the results don't depend on the live list.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const LISTS = path.join(PROFILE, 'Tracker Lists');
const results = [];
const PNG = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==', 'base64');

const rules = [
  '[Adblock Plus 2.0]',
  '! Title: VELOCITY e2e list',
  '||adserver.localhost^',
  '@@||adserver.localhost^*/allowed/',  // ^* : the test server has a port
  '/banner/*$image',
  '||adframe.localhost^$subdocument',
  '##.ad-banner',
  '###sponsor-box',
  'news.localhost##.news-ad',
  'shop.localhost#@#.ad-banner',
  '@@||plain.localhost^$ghide',
  'news.localhost##+js(aopr, adsbygoogle)',
  'news.localhost##+js(set, ads.enabled, false)',
  'news.localhost##+js(json-prune, playerAds adPlacements)',
  'news.localhost##+js(nowoif)',
  'news.localhost##+js(trusted-set-constant, trustedProbe, 1)',  // never run
  // $redirect: blocked ad resources replaced by harmless stand-ins.
  '||adserver.localhost^*/tag/gpt.js$script,redirect=googletagservices.com/gpt.js:5',
  '||adserver.localhost^*/px.gif$image,redirect-rule=1x1.gif',
  '@@||adserver.localhost^*/px.gif$image,redirect-rule,domain=shop.localhost',
  // Procedural cosmetic filters.
  'news.localhost,shop.localhost##.post:has-text(Sponsored)',
  'shop.localhost#@#.post:has-text(Sponsored)',
  'news.localhost##.label:has-text(/promoted/i):upward(2)',
  'news.localhost##.zap:remove()',
  'news.localhost##.dim:style(opacity: 0.25 !important)',
  'news.localhost##.box:has(> .badge:has-text(AD))',
  'news.localhost##.x:style(background: url(http://evil.localhost/t.png))',  // refused
];
for (let i = 0; i < 6000; i++) rules.push(`||filler${i}.invalid^`);
fs.mkdirSync(LISTS, {recursive: true});
fs.writeFileSync(path.join(LISTS, 'easylist.txt'), rules.join('\n') + '\n');
// uBlock Origin's lists: present and fresh, so nothing is downloaded.
for (const name of ['filters', 'privacy', 'badware', 'quick-fixes', 'unbreak']) {
  fs.writeFileSync(path.join(LISTS, `ublock-${name}.txt`),
                   `! Title: uBlock ${name} (e2e placeholder)\n` + '! padding\n'.repeat(60));
}
const INDEX = path.join(LISTS, 'ads.index');

let port;
const url = (host, p) => `http://${host}.localhost:${port}${p}`;
const hits = [];  // request paths the server saw
const server = http.createServer((req, res) => {
  const p = req.url.split('?')[0];
  hits.push(`${req.headers.host.split('.')[0]}${p}`);
  if (p === '/redirect.html') {
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<!doctype html><title>redirects</title>
      <script src="${url('adserver', '/tag/gpt.js')}"></script>
      <script>
        window.result = {gpt: typeof googletag === 'object' && googletag.apiReady === true};
        let ran = false;
        try { googletag.cmd.push(() => { ran = true; }); } catch (e) {}
        result.cmd = ran;
        try { result.slot = typeof googletag.defineSlot('/1/x', [300, 250], 'd')
                  .addService(googletag.pubads()).setTargeting('a', 'b') === 'object'; }
        catch (e) { result.slot = String(e); }
      </script>
      <img src="${url('adserver', '/px.gif')}" onload="result.px = 'loaded'"
           onerror="result.px = 'blocked'">`);
    return;
  }
  if (p === '/proc.html') {
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<!doctype html><title>procedural</title>
      <div class="post" id="p1">Sponsored · buy now</div>
      <div class="post" id="p2">Real news</div>
      <div class="card" id="c1"><div><span class="label">PROMOTED</span></div></div>
      <div class="card" id="c2"><div><span class="label">Story</span></div></div>
      <div class="zap" id="z">remove me</div>
      <div class="dim" id="d">dim me</div>
      <div class="x" id="x">x</div>
      <div class="box" id="b1"><span class="badge">AD</span></div>
      <div class="box" id="b2"><span><span class="badge">AD</span></span></div>
      <script>
        setTimeout(() => document.body.insertAdjacentHTML('beforeend',
            '<div class="post" id="p3">Sponsored, added later</div>'), 1000);
        window.shown = (id) => { const e = document.getElementById(id);
          return e ? getComputedStyle(e).display !== 'none' : null; };
      </script>`);
    return;
  }
  if (p.endsWith('.png')) { res.writeHead(200, {'content-type': 'image/png'}); res.end(PNG); return; }
  if (p.endsWith('.js')) {
    res.writeHead(200, {'content-type': 'text/javascript'});
    res.end('window.scriptRan = true;');
    return;
  }
  if (p === '/frame.html') { res.writeHead(200, {'content-type': 'text/html'}); res.end('<p>frame</p>'); return; }
  if (p === '/script.html') {
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<!doctype html><title>scriptlets</title><script>
      window.result = {};
      try { window.adsbygoogle; result.aopr = 'read'; } catch (e) { result.aopr = 'aborted'; }
      window.ads = {enabled: true};
      result.set = String(window.ads.enabled);
      result.prune = JSON.stringify(JSON.parse('{"playerAds":[1],"adPlacements":2,"video":"ok"}'));
      result.open = window.open('about:blank') === null ? 'blocked' : 'opened';
      result.trusted = String(window.trustedProbe);
      result.native = Function.prototype.toString.call(JSON.parse);
    </script>`);
    return;
  }
  if (p === '/hide.html') {
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<!doctype html><title>hide</title>
      <div class="ad-banner" id="a">ad</div><div id="sponsor-box">sponsor</div>
      <div class="news-ad" id="n">site ad</div><div class="article" id="keep">story</div>
      <script>
        setTimeout(() => document.body.insertAdjacentHTML('beforeend',
            '<div class="ad-banner" id="late">late ad</div>'), 1500);
        window.shown = (id) => { const e = document.getElementById(id);
          return e ? getComputedStyle(e).display !== 'none' : null; };
        window.sheets = () => document.styleSheets.length;
      </script>`);
    return;
  }
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(`<!doctype html><title>page</title><script>
    const img = (src) => new Promise((r) => {
      const i = new Image();
      i.onload = () => r('loaded'); i.onerror = () => r('blocked');
      i.src = src + '?' + Math.random();
    });
    const script = (src) => new Promise((r) => {
      const s = document.createElement('script');
      s.onload = () => r('loaded'); s.onerror = () => r('blocked');
      s.src = src + '?' + Math.random();
      document.head.append(s);
    });
    window.checks = () => Promise.all([
      img('${url('adserver', '/ad.png')}'),
      img('${url('adserver', '/allowed/ok.png')}'),
      img('/banner/top.png'),
      script('/banner/lib.js'),
      img('${url('cdn', '/photo.png')}'),
      fetch('${url('adserver', '/ad.png')}', {mode: 'no-cors'}).then(() => 'loaded', () => 'blocked'),
    ]);
    window.frame = () => new Promise((r) => {
      const f = document.createElement('iframe');
      f.src = '${url('adframe', '/frame.html')}';
      f.style.cssText = 'width:300px;height:250px';
      document.body.append(f);
      setTimeout(() => r(f.offsetHeight + 'x' + f.offsetWidth), 2500);
    });
  </script><body></body>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
port = server.address().port;

let browser;
let log = '';
function launch() {
  browser = spawn(BIN, [
    `--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
    '--no-first-run', 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe']});
  browser.stderr.on('data', (d) => { log += d; });
}
launch();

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
  let tab = await attachPage(cdp);
  const page = async (site = 'news') => {
    await tab.go(url(site, '/'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 20000, 'page');
  };
  const run = async () => {
    await page();
    return tab.eval('window.checks()');
  };
  const settings = async (js) => {
    await tab.go('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('block_ads')`), 10000, 'settings');
    await sleep(500);
    return tab.eval(js);
  };

  await check('Ad lists loaded and their index cached', async () => {
    await until(() => fs.existsSync(INDEX), 15000, 'index cache');
    const head = fs.readFileSync(INDEX).subarray(0, 4).toString('latin1');
    expect(head === 'VAD4', `cache header ${JSON.stringify(head)}`);
    expect(/ad blocking: \d+ URL rules, [1-9]\d* hiding rules/.test(log), 'no hiding rules logged');
    const m = /(\d+) scriptlet\/procedural rules, (\d+) redirect rules/.exec(log);
    expect(m && Number(m[2]) === 2, `redirect rules: ${m?.[0]}`);
    return `${Math.round(fs.statSync(INDEX).size / 1024)} KB index`;
  });

  await check('Ads blocked; @@ exception, other images and non-image /banner/ load', async () => {
    const r = await until(async () => { const x = await run(); return x[0] === 'blocked' && x; },
                          10000, 'ad blocked');
    const [ad, allowed, banner, bannerJs, cdn, xhr] = r;
    expect(allowed === 'loaded', `@@ exception ${allowed}`);
    expect(banner === 'blocked', `/banner/ image ${banner}`);
    expect(bannerJs === 'loaded', `/banner/ script (rule is $image) ${bannerJs}`);
    expect(cdn === 'loaded', `ordinary image ${cdn}`);
    expect(xhr === 'blocked', `fetch to ad server ${xhr}`);
    return r.join(', ');
  });

  await check('Ad iframe is blocked and collapsed', async () => {
    await page();
    const size = await tab.eval('window.frame()');
    expect(size === '0x0', `iframe ${size}`);
    return `iframe ${size}`;
  });

  const hidePage = async (site) => {
    await tab.go(url(site, '/hide.html'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 20000, 'hide page');
  };
  await check('Element hiding: generic and site rules hide; other content stays', async () => {
    await hidePage('news');
    const r = await until(async () => {
      const x = await tab.eval(`['a', 'sponsor-box', 'n', 'keep'].map(shown)`);
      return x[0] === false && x;
    }, 5000, 'hidden');
    expect(r.join() === 'false,false,false,true', `shown: ${r}`);
    return 'generic .ad-banner, #sponsor-box and news-only .news-ad hidden; article shown';
  });
  await check('Ads added later by scripts are hidden too; the page can\'t see the rules', async () => {
    const late = await until(async () => (await tab.eval(`shown('late')`)) === false, 8000, 'late ad hidden');
    const sheets = await tab.eval('sheets()');
    expect(sheets === 0, `page sees ${sheets} stylesheets`);
    return 'late ad hidden; document.styleSheets is empty';
  });
  await check('Exceptions: #@# on one site, $ghide on another', async () => {
    await hidePage('shop');
    await sleep(2500);
    const shop = await tab.eval(`['a', 'sponsor-box'].map(shown)`);
    expect(shop.join() === 'true,false', `shop: ${shop}`);
    await hidePage('plain');
    await sleep(2500);
    const plain = await tab.eval(`['a', 'sponsor-box', 'n'].map(shown)`);
    expect(plain.join() === 'true,true,true', `plain: ${plain}`);
    return 'shop: .ad-banner allowed, #sponsor-box hidden; plain: no generic hiding';
  });

  await check('Scriptlets run on their site before page scripts; trusted ones never', async () => {
    await tab.go(url('news', '/script.html'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'script page');
    const r = await tab.eval('window.result');
    expect(r.aopr === 'aborted', `aopr: ${r.aopr}`);
    expect(r.set === 'false', `set-constant: ${r.set}`);
    expect(r.prune === '{"video":"ok"}', `json-prune: ${r.prune}`);
    expect(r.open === 'blocked', `nowoif: ${r.open}`);
    expect(r.trusted === 'undefined', `trusted scriptlet ran: ${r.trusted}`);
    expect(/\[native code\]/.test(r.native), `JSON.parse source: ${r.native}`);
    await tab.go(url('other', '/script.html'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'other page');
    const o = await tab.eval('window.result');
    expect(o.aopr === 'read' && o.set === 'true' && o.prune.includes('playerAds'),
           `other site affected: ${JSON.stringify(o)}`);
    return 'aopr, set, json-prune, nowoif on news; trusted-* ignored; other site untouched';
  });

  await check('$redirect: ad script and pixel replaced by stand-ins, never fetched', async () => {
    hits.length = 0;
    await tab.go(url('news', '/redirect.html'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'redirect page');
    const r = await until(async () => { const x = await tab.eval('window.result'); return x.px && x; },
                          5000, 'pixel');
    expect(r.gpt === true && r.cmd === true && r.slot === true, `gpt stand-in: ${JSON.stringify(r)}`);
    expect(r.px === 'loaded', `pixel: ${r.px}`);
    const leaked = hits.filter((h) => h.startsWith('adserver'));
    expect(!leaked.length, `ad server was contacted: ${leaked}`);
    return 'googletag API works (cmd queue, slots); 1x1 pixel loads; no request reached the ad server';
  });
  await check('@@...$redirect-rule: still blocked, no stand-in', async () => {
    await tab.go(url('shop', '/redirect.html'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'shop redirect page');
    const r = await until(async () => { const x = await tab.eval('window.result'); return x.px && x; },
                          5000, 'pixel');
    expect(r.px === 'blocked', `pixel on shop: ${r.px}`);
    return 'pixel blocked on shop.localhost';
  });

  await check('Procedural filters: has-text, upward, has, remove, style; late content too', async () => {
    await tab.go(url('news', '/proc.html'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'proc page');
    const r = await until(async () => {
      const x = await tab.eval(`['p1', 'p2', 'c1', 'c2', 'z', 'b1', 'b2', 'p3', 'x'].map(shown)`);
      return x[7] === false && x;
    }, 6000, 'late post hidden');
    expect(r.join() === 'false,true,false,true,,false,true,false,true', `shown: ${r}`);
    const opacity = await tab.eval(`getComputedStyle(document.getElementById('d')).opacity`);
    expect(opacity === '0.25', `:style opacity ${opacity}`);
    const bg = await tab.eval(`getComputedStyle(document.getElementById('x')).backgroundImage`);
    expect(bg === 'none', `:style url() applied: ${bg}`);
    await tab.go(url('shop', '/proc.html'));
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'shop proc page');
    await sleep(2000);
    const shop = await tab.eval(`['p1', 'p3'].map(shown)`);
    expect(shop.join() === 'true,true', `#@# exception on shop: ${shop}`);
    return 'sponsored/promoted/AD-badge cards hidden, plain ones kept; removed; dimmed; url() refused; #@# works';
  });

  await check('Settings shows "Block ads" on; off lets ads and frames load', async () => {
    const on = await settings(`document.getElementById('block_ads').checked`);
    expect(on === true, 'not on by default');
    await settings(`(() => { const b = document.getElementById('block_ads'); b.click(); return b.checked; })()`);
    await sleep(500);
    const r = await run();
    expect(r[0] === 'loaded' && r[2] === 'loaded', `still blocked: ${r}`);
    const size = await tab.eval('window.frame()');
    expect(size !== '0x0', `iframe still collapsed: ${size}`);
    await hidePage('news');
    await sleep(2500);
    const shown = await tab.eval(`['a', 'n'].map(shown)`);
    expect(shown.join() === 'true,true', `hiding still on: ${shown}`);
    await settings(`document.getElementById('block_ads').click()`);
    await sleep(500);
    const again = await run();
    expect(again[0] === 'blocked', `on again: ${again}`);
    return 'off: ads, frame and hidden elements back; on again: blocked';
  });

  await check('Restart uses the cached index (and still blocks)', async () => {
    const before = fs.statSync(INDEX).mtimeMs;
    cdp.close();
    browser.kill('SIGTERM');
    await new Promise((r) => browser.once('exit', r));
    fs.rmSync(path.join(PROFILE, 'DevToolsActivePort'), {force: true});
    launch();
    cdp = await connect(PROFILE);
    tab = await attachPage(cdp);
    const r = await until(async () => { const x = await run(); return x[0] === 'blocked' && x; },
                          15000, 'blocked after restart');
    const after = fs.statSync(INDEX).mtimeMs;
    expect(after === before, 'index was rebuilt');
    return 'blocked, index reused';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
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
