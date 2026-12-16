// End-to-end checks for privacy levels and automatic data cleanup. Run via
// scripts/e2e/run.sh privacy (hidden KWin session, throwaway profile).
// VELOCITY is restarted several times on the same profile.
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

let port;
// Downloads go to $HOME/Downloads: a throwaway home keeps them out of yours.
const HOME = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-home-'));
const server = http.createServer((req, res) => {
  if (req.url.startsWith('/file.txt')) {
    res.writeHead(200, {'content-type': 'text/plain',
                        'content-disposition': 'attachment; filename="report.txt"'});
    res.end('downloaded file\n');
    return;
  }
  if (req.url.startsWith('/missing')) {
    res.writeHead(404, {'content-type': 'text/html'});
    res.end('<!doctype html><title>not found</title><p>404');
    return;
  }
  if (req.url.startsWith('/links')) {  // one big link to a.localhost/target
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<!doctype html><title>links</title><style>body{margin:0}
      a{display:block;width:300px;height:60px;background:rgb(255,0,0)}
      a:visited{background:rgb(0,0,255)}</style>
      <a id="l" href="http://a.localhost:${port}/target">target</a>`);
    return;
  }
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(`<!doctype html><title>site ${req.url}</title><p>site</p>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
port = server.address().port;
const SITE = `http://site.localhost:${port}`;

let browser, cdp, tab, log = '';
async function start() {
  fs.rmSync(path.join(PROFILE, 'DevToolsActivePort'), {force: true});
  browser = spawn(BIN, [`--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
                        '--no-first-run'], {stdio: ['ignore', 'ignore', 'pipe'],
                                            env: {...process.env, HOME}});
  browser.stderr.on('data', (d) => { log += d; if (process.env.VELOCITY_E2E_LOG) fs.appendFileSync(process.env.VELOCITY_E2E_LOG, d); });
  cdp = await connect(PROFILE);
  tab = await until(async () => attachPage(cdp), 10000, 'a tab');
}
async function stop(signal = 'SIGTERM') {
  try { cdp.close(); } catch {}
  const exited = new Promise((r) => browser.once('exit', r));
  const t0 = Date.now();
  browser.kill(signal);
  const r = await Promise.race([exited.then(() => 'exited'), sleep(15000).then(() => 'still running')]);
  console.error(`   (stop ${signal}: ${r} after ${Date.now() - t0} ms)`);
  if (r !== 'exited') { browser.kill('SIGKILL'); await exited; }
}
const ready = () => until(async () => (await tab.eval('document.readyState')) === 'complete', 15000, 'load');
async function settings() {
  await tab.go('chrome://settings/#privacy');
  await until(() => tab.eval(`!!document.querySelector('input[name="privacy_level"]')`), 10000, 'settings');
  await sleep(400);
}
const get = () => tab.eval(`send('get')`);
async function visitAndStore() {
  await tab.go(`${SITE}/store`);
  await ready();
  await tab.eval(`document.cookie = 'sid=SecretValue7731; max-age=86400; path=/';
                  localStorage.setItem('k', 'v'); true`);
}
// Downloads a small file and waits until it's complete in the list.
async function download() {
  await tab.go('chrome://downloads/');
  await ready();
  await tab.eval(`location.href = '${SITE}/file.txt'; true`).catch(() => {});
  await sleep(500);
  await tab.go('chrome://downloads/');
  await ready();
  return until(async () => {
    const l = await tab.eval(`send('list')`);
    return l.find((d) => d.name === 'report.txt' && d.state === 'complete');
  }, 10000, 'download complete');
}
async function downloads() {
  await tab.go('chrome://downloads/');
  await ready();
  await sleep(1000);  // the saved list loads from disk after start
  return (await tab.eval(`send('list')`)).filter((d) => d.name.startsWith('report'));
}
async function stored() {
  await tab.go(`${SITE}/check`);
  await ready();
  return tab.eval(`({cookie: document.cookie.includes('sid=SecretValue7731'), storage: localStorage.getItem('k') === 'v'})`);
}
async function historyHas(fragment) {
  await tab.go('chrome://history/');
  await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'history');
  await sleep(300);
  const items = await tab.eval(`send('query', '', 0)`);
  return items.some((i) => (i.url || '').includes(fragment));
}

async function check(name, fn) {
  console.error('>> ' + name);
  try {
    results.push({name, ok: true, detail: await fn()});
  } catch (e) {
    results.push({name, ok: false, detail: e.message});
  }
  const r = results.at(-1);
  console.error(`   ${r.ok ? 'ok' : 'FAILED'}: ${r.detail}`);
}
const step = (m) => console.error('   - ' + m);
const expect = (cond, msg) => { if (!cond) throw new Error(msg); };

try {
  await start();

  await check('New profiles start at Standard', async () => {
    await settings();
    const s = await get();
    expect(s.privacy_level === 'standard', `level ${s.privacy_level}`);
    return s.privacy_level;
  });

  await check('Strict applies its bundle (encrypted DNS, permission defaults, cache cleanup)', async () => {
    await tab.eval(`document.querySelector('input[name="privacy_level"][value="strict"]').click()`);
    await sleep(1500);
    await settings();
    const s = await get();
    expect(s.privacy_level === 'strict', `level ${s.privacy_level}`);
    expect(s.dns_mode === 'strict', `dns ${s.dns_mode}`);
    expect(s.clear_cache_on_exit && !s.clear_cookies_on_exit, 'cleanup choices');
    const perms = await tab.eval(`send('sitePermissions')`);
    expect(perms.defaults.location === 'block' && perms.defaults.notifications === 'block' &&
           perms.defaults.camera === 'ask', `defaults ${JSON.stringify(perms.defaults)}`);
    const checked = await tab.eval(`document.querySelector('input[name="privacy_level"]:checked').value`);
    expect(checked === 'strict', `radio ${checked}`);
    return 'dns strict; location/notifications blocked, camera asks; cache cleared on exit';
  });

  await check('Changing one option shows Custom; changing it back shows the level again', async () => {
    await tab.eval(`document.getElementById('block_ads').click()`);
    await sleep(800);
    const custom = await tab.eval(`document.querySelector('input[name="privacy_level"]:checked')?.value`);
    const note = await tab.eval(`!document.getElementById('privacy-level-note').hidden`);
    expect(custom === 'custom' && note, `after change: ${custom}, note ${note}`);
    await tab.eval(`document.getElementById('block_ads').click()`);
    await sleep(800);
    const back = await tab.eval(`document.querySelector('input[name="privacy_level"]:checked')?.value`);
    expect(back === 'strict', `after undo: ${back}`);
    return 'custom, then strict';
  });

  await check('Standard puts everything back', async () => {
    await tab.eval(`document.querySelector('input[name="privacy_level"][value="standard"]').click()`);
    await sleep(1500);
    await settings();
    const s = await get();
    const perms = await tab.eval(`send('sitePermissions')`);
    expect(s.privacy_level === 'standard' && s.dns_mode === 'automatic' &&
           perms.defaults.location === 'ask' && !s.clear_cache_on_exit, JSON.stringify({
             level: s.privacy_level, dns: s.dns_mode, loc: perms.defaults.location}));
    return 'standard';
  });

  await check('Without cleanup, cookies, storage, history and tabs survive a restart', async () => {
    await download();
    await visitAndStore();
    await sleep(500);
    await stop();
    await start();
    // Restored tabs load after start: wait for one with the site.
    const where = await until(async () => {
      const {targetInfos} = await cdp.send('Target.getTargets');
      return targetInfos.find((t) => t.type === 'page' && t.url.startsWith(SITE))?.url;
    }, 8000, 'restored tab').catch(() => 'none');
    const s = await stored();
    expect(s.cookie && s.storage, `lost: ${JSON.stringify(s)}`);
    expect(await historyHas('/store'), 'history lost');
    expect(where.startsWith(SITE), `tab not restored: ${where}`);
    const dl = await downloads();
    expect(dl.length === 1 && dl[0].state === 'complete', `download list after restart: ${JSON.stringify(dl)}`);
    const found = fs.readdirSync(PROFILE, {recursive: true}).filter((f) => path.basename(String(f)) === 'Cookies');
    const db = path.join(PROFILE, String(found[0] ?? 'missing'));
    expect(found.length, 'no Cookies database on disk');
    const mode = (fs.statSync(db).mode & 0o777).toString(8);
    expect(mode === '600', `Cookies file mode ${mode}`);
    expect(!fs.readFileSync(db).includes('SecretValue7731'), 'cookie value stored in plaintext');
    return `all kept, tab + download list restored; ${path.relative(PROFILE, db)} ${mode}, value encrypted`;
  });

  await check('Clear cookies + history on close: gone after restart (tabs not restored)', async () => {
    await settings();
    for (const id of ['clear_cookies_on_exit', 'clear_history_on_exit'])
      await tab.eval(`document.getElementById('${id}').click()`);
    await sleep(600);
    const s0 = await get();
    expect(s0.privacy_level === 'custom', `level ${s0.privacy_level}`);
    await visitAndStore();
    await sleep(500);
    await stop();
    await start();
    await sleep(2000);
    const {targetInfos} = await cdp.send('Target.getTargets');
    const restored = targetInfos.find((t) => t.type === 'page' && t.url.startsWith(SITE));
    expect(!restored, `tab restored despite history cleanup: ${restored?.url}`);
    const s = await stored();
    expect(!s.cookie && !s.storage, `kept: ${JSON.stringify(s)}`);
    expect(!(await historyHas('/store')), 'history kept');
    return 'cookies, storage and history gone; new tab at start';
  });

  await check('A crash before cleanup is caught up at the next start', async () => {
    // Turn cleanup off, store data, close normally (so it's on disk).
    await settings();
    for (const id of ['clear_cookies_on_exit', 'clear_history_on_exit'])
      await tab.eval(`document.getElementById('${id}').click()`);
    await sleep(600);
    await visitAndStore();
    await sleep(500);
    await stop();
    await start();
    expect((await stored()).cookie, 'setup: cookie not kept');
    // Now turn cookie cleanup on and crash instead of closing.
    await settings();
    await tab.eval(`document.getElementById('clear_cookies_on_exit').click()`);
    await sleep(1500);  // the "cleanup pending" mark is written
    step('kill -9');
    await stop('SIGKILL');
    step('restart');
    await start();
    step('started');
    await until(() => /finishing the cleanup from last time/.test(log), 10000, 'startup cleanup');
    step('cleanup logged');
    await sleep(1000);
    const s = await stored();
    expect(!s.cookie && !s.storage, `kept after crash: ${JSON.stringify(s)}`);
    return 'killed with -9; cleaned at next start';
  });

  // The link's real on-screen color (pages themselves can't read :visited).
  async function linkColor() {
    // A capture waits for a new frame: make sure this tab is the one drawn.
    await cdp.send('Page.bringToFront', {}, tab.sessionId).catch(() => {});
    await sleep(300);
    const shot = await Promise.race([
      cdp.send('Page.captureScreenshot',
               {format: 'png', clip: {x: 150, y: 30, width: 1, height: 1, scale: 1}}, tab.sessionId),
      sleep(5000).then(() => null)]);
    if (!shot) throw new Error('screenshot timed out');
    const {data} = shot;
    return tab.eval(`new Promise((r) => { const i = new Image(); i.onload = () => {
      const c = document.createElement('canvas'); c.width = c.height = 1;
      const g = c.getContext('2d'); g.drawImage(i, 0, 0);
      const [R, G, B] = g.getImageData(0, 0, 1, 1).data; r(B > 200 && R < 60 ? 'visited' : R > 200 && B < 60 ? 'unvisited' : 'rgb ' + R + ',' + G + ',' + B); };
      i.src = 'data:image/png;base64,${data}'; })`);
  }
  await check('Visited links are colored, only on the site you visited them from', async () => {
    const A = `http://a.localhost:${port}`, C = `http://c.localhost:${port}`;
    await tab.go(`${A}/links`);
    await ready();
    expect(await linkColor() === 'unvisited', 'link shown as visited before visiting');
    await tab.eval(`document.getElementById('l').click()`);
    await until(async () => (await tab.eval('location.pathname')) === '/target', 8000, 'target');
    await tab.go(`${A}/links`);
    await ready();
    const same = await until(async () => { const c = await linkColor(); return c === 'visited' && c; }, 8000, 'visited color')
        .catch(async () => linkColor());
    expect(same === 'visited', `on a.localhost: ${same}`);
    await tab.go(`${C}/links`);
    await ready();
    await sleep(500);
    const other = await linkColor();
    expect(other === 'unvisited', `on c.localhost the same link is ${other} (history leak)`);
    return 'visited on a.localhost; unvisited on c.localhost (partitioned)';
  });

  await check('A page that answers 404 is recorded without crashing (hidden from suggestions)', async () => {
    await tab.go(`${SITE}/missing`);
    await ready();
    await sleep(1500);  // the history write happens off the UI thread
    expect(!/Check failed|FATAL/.test(log), 'browser crashed: ' + (log.match(/.*(Check failed|FATAL).*/) || [''])[0]);
    expect(await tab.eval('document.title') === 'not found', 'page not shown');
    return 'loaded, browser still running';
  });

  await check('Maximum: shows its level and clears everything on close', async () => {
    await settings();
    await tab.eval(`document.querySelector('input[name="privacy_level"][value="maximum"]').click()`);
    await sleep(1500);
    await settings();
    const s = await get();
    expect(s.privacy_level === 'maximum' && s.clear_cookies_on_exit && s.clear_history_on_exit &&
           s.clear_cache_on_exit && s.clear_downloads_on_exit, JSON.stringify(s.privacy_level));
    await download();
    await visitAndStore();
    await stop();
    await start();
    const st = await stored();
    expect(!st.cookie && !(await historyHas('/store')), 'data kept under Maximum');
    const dl = await downloads();
    expect(dl.length === 0, `download list kept under Maximum: ${dl.length}`);
    await settings();
    await tab.eval(`document.querySelector('input[name="privacy_level"][value="standard"]').click()`);
    await sleep(1000);
    return 'maximum; data gone after restart';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { await stop(); } catch {}
  fs.rmSync(HOME, {recursive: true, force: true});
  server.close();
}

const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
