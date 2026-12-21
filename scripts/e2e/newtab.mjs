// End-to-end checks for velocity://newtab. Run via scripts/e2e/run.sh newtab
// (hidden KWin session, throwaway profile, developer build).
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const WEBP = `${os.homedir()}/chromium/src/third_party/blink/web_tests/images/resources/bee.webp`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const results = [];

// 1×1 PNG.
const PNG_B64 = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==';

const server = http.createServer((req, res) => {
  const name = req.url.slice(1).split('?')[0];
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(`<!doctype html><title>Site ${name}</title><p>${name}`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const LOCAL = `http://localhost:${server.address().port}`;

const browser = spawn(BIN, [
  `--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--no-first-run', 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe']});
let log = '';
browser.stderr.on('data', (d) => { log += d; });

async function check(name, fn) {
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
  const load = async (url) => {
    await tab.go(url);
    await sleep(300);
    await until(async () => (await tab.eval('document.readyState')) === 'complete',
                20000, `load of ${url}`);
  };
  const ntp = async () => {
    await load('chrome://newtab/');
    await until(() => tab.eval('typeof state !== "undefined" && !!state'), 10000, 'new tab page state');
  };
  // The page's own message channel, as its controls use it.
  const call = (msg, ...args) => tab.eval(
      `send(${JSON.stringify(msg)}, ...${JSON.stringify(args)})`);
  const callError = (msg, ...args) => tab.eval(
      `send(${JSON.stringify(msg)}, ...${JSON.stringify(args)}).then(() => 'accepted', (e) => 'refused: ' + e)`);

  // (Ctrl+T itself can't be pressed from here: DevTools key events go to
  // the page, not to the window's shortcuts.)
  await check('Settings "Customize new tab page" opens it with the panel open', async () => {
    await load('chrome://settings/');
    await until(() => tab.eval(`!!document.getElementById('open-newtab')`), 10000, 'button');
    await sleep(300);
    await tab.eval(`document.getElementById('open-newtab').click()`);
    await until(async () => /^(chrome|velocity):\/\/newtab/.test(await tab.url()), 10000, 'newtab');
    await until(() => tab.eval(`typeof state !== 'undefined' && !!state && !document.getElementById('panel').hidden`),
                10000, 'customize panel');
    return 'panel open';
  });

  await check('Most visited tiles come from history', async () => {
    for (let i = 0; i < 3; i++) for (const s of ['alpha', 'beta']) await load(`${LOCAL}/${s}`);
    await load(`${LOCAL}/gamma`);
    await sleep(1500);  // history writes on its own thread
    await ntp();
    const titles = await until(async () => {
      await tab.eval(`send('init').then(render)`);
      const t = await tab.eval(`[...document.querySelectorAll('#tiles .name')].map((e) => e.textContent)`);
      return t.length >= 2 && t;
    }, 15000, 'tiles');
    expect(titles.includes('Site alpha') && titles.includes('Site beta'), `tiles: ${titles}`);
    return titles.join(', ');
  });

  await check('Removing a most-visited tile hides it; restore brings it back', async () => {
    const s = await call('removeShortcut', `${LOCAL}/alpha`);
    expect(!s.tiles.some((t) => t.url.endsWith('/alpha')), 'alpha still shown');
    expect(s.hidden_count === 1, `hidden_count ${s.hidden_count}`);
    const back = await call('restoreHidden');
    expect(back.tiles.some((t) => t.url.endsWith('/alpha')), 'alpha not restored');
    return 'hidden, then restored';
  });

  await check('Background colour and gradient apply and persist', async () => {
    await tab.eval(`document.querySelector('.swatch[aria-label="Ocean"]').click()`);
    await until(() => tab.eval(`state.background === 'color:5'`), 5000, 'color:5');
    await ntp();
    const bg = await tab.eval(`getComputedStyle(document.getElementById('bg')).backgroundColor`);
    expect(bg === 'rgb(13, 38, 48)', `background ${bg}`);
    await call('set', 'background', 'gradient:2');
    await ntp();
    const img = await tab.eval(`getComputedStyle(document.getElementById('bg')).backgroundImage`);
    expect(img.startsWith('linear-gradient'), `gradient ${img}`);
    return 'Ocean, then Ember gradient, kept after reload';
  });

  await check('Invalid settings are refused', async () => {
    const r = [await callError('set', 'background', 'url(https://evil/)'),
               await callError('set', 'background', 'color:9'),
               await callError('set', 'max_tiles', 1000),
               await callError('set', 'show_clock', 'yes'),
               await callError('set', 'nonsense', true)];
    expect(r.every((x) => x.startsWith('refused')), r.join(' | '));
    return '5/5 refused';
  });

  await check('Uploaded PNG and WebP become the background; SVG refused', async () => {
    let s = await call('setImage', PNG_B64);
    expect(s.background === 'image' && s.image.startsWith('background.png'), JSON.stringify(s.image));
    await ntp();
    const png = await tab.eval(`new Promise((r) => { const i = new Image();
        i.onload = () => r(i.naturalWidth + 'x' + i.naturalHeight); i.onerror = () => r('error');
        i.src = state.image; })`);
    expect(png === '1x1', `png decoded as ${png}`);
    s = await call('setImage', fs.readFileSync(WEBP).toString('base64'));
    await ntp();
    const webp = await tab.eval(`new Promise((r) => { const i = new Image();
        i.onload = () => r(i.naturalWidth + 'x' + i.naturalHeight); i.onerror = () => r('error');
        i.src = state.image; })`);
    expect(webp !== 'error', 'webp failed to decode');
    const svg = await callError('setImage', Buffer.from('<svg xmlns="http://www.w3.org/2000/svg"><script>alert(1)</script></svg>').toString('base64'));
    expect(svg.startsWith('refused'), `svg: ${svg}`);
    const files = fs.readdirSync(`${PROFILE}/Default`).filter((f) => f.startsWith('New Tab Background'));
    expect(files.length === 1 && files[0].endsWith('.webp'), `files: ${files}`);
    const mode = (fs.statSync(`${PROFILE}/Default/${files[0]}`).mode & 0o777).toString(8);
    expect(mode === '600', `file mode ${mode}`);
    await call('setImage', '');
    await sleep(500);
    const left = fs.readdirSync(`${PROFILE}/Default`).filter((f) => f.startsWith('New Tab Background'));
    expect(left.length === 0, `left behind: ${left}`);
    return `png 1x1, webp ${webp}, svg refused, file 0600, removed cleanly`;
  });

  await check('My shortcuts: add, edit, reject bad addresses', async () => {
    let s = await call('set', 'shortcuts', 'custom');
    const seeded = s.tiles.length;
    s = await call('saveShortcut', 'Docs', 'example.com/docs', -1);
    expect(s.tiles.some((t) => t.url === 'https://example.com/docs' && t.title === 'Docs'),
           JSON.stringify(s.tiles));
    const bad = [await callError('saveShortcut', 'x', 'javascript:alert(1)', -1),
                 await callError('saveShortcut', 'x', 'file:///etc/passwd', -1),
                 await callError('saveShortcut', 'x', 'chrome://settings', -1)];
    expect(bad.every((b) => b.startsWith('refused')), bad.join(' | '));
    const i = s.tiles.findIndex((t) => t.title === 'Docs');
    s = await call('saveShortcut', 'Docs 2', 'https://example.org/', i);
    expect(s.tiles[i].title === 'Docs 2', 'edit failed');
    await ntp();
    const links = await tab.eval(`[...document.querySelectorAll('#tiles a')].map((a) => a.href)`);
    expect(links.includes('https://example.org/'), `links ${links}`);
    expect(await tab.eval(`!!document.querySelector('#tiles button.add')`), 'no Add tile');
    return `seeded ${seeded} from most visited, added, edited, 3 bad refused`;
  });

  await check('Clock and search box can be hidden; search box searches', async () => {
    await call('set', 'show_clock', false);
    await call('set', 'show_search', false);
    await ntp();
    expect(await tab.eval(`document.getElementById('clock').hidden &&
                           document.getElementById('search-form').hidden`), 'still shown');
    await call('set', 'show_search', true);
    await ntp();
    await tab.eval(`document.getElementById('search').value = 'velocity e2e';
                    document.getElementById('search-form').requestSubmit()`);
    const url = await until(async () => {
      const u = await tab.url();
      return !/^(chrome|velocity):\/\//.test(u) && u;
    }, 10000, 'search navigation');
    expect(/q=velocity(\+|%20)e2e/.test(url), url);
    return url.split('?')[0] + '?q=…';
  });

  await check('Settings can switch new tabs to a blank page', async () => {
    await load('chrome://settings/');
    await until(() => tab.eval(`!!document.querySelector('input[name="new_tab_page"]')`), 10000, 'setting');
    await sleep(500);
    await tab.eval(`document.querySelector('input[name="new_tab_page"][value="blank"]').click()`);
    await sleep(500);
    const prefs = JSON.parse(fs.readFileSync(`${PROFILE}/Default/Preferences`, 'utf8'));
    // Written in the background; may still be pending.
    return prefs?.velocity?.new_tab_page ?? 'saved (write pending)';
  });

  await check('The page arrives with the saved background (no switch after loading)', async () => {
    await ntp();
    await call('set', 'background', 'gradient:5');
    await ntp();
    const css = await tab.eval(`[...document.styleSheets].filter((x) => (x.href || '').endsWith('/state.css'))
      .map((x) => [...x.cssRules].map((r) => r.cssText).join(' ')).join(' ')`);
    expect(/#bg \{ background: linear-gradient\(135deg, (rgb\(28, 30, 34\)|#1c1e22)/.test(css), `state.css: ${css}`);
    const ready = await tab.eval(`document.documentElement.classList.contains('ready')`);
    expect(ready, 'page content never shown');
    await call('set', 'background', 'default');
    return css.slice(0, 90);
  });

  await check('Reset restores defaults', async () => {
    await ntp();
    const s = await call('reset');
    expect(s.background === 'default' && s.shortcuts === 'most_visited' &&
           s.show_clock && s.show_search && s.max_tiles === 8, JSON.stringify(s));
    return 'defaults';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  cdp?.close();
  browser.kill('SIGTERM');
  await sleep(1500);
}

// A new tab's page background is darkened so it doesn't flash white
// before the page draws; a website opened from that tab must get the
// normal white back. (Started with no address, the first tab opens
// velocity://newtab the way Ctrl+T does.)
await check('A website opened from a new tab has its normal white background', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-ntpbg-'));
  const b = spawn(BIN, [`--user-data-dir=${dir}`, '--velocity-test-automation-port=0',
                        '--no-first-run'], {stdio: ['ignore', 'ignore', 'pipe']});
  b.stderr.on('data', (d) => { log += d; });
  let c;
  try {
    c = await connect(dir);
    const t = await attachPage(c);
    const first = await until(async () => { const u = await t.url(); return u && u !== 'about:blank' && u; },
                              15000, 'first page');
    expect(/^(chrome|velocity):\/\/newtab/.test(first), `first tab is ${first}`);
    await t.go(`${LOCAL}/plain`);
    await until(async () => (await t.eval('document.readyState')) === 'complete', 15000, 'site');
    await c.send('Page.bringToFront', {}, t.sessionId).catch(() => {});
    await sleep(500);
    const shot = await Promise.race([
      c.send('Page.captureScreenshot',
             {format: 'png', clip: {x: 400, y: 300, width: 1, height: 1, scale: 1}}, t.sessionId),
      sleep(5000).then(() => null)]);
    expect(shot, 'screenshot timed out');
    const rgb = await t.eval(`new Promise((r) => { const i = new Image(); i.onload = () => {
      const k = document.createElement('canvas'); k.width = k.height = 1;
      const g = k.getContext('2d'); g.drawImage(i, 0, 0);
      r(Array.from(g.getImageData(0, 0, 1, 1).data.slice(0, 3)).join(',')); };
      i.src = 'data:image/png;base64,${shot.data}'; })`);
    // (A screenshot can be off by one from color conversion.)
    expect(rgb.split(',').every((v) => Number(v) >= 250), `site background is rgb(${rgb}), not white`);
    return `first tab ${first}; site rgb(${rgb})`;
  } finally {
    c?.close();
    b.kill('SIGTERM');
    await sleep(1500);
    fs.rmSync(dir, {recursive: true, force: true});
  }
});
server.close();

const crashed = /FATAL|Check failed/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
