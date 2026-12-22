// End-to-end checks for extensions stage 4: velocity://store and installs
// and updates from the Chrome Web Store. A local stand-in serves the store
// pages, the update server (gupdate XML) and the packages
// (--velocity-test-webstore, developer builds + throwaway profiles only;
// its packages carry no Web Store publisher signature, which only Google
// can make: the publisher-proof check is covered by velocity_unittests
// WebStoreTest.*).
// Run via scripts/e2e/run.sh store.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import crypto from 'node:crypto';
import {fileURLToPath} from 'node:url';
import {attachPage, connect, sleep, until} from './cdp.mjs';
import {buildCrx, newKeys} from './crx3.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const HERE = path.dirname(fileURLToPath(import.meta.url));
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const WORK = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-store-'));
const results = [];
let log = '';

// Packages: one key per extension so every version keeps its id.
function pack(name, version, extra = {}) {
  const dir = path.join(WORK, `${name}-${version}`);
  fs.cpSync(path.join(HERE, 'data/store_extension'), dir, {recursive: true});
  const m = JSON.parse(fs.readFileSync(path.join(dir, 'manifest.json'), 'utf8'));
  Object.assign(m, {version, name: `VELOCITY e2e ${name}`}, extra);
  fs.writeFileSync(path.join(dir, 'manifest.json'), JSON.stringify(m));
  return dir;
}
const keys = {main: newKeys(), other: newKeys(), tampered: newKeys(), wrong: newKeys()};
const crx = (name, version, extra) => buildCrx(pack(name, version, extra), keys[name]);
const versions = {
  '1.0': crx('main', '1.0'),
  '1.1': crx('main', '1.1'),
  '2.0': crx('main', '2.0', {permissions: ['storage', 'tabs']}),
};
const ID = versions['1.0'].id;
const OTHER = crx('other', '1.0');           // served for the "wrong" id
const TAMPERED = crx('tampered', '1.0');
const WRONG_ID = buildCrx(pack('wrong', '1.0'), keys.wrong).id;
const UNKNOWN = 'abcdefghijklmnopabcdefghijklmnop';
let current = '1.0';  // what the store offers for ID
const asked = [];     // update-server questions

