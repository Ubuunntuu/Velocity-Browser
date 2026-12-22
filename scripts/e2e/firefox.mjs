// End-to-end checks for extensions stage 5: Firefox add-ons on
// velocity://store. A local stand-in serves addons.mozilla.org's API (v5
// search + detail), the add-on pages and the .xpi packages
// (--velocity-test-webstore, developer builds + throwaway profiles only).
// The fixture (data/firefox_addon) is a Firefox-style Manifest V2 add-on:
// browser.* promises, an onMessage listener answering with a promise,
// browserAction, menus, tabs.executeScript, an options page and a sidebar.
// Run via scripts/e2e/run.sh firefox.
import {execFileSync, spawn} from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const HERE = path.dirname(fileURLToPath(import.meta.url));
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const WORK = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-ff-'));
const results = [];
let log = '';

// Packages (.xpi = zip).
function xpi(name, edit = (m) => m, files = {}) {
  const dir = path.join(WORK, name);
  fs.cpSync(path.join(HERE, 'data/firefox_addon'), dir, {recursive: true});
  const m = JSON.parse(fs.readFileSync(path.join(dir, 'manifest.json'), 'utf8'));
  fs.writeFileSync(path.join(dir, 'manifest.json'), JSON.stringify(edit(m)));
  for (const [f, text] of Object.entries(files)) fs.writeFileSync(path.join(dir, f), text);
  const out = path.join(WORK, name + '.xpi');
  execFileSync('zip', ['-q', '-r', '-X', out, '.'], {cwd: dir});
  return fs.readFileSync(out);
}
const sha = (b) => crypto.createHash('sha256').update(b).digest('hex');
const GUID = 'e2e@velocity.test';
const packages = {
  good1: xpi('good1'),
  good2: xpi('good2', (m) => ({...m, version: '1.1'})),
  // Its checksum on the API won't match.
  tampered: xpi('tampered', (m) => ({...m, browser_specific_settings: {gecko: {id: 'tampered@velocity.test'}}})),
  // Firefox-only: a Manifest V3 background page.
  mv3page: xpi('mv3page', (m) => ({manifest_version: 3, name: 'MV3 page', version: '1',
    browser_specific_settings: {gecko: {id: 'mv3page@velocity.test'}},
    background: {page: 'options.html'}})),
  // Says it's another add-on.
  mismatch: xpi('mismatch', (m) => ({...m, browser_specific_settings: {gecko: {id: 'someone-else@velocity.test'}}})),
};
let goodVersion = 1;  // what the API offers for GUID

const requests = [];  // {path, cookie}
function addon(guid, slug, name, pkg, {version = '1.0b1', fileId = 100, hash, perms} = {}) {
  return {
    guid, slug, type: 'extension', name: {'en-US': name},
    summary: {'en-US': `${name}: an e2e fixture.`},
    average_daily_users: 1234, ratings: {average: 4.4},
    url: `${ORIGIN}/en-US/firefox/addon/${slug}/`,
    promoted: slug === 'velocity-e2e' ? [{category: 'recommended'}] : [],
    current_version: {version, file: {
      id: fileId, size: pkg.length, url: `${ORIGIN}/firefox/downloads/file/${fileId}/${slug}.xpi`,
      hash: 'sha256:' + (hash ?? sha(pkg)), permissions: perms ?? ['storage', 'menus', 'tabs'],
      host_permissions: ['*://127.0.0.1/*']}},
  };
}
function catalogue() {
  const good = goodVersion === 1
      ? addon(GUID, 'velocity-e2e', 'VELOCITY e2e Firefox add-on', packages.good1)
      : addon(GUID, 'velocity-e2e', 'VELOCITY e2e Firefox add-on', packages.good2,
              {version: '1.1', fileId: 101});
  return [
    good,
    addon('dns@velocity.test', 'needs-dns', 'Needs DNS', packages.good1,
          {fileId: 200, perms: ['dns', 'storage']}),
    addon('tampered@velocity.test', 'tampered', 'Tampered', packages.tampered,
          {fileId: 300, hash: sha(Buffer.from('something else'))}),
    addon('mv3page@velocity.test', 'mv3-page', 'MV3 background page', packages.mv3page, {fileId: 400}),
    addon('mismatch@velocity.test', 'mismatch', 'Mismatch', packages.mismatch, {fileId: 500}),
  ];
}
const files = () => ({
  100: packages.good1, 101: packages.good2, 200: packages.good1, 300: packages.tampered,
  400: packages.mv3page, 500: packages.mismatch,
});