const sha = (b) => crypto.createHash('sha256').update(b).digest('hex');
// id -> {version, bytes (served), hash (announced)}
function offer(id) {
  if (id === ID) {
    const b = versions[current].crx;
    return {version: current, bytes: b, hash: sha(b)};
  }
  if (id === TAMPERED.id) {
    const b = Buffer.from(TAMPERED.crx);
    return {version: '1.0', bytes: b, hash: sha(Buffer.concat([b, Buffer.from('x')]))};
  }
  if (id === WRONG_ID) return {version: '1.0', bytes: OTHER.crx, hash: sha(OTHER.crx)};
  return null;
}
const server = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://x');
  if (url.pathname === '/service/update2/crx') {
    const x = new URLSearchParams(url.searchParams.get('x'));
    const id = x.get('id');
    const v = x.get('v');
    asked.push({id, v, cookie: req.headers.cookie ?? null, prod: url.searchParams.get('prodversion')});
    const o = offer(id);
    res.writeHead(200, {'content-type': 'text/xml'});
    let app;
    if (!o) {
      app = `<app appid="${id}" status="error-unknownApplication"/>`;
    } else if (v && v !== '0.0.0.0' && v >= o.version) {
      app = `<app appid="${id}" status="ok"><updatecheck status="noupdate"/></app>`;
    } else {
      app = `<app appid="${id}" status="ok"><updatecheck codebase="${ORIGIN}/crx/${id}-${o.version}.crx" ` +
            `hash_sha256="${o.hash}" status="ok" version="${o.version}"/></app>`;
    }
    res.end(`<?xml version="1.0" encoding="UTF-8"?><gupdate xmlns="http://www.google.com/update2/response" ` +
            `protocol="2.0" server="prod">${app}</gupdate>`);
    return;
  }
  const m = url.pathname.match(/^\/crx\/([a-p]{32})-/);
  if (m && offer(m[1])) {
    res.writeHead(200, {'content-type': 'application/x-chrome-extension'});
    res.end(offer(m[1]).bytes);
    return;
  }
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(`<!doctype html><title>store ${url.pathname}</title><p>A store page</p>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const ORIGIN = `http://127.0.0.1:${server.address().port}`;
const detail = (id) => `${ORIGIN}/detail/some-extension/${id}`;

function launch(extraArgs) {
  const p = spawn(BIN, [`--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
    '--no-first-run', `--velocity-test-webstore=${ORIGIN}`, ...extraArgs],
    {stdio: ['ignore', 'ignore', 'pipe']});
  p.stderr.on('data', (d) => {
    log += d;
    if (process.env.E2E_BROWSER_LOG) fs.appendFileSync(process.env.E2E_BROWSER_LOG, d);
  });
  return p;
}
async function stop(p) {
  p.kill('SIGTERM');
  await Promise.race([new Promise((r) => p.once('exit', r)), sleep(8000)]);
  if (p.exitCode === null) p.kill('SIGKILL');
  fs.rmSync(`${PROFILE}/DevToolsActivePort`, {force: true});
}
async function check(name, fn) {
  console.error('>> ' + name);
  try {
    results.push({name, ok: true, detail: await fn()});
  } catch (e) {
    results.push({name, ok: false, detail: e.message});
  }
}
const expect = (cond, msg) => { if (!cond) throw new Error(msg); };

// VELOCITY pages report as velocity://… (what the address bar shows); the
// checks below compare against chrome://…, their internal address.
const internal = (url) => url.replace(/^velocity:\/\//, 'chrome://');
const pages = async (cdp) => (await cdp.send('Target.getTargets')).targetInfos
    .filter((t) => t.type === 'page').map((t) => ({...t, url: internal(t.url)}));
async function evalIn(cdp, targetId, expression, userGesture = false) {
  const {sessionId} = await cdp.send('Target.attachToTarget', {targetId, flatten: true});
  const r = await Promise.race([
    cdp.send('Runtime.evaluate', {expression, awaitPromise: true, returnByValue: true, userGesture},
             sessionId),
    sleep(15000).then(() => { throw new Error('no answer from ' + targetId); })]);
  await cdp.send('Target.detachFromTarget', {sessionId}).catch(() => {});
  if (r.exceptionDetails) {
    throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
  }
  return r.result.value;
}
const send = (tab, message, ...args) =>
    tab.eval(`send(${JSON.stringify(message)}, ...${JSON.stringify(args)})`);
const toolbar = (tab) => send(tab, 'testToolbar', 0);
const cards = (tab) => tab.eval(`[...document.querySelectorAll('.card')].map((c) =>
    ({id: c.dataset.id, state: c.dataset.state, text: c.innerText,
      focus: c.classList.contains('focus')}))`);
async function openManager(tab) {
  if (!internal(await tab.url()).startsWith('chrome://extensions')) await tab.go('velocity://extensions');
  await until(() => tab.eval(`!!document.getElementById('list')`), 10000, 'extensions page');
}
// Opens `url` in a new tab (it becomes the active tab).
async function openTab(cdp, tab, url) {
  await evalIn(cdp, tab.targetId, `void window.open(${JSON.stringify(url)})`, true);
  return until(async () => (await pages(cdp)).find((t) => t.url === url), 10000, 'tab ' + url);
}
async function closeTab(cdp, targetId) {
  await cdp.send('Target.closeTarget', {targetId}).catch(() => {});
  await until(async () => !(await pages(cdp)).some((t) => t.targetId === targetId), 5000, 'tab closed');
}
const storeState = (cdp, targetId) => evalIn(cdp, targetId, `send('state')`);
async function securityText(tab) {
  await tab.go('velocity://security');
  await until(() => tab.eval(`document.body.innerText.length > 50`), 10000, 'security page');
  await sleep(500);
  return tab.eval(`document.body.innerText`);
}

let browser = launch(['velocity://extensions']);
let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  await openManager(tab);

  await check('velocity://store: search links out, paste-a-link, how it stays safe', async () => {
    const t = await openTab(cdp, tab, 'chrome://store/');
    const info = await until(() => evalIn(cdp, t.targetId, `(() => {
        const q = document.getElementById('query'), add = document.getElementById('link');
        return q && add && {text: document.body.innerText,
          test: !document.getElementById('test-store').hidden};
      })()`), 10000, 'store page');
    for (const want of ['Find extensions in the Chrome Web Store', 'Add from a store link',
                        'Added from the store', 'How VELOCITY keeps this safe']) {
      expect(info.text.includes(want), `page lacks "${want}"`);
    }
    expect(info.test, 'test-store note hidden');
    // The search form goes to the store's own search.
    await evalIn(cdp, t.targetId, `document.getElementById('query').value = 'dark mode';
        document.getElementById('search').requestSubmit()`);
    const went = await until(async () => (await pages(cdp)).find((p) => p.targetId === t.targetId &&
        p.url.startsWith('https://chromewebstore.google.com/search/')), 10000, 'store search');
    await closeTab(cdp, t.targetId);
    return `${went.url}`;
  });

  await check('"Add to VELOCITY" shows only on a store extension page', async () => {
    let tb = await toolbar(tab);
    expect(!tb.addButton?.visible, `on velocity://extensions: ${JSON.stringify(tb.addButton)}`);
    const other = await openTab(cdp, tab, `${ORIGIN}/somewhere-else`);
    await sleep(500);
    tb = await toolbar(tab);
    expect(!tb.addButton?.visible, 'shown on a non-detail page');
    await closeTab(cdp, other.targetId);
    const page = await openTab(cdp, tab, detail(ID));
    tb = await until(async () => {
      const x = await toolbar(tab);
      return x.addButton?.visible && x;
    }, 10000, 'Add button');
    expect(tb.addButton.label === 'Add to VELOCITY' && tb.addButton.enabled &&
           tb.addButton.id === ID, JSON.stringify(tb.addButton));
    return `${JSON.stringify(tb.addButton)} (page ${page.url})`;
  });

  await check('Clicking it downloads, verifies and lands on the approval screen (off)', async () => {
    const before = asked.length;
    expect((await send(tab, 'testClickAdd', 0)).ok, 'click refused');
    const done = await until(async () => (await pages(cdp)).find((p) =>
        p.url === `chrome://extensions/?id=${ID}`), 20000, 'approval screen');
    const card = await until(async () => {
      const c = await evalIn(cdp, done.targetId, `(() => { const c = document.querySelector('.card.focus');
          return c && {id: c.dataset.id, state: c.dataset.state, text: c.innerText}; })()`);
      return c;
    }, 10000, 'focused card');
    expect(card.id === ID && card.state === 'waiting', JSON.stringify(card));
    expect(card.text.includes('From the Chrome Web Store'), card.text);
    const q = asked.slice(before).find((a) => a.id === ID);
    expect(q && q.v === '0.0.0.0' && !q.cookie && /^\d+\./.test(q.prod), `asked: ${JSON.stringify(q)}`);
    const sw = (await cdp.send('Target.getTargets')).targetInfos.find((t) =>
        t.type === 'service_worker' && t.url.includes(ID));
    expect(!sw, 'its worker runs before approval');
    await closeTab(cdp, done.targetId);
    return `card: waiting, "From the Chrome Web Store"; update server asked v=${q.v}, no cookies`;
  });

  await check('Its store page now says "In VELOCITY" (disabled)', async () => {
    const tb = await until(async () => {
      const x = await toolbar(tab);
      return x.addButton?.visible && x.addButton.label === 'In VELOCITY' && x;
    }, 5000, 'In VELOCITY');
    expect(!tb.addButton.enabled, 'still enabled');
    expect(!(await send(tab, 'testClickAdd', 0)).ok, 'second click accepted');
    for (const p of await pages(cdp)) if (p.url.startsWith(ORIGIN)) await closeTab(cdp, p.targetId);
    return JSON.stringify(tb.addButton);
  });

  // The store page's paste-a-link form.
  let store;
  const add = async (text) => {
    await evalIn(cdp, store.targetId, `document.getElementById('link').value = ${JSON.stringify(text)};
        document.getElementById('add').requestSubmit()`);
  };
  const jobOf = (id, pred = (j) => j.done) => until(async () => {
    const j = (await storeState(cdp, store.targetId)).jobs.find((x) => x.id === id);
    return j && pred(j) && j;
  }, 20000, 'job ' + id);

  await check('Pasted links: not a store link, unknown extension', async () => {
    store = await openTab(cdp, tab, 'chrome://store/');
    await until(() => evalIn(cdp, store.targetId, `!!document.getElementById('link')`), 10000, 'store page');
    await add('https://example.com/not-a-store-link');
    const msg = await until(() => evalIn(cdp, store.targetId, `(() => { const s = document.getElementById('status');
        return !s.hidden && s.textContent; })()`), 5000, 'error status');
    expect(/isn't a Chrome Web Store or Firefox Add-ons link/.test(msg), msg);
    await add(detail(UNKNOWN));
    const j = await jobOf(UNKNOWN);
    expect(/isn't in the Chrome Web Store/.test(j.error), JSON.stringify(j));
    const shown = await evalIn(cdp, store.targetId, `document.getElementById('jobs').innerText`);
    expect(shown.includes('Not added'), shown);
    return `"${msg.slice(0, 50)}…"; unknown: ${j.error}`;
  });

  await check('Refused: a package that fails its checksum, or is another extension', async () => {
    await add(detail(TAMPERED.id));
    let j = await jobOf(TAMPERED.id);
    expect(/checksum/.test(j.error), JSON.stringify(j));
    await add(WRONG_ID);  // a bare id works too
    j = await jobOf(WRONG_ID);
    expect(/different extension/.test(j.error), JSON.stringify(j));
    await openManager(tab);
    const c = await cards(tab);
    expect(!c.some((x) => x.id === TAMPERED.id || x.id === WRONG_ID || x.id === OTHER.id),
           'a refused package got installed');
    return 'checksum mismatch and wrong id refused; nothing installed';
  });

  await check('Approved, then updates: same access stays on; more access turns it off', async () => {
    await openManager(tab);
    await send(tab, 'approve', ID);
    await until(async () => (await cards(tab)).find((c) => c.id === ID && c.state === 'on'), 10000, 'on');
    // Nothing new yet.
    await evalIn(cdp, store.targetId, `document.getElementById('check').click()`);
    let s = await until(async () => {
      const x = await storeState(cdp, store.targetId);
      return !x.checking && x.lastCheck && x;
    }, 15000, 'check done');
    expect(s.lastResult === 'Everything is up to date.', s.lastResult);
    current = '1.1';
    await evalIn(cdp, store.targetId, `document.getElementById('check').click()`);
    s = await until(async () => {
      const x = await storeState(cdp, store.targetId);
      return !x.checking && x.installed.find((i) => i.id === ID && i.version === '1.1') && x;
    }, 20000, 'updated to 1.1');
    expect(s.installed.find((i) => i.id === ID).state === 'on', JSON.stringify(s.installed));
    expect(/1 extension updated/.test(s.lastResult), s.lastResult);
    current = '2.0';
    await evalIn(cdp, store.targetId, `document.getElementById('check').click()`);
    s = await until(async () => {
      const x = await storeState(cdp, store.targetId);
      return !x.checking && x.installed.find((i) => i.id === ID && i.version === '2.0') && x;
    }, 20000, 'updated to 2.0');
    const st = s.installed.find((i) => i.id === ID).state;
    expect(st === 'more', `after asking for more: ${st}`);
    const shown = await evalIn(cdp, store.targetId, `document.getElementById('installed').innerText`);
    expect(shown.includes('Asks for more access') && shown.includes('Version 2.0'), shown);
    return '1.0 → 1.1 stayed on; 1.1 → 2.0 (+tabs) turned off, asks for more';
  });

  await check('All of it is in velocity://security', async () => {
    const text = await securityText(tab);
    for (const want of ['from the Chrome Web Store): off until you approve it',
                        'Extension updated (1.0 → 1.1)', 'Extension updated (1.1 → 2.0)',
                        'asks for more access', 'checksum', 'different extension']) {
      expect(text.includes(want), `security log lacks "${want}"`);
    }
    return 'added, updated twice, more access, two refusals';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

// Second run: still known as from the store; private windows get no button.
browser = launch(['velocity://store']);
cdp = null;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  await check('After a restart it is still listed as from the store', async () => {
    // Explicitly the store page (which tab a restart restores first varies).
    await tab.go('velocity://store');
    const s = await until(async () => {
      const x = await evalIn(cdp, tab.targetId,
          `typeof send === 'function' && !!document.getElementById('link') && send('state')`);
      return x?.installed?.length && x;
    }, 15000, 'store state');
    expect(s.installed[0].id === ID && s.installed[0].version === '2.0', JSON.stringify(s.installed));
    return JSON.stringify(s.installed[0]);
  });
} catch (e) {
  results.push({name: 'harness (restart)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

browser = launch(['--private', detail(ID)]);
cdp = null;
try {
  cdp = await connect(PROFILE);
  await check('Private windows: no "Add to VELOCITY"', async () => {
    const tab = await attachPage(cdp);
    await until(async () => (await tab.url()).startsWith(ORIGIN), 10000, 'private store page');
    await tab.go('velocity://extensions');
    await until(() => tab.eval(`typeof send === 'function'`), 10000, 'extensions page');
    // The private window's toolbar: nothing for extensions.
    const tb = await send(tab, 'testToolbar', 0);
    expect(!tb.addButton?.visible, JSON.stringify(tb.addButton));
    return 'no button';
  });
} catch (e) {
  results.push({name: 'harness (private)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

// Removing it from velocity://extensions takes it off velocity://store
// entirely: its finished "added" line under the link box used to stay.
browser = launch(['velocity://store']);
cdp = null;
try {
  cdp = await connect(PROFILE);
  await check('Removed: gone from velocity://store, its "added" line too', async () => {
    const tab = await attachPage(cdp);
    await until(() => tab.eval(`typeof send === 'function' && !!document.getElementById('link')`),
                10000, 'store page');
    // Adding it again (already in VELOCITY) leaves a finished line.
    await tab.eval(`send('add', ${JSON.stringify(ID)})`);
    const before = await until(async () => {
      const s = await tab.eval(`send('state')`);
      return s.jobs.find((j) => j.id === ID && j.done) && s;
    }, 15000, 'a finished line');
    await tab.go('velocity://extensions');
    await until(() => tab.eval(`!!document.querySelector('.card[data-id="${ID}"] [data-action="remove"]')`),
                10000, 'its card');
    for (let i = 0; i < 2; i++) {
      await tab.eval(`document.querySelector('.card[data-id="${ID}"] [data-action="remove"]').click()`);
    }
    await until(() => tab.eval(`!document.querySelector('.card[data-id="${ID}"]')`), 10000, 'removed');
    await tab.go('velocity://store');
    const after = await until(async () => {
      if (!await tab.eval(`typeof send === 'function'`)) return false;
      return tab.eval(`send('state')`);
    }, 10000, 'store state');
    expect(!after.installed.some((x) => x.id === ID), 'still listed: ' + JSON.stringify(after.installed));
    expect(!after.jobs.some((j) => j.id === ID), 'line left: ' + JSON.stringify(after.jobs));
    const text = await tab.eval(`document.body.innerText`);
    return `before: ${before.jobs.length} line(s); after: none, not listed` +
           (text.includes(ID) ? ' (id still in page text!)' : '');
  });
} catch (e) {
  results.push({name: 'harness (remove)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

server.close();
const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
if (failed) fs.writeFileSync(path.join(os.tmpdir(), 'velocity-e2e-store.log'), log);
fs.rmSync(PROFILE, {recursive: true, force: true});
fs.rmSync(WORK, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