const json = (res, code, body) => {
  res.writeHead(code, {'content-type': 'application/json'});
  res.end(JSON.stringify(body));
};
const server = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://x');
  requests.push({path: url.pathname + url.search, cookie: req.headers.cookie ?? null});
  if (url.pathname === '/api/v5/addons/search/') {
    const q = (url.searchParams.get('q') || '').toLowerCase();
    const hits = catalogue().filter((a) => q === 'everything' ||
        a.name['en-US'].toLowerCase().includes(q));
    return json(res, 200, {count: hits.length, page_count: 1, results: hits});
  }
  let m = url.pathname.match(/^\/api\/v5\/addons\/addon\/([^/]+)\/$/);
  if (m) {
    const key = decodeURIComponent(m[1]);
    const a = catalogue().find((x) => x.guid === key || x.slug === key);
    return a ? json(res, 200, a) : json(res, 404, {detail: 'Not found.'});
  }
  m = url.pathname.match(/^\/firefox\/downloads\/file\/(\d+)\//);
  if (m && files()[m[1]]) {
    res.writeHead(200, {'content-type': 'application/x-xpinstall'});
    res.end(files()[m[1]]);
    return;
  }
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(`<!doctype html><title>page ${url.pathname}</title><p>A page</p>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const ORIGIN = `http://127.0.0.1:${server.address().port}`;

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

// VELOCITY pages report as velocity://… or chrome://…: compare in one form.
const internal = (url) => url.replace(/^velocity:\/\//, 'chrome://');
const targets = async (cdp) => (await cdp.send('Target.getTargets')).targetInfos
    .map((t) => ({...t, url: internal(t.url)}));
const pages = async (cdp) => (await targets(cdp)).filter((t) => t.type === 'page');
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
async function openTab(cdp, tab, url) {
  await evalIn(cdp, tab.targetId, `void window.open(${JSON.stringify(url)})`, true);
  return until(async () => (await pages(cdp)).find((t) => t.url === url), 10000, 'tab ' + url);
}
async function closeTab(cdp, targetId) {
  await cdp.send('Target.closeTarget', {targetId}).catch(() => {});
  await until(async () => !(await pages(cdp)).some((t) => t.targetId === targetId), 5000, 'tab closed');
}
async function openManager(tab) {
  if (!internal(await tab.url()).startsWith('chrome://extensions')) await tab.go('velocity://extensions');
  await until(() => tab.eval(`!!document.getElementById('list')`), 10000, 'extensions page');
}
const cards = (tab) => tab.eval(`[...document.querySelectorAll('.card')].map((c) =>
    ({id: c.dataset.id, state: c.dataset.state, text: c.innerText}))`);
// The store page's Firefox results.
const ffCards = (cdp, t) => evalIn(cdp, t, `[...document.querySelectorAll('#ff-results .item')].map((c) =>
    ({guid: c.dataset.guid, id: c.dataset.id, text: c.innerText,
      button: c.querySelector('button')?.textContent ?? c.querySelector('a.button')?.textContent}))`);
async function storeTab(cdp, tab, url = 'chrome://store/') {
  const t = await openTab(cdp, tab, url);
  await until(() => evalIn(cdp, t.targetId, `typeof send === 'function' && !!document.getElementById('ff-query')`),
              10000, 'store page');
  return t;
}
async function search(cdp, t, q) {
  await evalIn(cdp, t, `document.getElementById('ff-query').value = ${JSON.stringify(q)};
      document.getElementById('ff-search').requestSubmit()`);
  return until(async () => {
    const st = await evalIn(cdp, t, `document.getElementById('ff-status').textContent`);
    const c = await ffCards(cdp, t);
    return (c.length || /No add-ons|couldn't/.test(st)) && c;
  }, 10000, 'search results');
}
const jobOf = (cdp, t, id) => until(async () => {
  const j = (await evalIn(cdp, t, `send('state')`)).jobs.find((x) => x.id === id);
  return j && j.done && j;
}, 20000, 'job ' + id);

let ID;  // the Chrome id VELOCITY gives GUID (from the card)
let browser = launch(['velocity://extensions']);
let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  await openManager(tab);
  let store;

  await check('Search shows AMO results on velocity://store, each with a verdict', async () => {
    store = await storeTab(cdp, tab);
    const c = await search(cdp, store.targetId, 'everything');
    expect(c.length === 5, `${c.length} results`);
    const good = c.find((x) => x.guid === GUID);
    ID = good.id;
    expect(/^[a-p]{32}$/.test(ID), 'id ' + ID);
    expect(good.text.includes('Should work in VELOCITY') && good.text.includes('Recommended by Mozilla') &&
           good.text.includes('1,234 users') && good.button === 'Add', good.text + ' / ' + good.button);
    const dns = c.find((x) => x.guid === 'dns@velocity.test');
    expect(/Parts won't work in VELOCITY: it uses dns/.test(dns.text) && dns.button === 'Add anyway',
           dns.text + ' / ' + dns.button);
    const q = requests.find((r) => r.path.startsWith('/api/v5/addons/search/'));
    expect(q && !q.cookie && /type=extension/.test(q.path) && /app=firefox/.test(q.path), JSON.stringify(q));
    // Nothing was downloaded just by searching.
    expect(!requests.some((r) => r.path.startsWith('/firefox/downloads/')), 'downloaded on search');
    return `5 cards; good: "Should work", dns: "Parts won't work…" + "Add anyway"; id ${ID}`;
  });

  await check('An AMO link pasted, or "Add to VELOCITY" on its page, shows the card first', async () => {
    await evalIn(cdp, store.targetId, `document.getElementById('ff-results').replaceChildren();
        document.getElementById('link').value = ${JSON.stringify(`${ORIGIN}/en-US/firefox/addon/velocity-e2e/`)};
        document.getElementById('add').requestSubmit()`);
    let c = await until(async () => {
      const x = await ffCards(cdp, store.targetId);
      return x.length === 1 && x;
    }, 10000, 'card from link');
    expect(c[0].guid === GUID, JSON.stringify(c));
    // The toolbar button on the add-on's page.
    const page = await openTab(cdp, tab, `${ORIGIN}/en-US/firefox/addon/velocity-e2e/`);
    const tb = await until(async () => {
      const x = await send(tab, 'testToolbar', 0);
      return x.addButton?.visible && x;
    }, 10000, 'Add button');
    expect(tb.addButton.firefox === 'velocity-e2e' && tb.addButton.enabled, JSON.stringify(tb.addButton));
    expect((await send(tab, 'testClickAdd', 0)).ok, 'click refused');
    const opened = await until(async () => (await pages(cdp)).find((p) =>
        p.url === 'chrome://store/?firefox=velocity-e2e'), 10000, 'store with ?firefox=');
    c = await until(async () => {
      const x = await ffCards(cdp, opened.targetId);
      return x.length === 1 && x;
    }, 10000, 'card from toolbar');
    expect(c[0].guid === GUID && c[0].button === 'Add', JSON.stringify(c));
    expect(!requests.some((r) => r.path.startsWith('/firefox/downloads/')), 'downloaded before Add');
    await closeTab(cdp, opened.targetId);
    await closeTab(cdp, page.targetId);
    return 'card shown from a pasted link and from the toolbar; nothing downloaded';
  });

  await check('Refused: checksum mismatch, a Firefox-only background page, a different add-on', async () => {
    const out = [];
    for (const [guid, want] of [['tampered@velocity.test', /checksum/],
                                ['mv3page@velocity.test', /can't work in VELOCITY: .*background page/],
                                ['mismatch@velocity.test', /different|isn't/]]) {
      const r = await evalIn(cdp, store.targetId, `send('addFirefox', ${JSON.stringify(guid)})`);
      expect(r.ok, JSON.stringify(r));
      const j = await jobOf(cdp, store.targetId, r.id);
      expect(want.test(j.error ?? ''), `${guid}: ${JSON.stringify(j)}`);
      out.push(j.error);
    }
    await openManager(tab);
    const c = await cards(tab);
    expect(c.length === 0, 'something got installed: ' + JSON.stringify(c.map((x) => x.id)));
    return out.join(' | ');
  });

  await check('Added: converted, off until approved, labelled "From Firefox Add-ons"', async () => {
    await evalIn(cdp, store.targetId, `(async () => {
        await ffSearch('VELOCITY e2e', 1);
        document.querySelector('#ff-results .item[data-guid="${GUID}"] button').click();
      })()`);
    const done = await until(async () => (await pages(cdp)).find((p) =>
        p.url === `chrome://extensions/?id=${ID}`), 30000, 'approval screen');
    const card = await until(() => evalIn(cdp, done.targetId, `(() => {
        const c = document.querySelector('.card.focus');
        return c && {id: c.dataset.id, state: c.dataset.state, text: c.innerText}; })()`),
        10000, 'focused card');
    expect(card.id === ID && card.state === 'waiting', JSON.stringify(card));
    for (const want of ['From Firefox Add-ons', 'Version 1.0b1', 'Manifest V2', 'sidebar']) {
      expect(card.text.includes(want), `card lacks "${want}": ${card.text}`);
    }
    const bg = (await targets(cdp)).find((t) => t.url.startsWith(`chrome-extension://${ID}/`) &&
                                               t.type !== 'page');
    expect(!bg, 'its background runs before approval: ' + bg?.type);
    const dl = requests.filter((r) => r.path.startsWith('/firefox/downloads/file/100/'));
    expect(dl.length === 1 && !dl[0].cookie, JSON.stringify(dl));
    await closeTab(cdp, done.targetId);
    return card.text.split('\n').filter((l) => /From|Version|Manifest|sidebar/.test(l)).join(' / ');
  });

  await check('Approved: browser.* promises, onMessage promise replies, executeScript, badge', async () => {
    await openManager(tab);
    await send(tab, 'approve', ID);
    await until(async () => (await cards(tab)).find((c) => c.id === ID && c.state === 'on'), 10000, 'on');
    const page = await openTab(cdp, tab, `${ORIGIN}/a-page`);
    const got = await until(() => evalIn(cdp, page.targetId,
        `document.documentElement.dataset.velocityFirefox ?? null`), 15000, 'content script answer');
    const r = JSON.parse(got);
    expect(r.pong === 'hello' && r.browser === 'VELOCITY' && r.injected === 'browser.* present',
           got);
    const bgt = await until(async () => (await targets(cdp)).find((t) =>
        t.url === `chrome-extension://${ID}/_generated_background_page.html`), 10000,
        'background page').catch(async (e) => {
      throw new Error(e.message + ' ' + JSON.stringify((await targets(cdp)).map((t) => [t.type, t.url])));
    });
    const badge = await evalIn(cdp, bgt.targetId, `browser.browserAction.getBadgeText({})`);
    expect(badge === 'FF', 'badge ' + badge);
    await closeTab(cdp, page.targetId);
    // Its options page gets browser.* too (the shim is added to its HTML).
    await tab.go(`chrome-extension://${ID}/options.html`);
    const opt = await until(() => tab.eval(`(() => { const t = document.getElementById('out')?.textContent;
        return t && t !== '…' && t; })()`), 10000, 'options page');
    expect(opt === 'stored: hello', opt);
    return `${got}; badge ${badge}; options: ${opt}`;
  });

  await check('Update: a newer file on AMO replaces it, keeps it on', async () => {
    await openManager(tab);  // (an extension page can't open velocity:// tabs)
    store = await storeTab(cdp, tab);
    await evalIn(cdp, store.targetId, `document.getElementById('check').click()`);
    let s = await until(async () => {
      const x = await evalIn(cdp, store.targetId, `send('state')`);
      return !x.checking && x.lastCheck && x;
    }, 20000, 'check done');
    expect(s.lastResult === 'Everything is up to date.', s.lastResult);
    goodVersion = 2;
    await evalIn(cdp, store.targetId, `document.getElementById('check').click()`);
    s = await until(async () => {
      const x = await evalIn(cdp, store.targetId, `send('state')`);
      return !x.checking && x.installed.find((i) => i.id === ID && i.version === '1.1') && x;
    }, 30000, 'updated to 1.1');
    const me = s.installed.find((i) => i.id === ID);
    expect(me.state === 'on' && me.source === 'firefox-add-ons', JSON.stringify(me));
    const shown = await evalIn(cdp, store.targetId, `document.getElementById('installed').innerText`);
    expect(shown.includes('From Firefox Add-ons'), shown);
    return `${s.lastResult}; ${JSON.stringify(me)}`;
  });

  await check('velocity://security: added and updated "from Firefox Add-ons", three refusals', async () => {
    await tab.go('velocity://security');
    await until(() => tab.eval(`document.body.innerText.length > 50`), 10000, 'security page');
    await sleep(500);
    const text = await tab.eval(`document.body.innerText`);
    for (const want of ['from Firefox Add-ons', 'Extension updated (1.0 → 1.1)', 'different add-on', 'checksum',
                        "can't work in VELOCITY"]) {
      expect(text.includes(want), `security log lacks "${want}"`);
    }
    return 'ok';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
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
if (failed) fs.writeFileSync(path.join(os.tmpdir(), 'velocity-e2e-firefox.log'), log);
fs.rmSync(PROFILE, {recursive: true, force: true});
fs.rmSync(WORK, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
