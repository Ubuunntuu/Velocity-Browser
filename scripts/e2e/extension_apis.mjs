// End-to-end checks for extensions stage 3: the toolbar button and action
// icons (badge, popup, onClicked), chrome.tabs / chrome.windows,
// chrome.contextMenus, chrome.notifications (through the desktop's
// notification service) and activeTab. Deny-by-default approval, no
// extension on velocity:// pages or in private windows.
// Run via scripts/e2e/run.sh extension_apis.
//
// The toolbar and the right-click menu are native UI: the suite drives
// them through developer-build-only messages on velocity://extensions
// (testToolbar, testToggleMenu, testClickAction, testIconMenu, testIconCommand,
// testMenuItems, testClickMenuItem).
import {execFileSync, spawn} from 'node:child_process';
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
const EXT = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-ext-'));
fs.cpSync(path.join(HERE, 'data/api_extension'), EXT, {recursive: true});
const DESKTOP_LOG = path.join(PROFILE, 'desktop.jsonl');
const results = [];
let log = '';

const server = http.createServer((req, res) => {
  const name = req.url.slice(1).split('?')[0] || 'home';
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(`<!doctype html><title>page ${name}</title>
    <p>hello <a id="l" href="/linked">a link</a></p>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PAGE = `http://127.0.0.1:${server.address().port}/`;

const notifyd = spawn('python3', ['-I', path.join(HERE, 'fake_notifyd.py'), DESKTOP_LOG],
                      {stdio: 'ignore'});
const desktop = () => fs.existsSync(DESKTOP_LOG)
    ? fs.readFileSync(DESKTOP_LOG, 'utf8').trim().split('\n').map((l) => JSON.parse(l)) : [];
await until(() => desktop().some((e) => e.call === 'ready'), 10000, 'fake notification service');

function launch(extraArgs) {
  const p = spawn(BIN, [`--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
    '--no-first-run', ...extraArgs], {stdio: ['ignore', 'ignore', 'pipe']});
  p.stderr.on('data', (d) => {
    log += d;
    // E2E_BROWSER_LOG=<file>: the browser's log as it runs (for hangs).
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

async function targets(cdp) {
  return (await cdp.send('Target.getTargets')).targetInfos;
}
async function workerTarget(cdp) {
  return (await targets(cdp)).find((t) => t.type === 'service_worker' &&
                                          t.url.startsWith('chrome-extension://'));
}
async function evalIn(cdp, targetId, expression) {
  const {sessionId} = await cdp.send('Target.attachToTarget', {targetId, flatten: true});
  // A crashed or stuck worker fails the check instead of hanging the suite.
  const r = await Promise.race([
    cdp.send('Runtime.evaluate', {expression, awaitPromise: true, returnByValue: true}, sessionId),
    sleep(15000).then(() => { throw new Error('no answer from ' + targetId); })]);
  await cdp.send('Target.detachFromTarget', {sessionId}).catch(() => {});
  if (r.exceptionDetails) {
    throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
  }
  return r.result.value;
}
// Runs `js` (an async function body) in the extension's service worker.
// Waits until the worker's own script has run (sw.js defines self.events):
// DevTools can attach to a worker that is still starting, and a promise
// rejected in it before its script loaded trips a Chromium CHECK
// (WorkerGlobalScope::Url) in the extension's process.
async function readyWorker(cdp) {
  return until(async () => {
    const sw = await workerTarget(cdp);
    return sw && (await evalIn(cdp, sw.targetId, 'typeof self.events')) === 'function' && sw;
  }, 20000, 'extension service worker');
}
async function inWorker(cdp, js) {
  const sw = await readyWorker(cdp);
  return evalIn(cdp, sw.targetId, `(async () => { ${js} })()`);
}
// Same, but returns the rejection message instead of throwing.
const workerError = (cdp, js) => inWorker(cdp, `try { await (async () => { ${js} })();
    return null; } catch (e) { return String(e.message ?? e); }`);
const events = (cdp) => inWorker(cdp, `return await self.events();`);
async function waitEvent(cdp, pred, what, ms = 10000) {
  return until(async () => (await events(cdp)).find(pred), ms, what);
}

// velocity://extensions (the manager tab).
async function openManager(tab) {
  if (!/^(chrome|velocity):\/\/extensions/.test(await tab.url())) await tab.go('velocity://extensions');
  await until(() => tab.eval(`!!document.getElementById('list')`), 10000, 'extensions page');
}
const cards = (tab) => tab.eval(`[...document.querySelectorAll('.card')].map((c) =>
    ({id: c.dataset.id, state: c.dataset.state, text: c.innerText}))`);
const send = (tab, message, ...args) =>
    tab.eval(`send(${JSON.stringify(message)}, ...${JSON.stringify(args)})`);
const toolbar = async (tab, windowId = 0) => (await send(tab, 'testToolbar', windowId)).items ?? [];
// The puzzle menu's rows.
const menuRows = async (tab, windowId = 0) => (await send(tab, 'testToolbar', windowId)).menu ?? [];
// The right-click menu of an extension's icon: [{command, label, enabled}].
const iconMenu = async (tab, id) => (await send(tab, 'testIconMenu', 0, id)).items ?? [];
const iconCommand = async (tab, id, command) => (await send(tab, 'testIconCommand', 0, id, command)).ok;

let extId;
let pageTab;     // the web page tab the extension opens
let managerTabId;
let browser = launch([`--velocity-test-load-extension=${EXT}`, 'velocity://extensions']);
let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);

  await check('Its new access is explained in plain language before approval', async () => {
    await openManager(tab);
    const c = await until(async () => (await cards(tab)).find((x) =>
        x.text.includes('VELOCITY e2e API extension')), 20000, 'extension listed');
    extId = c.id;
    expect(c.state === 'waiting', `state ${c.state}`);
    for (const want of ['See the address and title of every open tab',
                        'Add items to the menu you get when you right-click a page',
                        'Show notifications on your desktop',
                        'only after you click the extension',
                        'Insert scripts into the sites it can access']) {
      expect(c.text.includes(want), `card lacks "${want}": ${c.text}`);
    }
    expect(!(await workerTarget(cdp)), 'worker started before approval');
    return 'tabs, contextMenus, notifications and activeTab explained; nothing running';
  });

  await check('Puzzle menu lists it (waiting); after approval it is on but not pinned', async () => {
    const before = (await menuRows(tab)).find((r) => r.id === extId);
    expect(before?.state === 'waiting' && !before.pinned && !before.canPin,
           `before approval: ${JSON.stringify(before)}`);
    expect(!(await toolbar(tab)).some((i) => i.id === extId), 'icon before approval');
    await send(tab, 'approve', extId);
    const row = await until(async () => (await menuRows(tab)).find((r) =>
        r.id === extId && r.state === 'on'), 10000, 'turned on');
    expect(!row.pinned && row.canPin && row.hasAction, JSON.stringify(row));
    await until(() => workerTarget(cdp), 20000, 'worker');
    await sleep(500);
    expect(!(await toolbar(tab)).some((i) => i.id === extId), 'new extension pinned by default');
    return JSON.stringify(row);
  });

  await check('Pinning (icon right-click or menu row) puts its icon on the toolbar', async () => {
    const menu = await iconMenu(tab, extId);
    const labels = menu.map((m) => m.label);
    expect(labels[0] === 'VELOCITY e2e API extension' && !menu[0].enabled,
           `header: ${JSON.stringify(menu[0])}`);
    for (const want of ['Pin to toolbar', 'Turn off', 'Manage extension', 'Remove…']) {
      expect(labels.includes(want), `menu lacks "${want}": ${labels}`);
    }
    expect(await iconCommand(tab, extId, 'pin'), 'pin refused');
    const item = await until(async () => (await toolbar(tab)).find((i) => i.id === extId),
                             5000, 'toolbar icon');
    expect(item.title === 'API test' && item.hasIcon && item.visible, JSON.stringify(item));
    expect(item.popup, 'no popup set');
    const row = (await menuRows(tab)).find((r) => r.id === extId);
    expect(row.pinned, 'row not pinned');
    expect((await iconMenu(tab, extId)).some((m) => m.label === 'Unpin from toolbar'),
           'no Unpin entry once pinned');
    return `${labels.join(' | ')}; pinned icon: ${JSON.stringify(item)}`;
  });

  await check('chrome.tabs: create, query, update, remove, with events', async () => {
    managerTabId = await inWorker(cdp, `
        const [t] = await chrome.tabs.query({active: true, lastFocusedWindow: true});
        return t.id;`);
    pageTab = await inWorker(cdp, `
        const t = await chrome.tabs.create({url: '${PAGE}one', active: true});
        return t.id;`);
    const loaded = await waitEvent(cdp, (e) => e.type === 'tabs.onUpdated' && e.tabId === pageTab,
                                   'onUpdated complete');
    expect(loaded.url === PAGE + 'one' && loaded.title === 'page one', JSON.stringify(loaded));
    await waitEvent(cdp, (e) => e.type === 'tabs.onCreated' && e.tabId === pageTab, 'onCreated');
    await waitEvent(cdp, (e) => e.type === 'tabs.onActivated' && e.tabId === pageTab, 'onActivated');
    const found = await inWorker(cdp, `
        return (await chrome.tabs.query({url: '${PAGE}*'})).map((t) => t.id);`);
    expect(found.length === 1 && found[0] === pageTab, `query: ${found}`);
    const all = await inWorker(cdp, `return (await chrome.tabs.query({})).map((t) => t.url);`);
    expect(all.some((u) => u.startsWith('velocity://extensions')),
           `manager tab url not shown as velocity://: ${all}`);
    expect(!all.some((u) => u.startsWith('chrome://')), `chrome:// url leaked: ${all}`);
    // A throwaway tab: open, navigate, close.
    const extra = await inWorker(cdp, `
        return (await chrome.tabs.create({url: '${PAGE}two', active: false})).id;`);
    await waitEvent(cdp, (e) => e.type === 'tabs.onUpdated' && e.tabId === extra, 'extra loaded');
    await inWorker(cdp, `await chrome.tabs.update(${extra}, {url: '${PAGE}three'});`);
    await waitEvent(cdp, (e) => e.type === 'tabs.onUpdated' && e.tabId === extra &&
                                e.url === PAGE + 'three', 'update navigated');
    await inWorker(cdp, `await chrome.tabs.remove(${extra});`);
    await waitEvent(cdp, (e) => e.type === 'tabs.onRemoved' && e.tabId === extra, 'onRemoved');
    return `page tab ${pageTab}; manager tab ${managerTabId}; ${all.length} tabs listed`;
  });

  await check('Extensions can only open web pages and their own pages', async () => {
    const refused = [];
    for (const url of ['velocity://settings', 'chrome://settings', 'file:///etc/passwd',
                       'javascript:alert(1)']) {
      const err = await workerError(cdp, `await chrome.tabs.create({url: '${url}'});`);
      expect(err, `${url} was opened`);
      refused.push(url);
    }
    const err = await workerError(cdp, `await chrome.tabs.update(${pageTab}, {url: 'velocity://history'});`);
    expect(err, 'tabs.update to velocity:// was allowed');
    const own = await inWorker(cdp, `
        const t = await chrome.tabs.create({url: 'popup.html', active: false});
        await chrome.tabs.remove(t.id); return t.pendingUrl ?? t.url;`);
    expect(own.startsWith(`chrome-extension://${extId}/`), own);
    return `refused ${refused.length}; own page ${own.split('/').pop()} allowed`;
  });

  await check('chrome.windows: getAll, create, remove, with events', async () => {
    const before = await inWorker(cdp, `return (await chrome.windows.getAll({populate: true}))
        .map((w) => ({id: w.id, tabs: w.tabs.length, type: w.type, incognito: w.incognito}));`);
    expect(before.length === 1 && before[0].tabs >= 2 && before[0].type === 'normal' &&
           !before[0].incognito, JSON.stringify(before));
    const win = await inWorker(cdp, `return (await chrome.windows.create({url: '${PAGE}win'})).id;`);
    await waitEvent(cdp, (e) => e.type === 'windows.onCreated' && e.windowId === win,
                    'windows.onCreated');
    const n = await inWorker(cdp, `return (await chrome.windows.getAll()).length;`);
    expect(n === 2, `${n} windows`);
    const err = await workerError(cdp, `await chrome.windows.create({incognito: true});`);
    expect(err, 'private window opened by an extension');
    await inWorker(cdp, `await chrome.windows.remove(${win});`);
    await waitEvent(cdp, (e) => e.type === 'windows.onRemoved' && e.windowId === win,
                    'windows.onRemoved');
    // The page tab is active in the remaining window again.
    await inWorker(cdp, `await chrome.tabs.update(${pageTab}, {active: true});`);
    return `window ${win} opened and closed; private refused`;
  });

  await check('Badge text, colour and title show on its toolbar icon (per tab too)', async () => {
    await inWorker(cdp, `
        await chrome.action.setBadgeText({text: '7'});
        await chrome.action.setBadgeBackgroundColor({color: '#d00'});
        await chrome.action.setTitle({title: 'Seven things'});`);
    let item = await until(async () => (await toolbar(tab)).find((i) =>
        i.id === extId && i.badge === '7'), 5000, 'badge 7');
    expect(item.title === 'Seven things', JSON.stringify(item));
    await inWorker(cdp, `await chrome.action.setBadgeText({tabId: ${pageTab}, text: 'T'});`);
    item = await until(async () => (await toolbar(tab)).find((i) =>
        i.id === extId && i.badge === 'T'), 5000, 'per-tab badge on the active tab');
    const got = await inWorker(cdp, `return [await chrome.action.getBadgeText({}),
        await chrome.action.getBadgeText({tabId: ${pageTab}})];`);
    expect(got[0] === '7' && got[1] === 'T', JSON.stringify(got));
    await inWorker(cdp, `await chrome.action.setBadgeText({tabId: ${pageTab}, text: ''});
                         await chrome.action.setBadgeText({text: ''});`);
    return 'global "7", per-tab "T" on the active tab, title changed';
  });

  await check('action.setIcon with ImageData updates the icon', async () => {
    await inWorker(cdp, `
        const c = new OffscreenCanvas(16, 16); const g = c.getContext('2d');
        g.fillStyle = '#0a0'; g.fillRect(0, 0, 16, 16);
        await chrome.action.setIcon({imageData: g.getImageData(0, 0, 16, 16)});`);
    const item = (await toolbar(tab)).find((i) => i.id === extId);
    expect(item?.hasIcon, JSON.stringify(item));
    return 'setIcon accepted (renderer bindings convert ImageData)';
  });

  await check('activeTab: no page access before the click', async () => {
    const err = await workerError(cdp, `await chrome.scripting.executeScript(
        {target: {tabId: ${pageTab}}, func: () => document.title});`);
    expect(err && /permission|access/i.test(err) && !/undefined/.test(err),
           `expected an access error, got: ${err}`);
    return err.slice(0, 100);
  });

  await check('Clicking its icon opens its popup over the current page', async () => {
    const r = await send(tab, 'testClickAction', 0, extId);
    expect(r.ok, 'click refused');
    const popup = await until(async () => (await targets(cdp)).find((t) =>
        t.url === `chrome-extension://${extId}/popup.html`), 10000, 'popup target');
    const opened = await waitEvent(cdp, (e) => e.type === 'popupOpened', 'popup script ran');
    expect(opened.url === PAGE + 'one', `popup saw tab ${opened.url}`);
    await evalIn(cdp, popup.targetId, 'window.close()');
    await until(async () => !(await targets(cdp)).some((t) => t.targetId === popup.targetId),
                5000, 'popup closed by window.close()');
    return `popup (${popup.type}) saw ${opened.url}; closed itself`;
  });

  await check('Unpinned, its popup opens under the puzzle button; pinned, under its icon', async () => {
    let r = await send(tab, 'testToolbar', 0);
    expect(r.popupAnchor === 'icon', `pinned popup anchor ${r.popupAnchor}`);
    expect(await iconCommand(tab, extId, 'unpin'), 'unpin refused');
    await until(async () => !(await toolbar(tab)).some((i) => i.id === extId), 5000, 'icon gone');
    expect((await send(tab, 'testClickAction', 0, extId)).ok, 'menu-row click refused');
    const popup = await until(async () => (await targets(cdp)).find((t) =>
        t.url === `chrome-extension://${extId}/popup.html`), 10000, 'popup target');
    r = await send(tab, 'testToolbar', 0);
    expect(r.popupAnchor === 'menu', `unpinned popup anchor ${r.popupAnchor}`);
    await evalIn(cdp, popup.targetId, 'window.close()');
    expect(await iconCommand(tab, extId, 'pin'), 'pin refused');
    await until(async () => (await toolbar(tab)).some((i) => i.id === extId), 5000, 'icon back');
    return 'icon when pinned, puzzle button when not';
  });

  await check('activeTab: the click grants access to that tab', async () => {
    const title = await inWorker(cdp, `const [r] = await chrome.scripting.executeScript(
        {target: {tabId: ${pageTab}}, func: () => document.title}); return r.result;`);
    expect(title === 'page one', title);
    return `executeScript read "${title}"`;
  });

  await check('tabs.sendMessage reaches a script in the tab; sender.tab is set', async () => {
    await inWorker(cdp, `await chrome.scripting.executeScript({target: {tabId: ${pageTab}},
        func: () => {
          chrome.runtime.onMessage.addListener((m, s, reply) => { reply({echo: m.x}); });
          chrome.runtime.onConnect.addListener((port) => port.onMessage.addListener(
              (m) => port.postMessage({echo: m.x, name: port.name})));
          chrome.runtime.sendMessage({type: 'fromPage'});
        }});`);
    const r = await inWorker(cdp, `return await chrome.tabs.sendMessage(${pageTab}, {x: 5});`);
    expect(r?.echo === 5, JSON.stringify(r));
    const from = await waitEvent(cdp, (e) => e.type === 'fromPage', 'message from the page');
    expect(from.tabId === pageTab && from.url === PAGE + 'one', JSON.stringify(from));
    const port = await inWorker(cdp, `return await new Promise((ok) => {
        const p = chrome.tabs.connect(${pageTab}, {name: 'chan'});
        p.onMessage.addListener((m) => ok(m)); p.onDisconnect.addListener(() => ok('closed'));
        p.postMessage({x: 7}); setTimeout(() => ok('no reply'), 3000); });`);
    expect(port?.echo === 7 && port.name === 'chan', `connect: ${JSON.stringify(port)}`);
    return `reply ${JSON.stringify(r)}; sender.tab.id ${from.tabId}; port reply ${JSON.stringify(port)}`;
  });

  await check('Without a popup, clicking sends action.onClicked with the tab', async () => {
    await inWorker(cdp, `await chrome.action.setPopup({popup: ''});`);
    expect((await send(tab, 'testClickAction', 0, extId)).ok, 'click refused');
    const e = await waitEvent(cdp, (x) => x.type === 'action.onClicked', 'onClicked');
    expect(e.tabId === pageTab && e.url === PAGE + 'one', JSON.stringify(e));
    const err = await workerError(cdp, `await chrome.action.setPopup({popup: 'https://example.com/'});`);
    expect(err, 'a web page was accepted as popup');
    await inWorker(cdp, `await chrome.action.setPopup({popup: 'popup.html'});`);
    return `onClicked for tab ${e.tabId}; web-page popup refused`;
  });

  await check('Right-click menu: its items appear for the matching context', async () => {
    const ids = async (spec) => (await send(tab, 'testMenuItems', pageTab, spec)).items
        .filter((i) => i.extensionId === extId).map((i) => i.id).sort();
    const page = await until(async () => {
      const x = await ids({});
      return x.length && x;
    }, 10000, 'menu items');
    expect(JSON.stringify(page) === '["check-item","page-item"]', `page: ${page}`);
    const link = await ids({linkUrl: PAGE + 'linked'});
    expect(JSON.stringify(link) === '["link-item"]', `link: ${link}`);
    const sel = await ids({selection: 'velocity'});
    expect(JSON.stringify(sel) === '["sel-item"]', `selection: ${sel}`);
    return `page ${page}; link ${link}; selection ${sel}`;
  });

  await check('Picking an item sends contextMenus.onClicked (checkbox toggles)', async () => {
    let r = await send(tab, 'testClickMenuItem', pageTab, {selection: 'velocity'}, extId, 'sel-item');
    expect(r.ok, 'item not found');
    const e = await waitEvent(cdp, (x) => x.type === 'contextMenus.onClicked' &&
                                         x.menuItemId === 'sel-item', 'onClicked');
    expect(e.selectionText === 'velocity' && e.tabId === pageTab &&
           e.pageUrl === PAGE + 'one', JSON.stringify(e));
    r = await send(tab, 'testClickMenuItem', pageTab, {}, extId, 'check-item');
    const c = await waitEvent(cdp, (x) => x.type === 'contextMenus.onClicked' &&
                                         x.menuItemId === 'check-item', 'checkbox onClicked');
    expect(c.checked === true, JSON.stringify(c));
    // update / remove
    await inWorker(cdp, `await chrome.contextMenus.update('page-item', {title: 'Renamed'});
                         await chrome.contextMenus.remove('link-item');`);
    const items = (await send(tab, 'testMenuItems', pageTab, {linkUrl: PAGE + 'x'})).items;
    expect(!items.some((i) => i.id === 'link-item'), 'removed item still shown');
    const renamed = (await send(tab, 'testMenuItems', pageTab, {})).items
        .find((i) => i.id === 'page-item');
    expect(renamed?.title === 'Renamed', JSON.stringify(renamed));
    return 'selection item got the text; checkbox now checked; update/remove work';
  });

  await check('Its contextMenus items for "action" show on its icon menu only', async () => {
    await inWorker(cdp, `await new Promise((ok) => chrome.contextMenus.create(
        {id: 'icon-item', title: 'API test: icon & more', contexts: ['action']}, ok));`);
    await send(tab, 'testClickAction', 0, extId);  // the page tab is active
    const menu = await until(async () => {
      const m = await iconMenu(tab, extId);
      return m.some((x) => x.command === 'item:icon-item') && m;
    }, 5000, 'action item on the icon menu');
    const item = menu.find((x) => x.command === 'item:icon-item');
    expect(item.label === 'API test: icon && more', JSON.stringify(item));
    expect(!menu.some((x) => ['item:page-item', 'item:check-item'].includes(x.command)),
           `page items on the icon menu: ${JSON.stringify(menu)}`);
    const page = (await send(tab, 'testMenuItems', pageTab, {})).items;
    expect(!page.some((i) => i.id === 'icon-item'), 'action item on the page menu');
    expect(await iconCommand(tab, extId, 'item:icon-item'), 'item refused');
    const e = await waitEvent(cdp, (x) => x.type === 'contextMenus.onClicked' &&
                                         x.menuItemId === 'icon-item', 'onClicked');
    expect(e.tabId === pageTab && e.pageUrl === PAGE + 'one', JSON.stringify(e));
    return `icon menu: ${menu.map((m) => m.label).join(' | ')}; onClicked for tab ${e.tabId}`;
  });

  await check('"Manage extension" opens velocity://extensions at its card', async () => {
    expect(await iconCommand(tab, extId, 'manage'), 'manage refused');
    const t = await until(async () => (await targets(cdp)).find((x) => x.type === 'page' &&
        x.url.replace(/^velocity:/, 'chrome:') === `chrome://extensions/?id=${extId}`), 5000, 'manager tab');
    const focused = await until(() => evalIn(cdp, t.targetId,
        `document.querySelector('.card.focus')?.dataset.id`), 10000, 'focused card');
    expect(focused === extId, `focused ${focused}`);
    await cdp.send('Target.closeTarget', {targetId: t.targetId});
    return `opened ${t.url}; its card highlighted`;
  });

  await check('No extension menu items on VELOCITY pages', async () => {
    const items = (await send(tab, 'testMenuItems', managerTabId, {})).items;
    expect(items.length === 0, JSON.stringify(items));
    return 'velocity://extensions right-click: no extension items';
  });

  await check('Notifications go to the desktop, with the extension named', async () => {
    await inWorker(cdp, `await chrome.notifications.create('n1', {type: 'basic',
        iconUrl: 'icon32.png', title: 'Hello <b>there</b>', message: 'World & more'});`);
    const n = await until(() => desktop().find((e) => e.call === 'Notify' &&
        e.summary === 'Hello <b>there</b>'), 8000, 'Notify call');
    expect(n.body.startsWith('World &amp; more') && n.body.includes('VELOCITY e2e API extension'),
           `body ${JSON.stringify(n.body)}`);
    expect(n.image, 'icon not passed');
    const all = await inWorker(cdp, `return await chrome.notifications.getAll();`);
    expect(all.n1 === true, JSON.stringify(all));
    return `summary ${n.summary}; body ${JSON.stringify(n.body)}; icon sent`;
  });

  await check('Clicking it on the desktop sends notifications.onClicked; clear() closes it', async () => {
    const id = desktop().filter((e) => e.call === 'Notify').at(-1).id;
    execFileSync('gdbus', ['call', '--session', '--dest', 'org.freedesktop.Notifications',
                           '--object-path', '/org/freedesktop/Notifications',
                           '--method', 'com.velocity.Test.Click', String(id)]);
    await waitEvent(cdp, (e) => e.type === 'notifications.onClicked' && e.id === 'n1', 'onClicked');
    await inWorker(cdp, `await chrome.notifications.create('n2', {type: 'basic',
        iconUrl: 'icon16.png', title: 'Second', message: 'two'});`);
    await until(() => desktop().find((e) => e.call === 'Notify' && e.summary === 'Second'),
                8000, 'second Notify');
    const cleared = await inWorker(cdp, `return await chrome.notifications.clear('n2');`);
    expect(cleared === true, `clear returned ${cleared}`);
    await until(() => desktop().filter((e) => e.call === 'CloseNotification').length, 5000,
                'CloseNotification');
    return 'onClicked n1; n2 closed on the desktop';
  });

  await check('Turning it off removes its icon and menu items', async () => {
    await openManager(tab);
    await send(tab, 'turnOff', extId);
    await until(async () => !(await toolbar(tab)).some((i) => i.id === extId), 5000, 'icon gone');
    const items = (await send(tab, 'testMenuItems', pageTab, {})).items;
    expect(!items.some((i) => i.extensionId === extId), 'menu items while off');
    expect(!(await send(tab, 'testClickAction', 0, extId)).ok, 'click worked while off');
    await send(tab, 'approve', extId);
    await until(async () => (await toolbar(tab)).some((i) => i.id === extId), 5000, 'icon back');
    return 'off: no icon, no menu items; on: back';
  });

  await check('The puzzle menu opens, follows pin/unpin while open, and closes', async () => {
    await send(tab, 'testToggleMenu', 0);
    const rows = await until(async () => {
      const n = (await send(tab, 'testToolbar', 0)).menuOpen;
      return n > 0 && n;
    }, 5000, 'menu open');
    expect(await iconCommand(tab, extId, 'unpin'), 'unpin refused');
    expect(await iconCommand(tab, extId, 'pin'), 'pin refused');
    await sleep(300);
    const after = (await send(tab, 'testToolbar', 0)).menuOpen;
    expect(after === rows, `rows ${rows} -> ${after}`);
    await send(tab, 'testToggleMenu', 0);
    await until(async () => (await send(tab, 'testToolbar', 0)).menuOpen === -1, 5000,
                'menu closed');
    return `${rows} row(s); rebuilt after pin changes; closed`;
  });

  await check('Puzzle menu / icon menu: turn off and on again; pin kept', async () => {
    expect(await iconCommand(tab, extId, 'turnOff'), 'turnOff refused');
    let row = await until(async () => (await menuRows(tab)).find((r) =>
        r.id === extId && r.state === 'off'), 5000, 'off');
    expect(row.pinned && !(await toolbar(tab)).some((i) => i.id === extId),
           `off: ${JSON.stringify(row)}`);
    expect((await iconMenu(tab, extId)).some((m) => m.command === 'turnOn'), 'no Turn on entry');
    expect(await iconCommand(tab, extId, 'turnOn'), 'turnOn refused');
    await until(async () => (await toolbar(tab)).some((i) => i.id === extId), 5000, 'icon back');
    await openManager(tab);
    const c = (await cards(tab)).find((x) => x.id === extId);
    expect(c.state === 'on', c.state);
    return 'off: no icon, still pinned; on: icon back; manager agrees';
  });

  await check('New access granted to it is in velocity://security', async () => {
    await tab.go('velocity://security');
    const text = await until(async () => {
      const t = await tab.eval(`document.body.innerText`);
      return t.includes('VELOCITY e2e API extension') && t;
    }, 10000, 'security events');
    expect(text.includes('You turned on an extension'), 'no turn-on entry');
    return 'turn-on entries present';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

// Second run: a private window. Extensions see nothing of it.
browser = launch(['--private', PAGE + 'private']);
cdp = null;
try {
  cdp = await connect(PROFILE);
  await check('Private windows: no tabs, windows, menu items or icons for extensions', async () => {
    const tab = await attachPage(cdp);
    await until(async () => (await tab.url()).startsWith(PAGE), 10000, 'private page');
    await sleep(2000);
    const sw = (await workerTarget(cdp)) && await readyWorker(cdp);
    if (sw) {
      const seen = await evalIn(cdp, sw.targetId, `(async () => ({
          tabs: (await chrome.tabs.query({})).map((t) => t.url),
          windows: (await chrome.windows.getAll()).length}))()`);
      expect(!seen.tabs.some((u) => u?.includes('/private')), `private tab seen: ${seen.tabs}`);
      expect(seen.windows === 0, `${seen.windows} windows seen`);
    }
    await tab.go('velocity://extensions');
    await until(() => tab.eval(`!!document.getElementById('list')`), 10000, 'extensions page');
    expect(await tab.eval(`!document.getElementById('private').hidden`), 'no private note');
    const tb = await send(tab, 'testToolbar', 0);
    expect(!tb.items?.length && !tb.menu?.length,
           `private toolbar: ${JSON.stringify(tb)}`);
    return sw ? 'worker running but sees no private tab or window' : 'extension not running';
  });
} catch (e) {
  results.push({name: 'harness (private)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

// Third run: the pin survived the restart; Remove… from the icon menu.
browser = launch(['velocity://extensions']);
cdp = null;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  await openManager(tab);
  await check('Pins are saved: its icon is back after a restart', async () => {
    const item = await until(async () => (await toolbar(tab)).find((i) => i.id === extId),
                             15000, 'pinned icon after restart');
    return JSON.stringify(item);
  });
  await check('Remove… (icon menu) removes it and its pin; logged', async () => {
    expect(await iconCommand(tab, extId, 'remove'), 'remove refused');
    await until(async () => !(await menuRows(tab)).some((r) => r.id === extId), 5000, 'gone');
    expect(!(await toolbar(tab)).some((i) => i.id === extId), 'icon left behind');
    await tab.go('velocity://security');
    const text = await until(async () => {
      const t = await tab.eval(`document.body.innerText`);
      return t.includes('Extension removed') && t;
    }, 10000, 'removal logged');
    expect(text.includes('VELOCITY e2e API extension'), 'log lacks the name');
    return 'gone from menu and toolbar; "Extension removed" in velocity://security';
  });
} catch (e) {
  results.push({name: 'harness (restart)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

// Fourth run: added again, it starts unpinned and waiting for approval.
browser = launch([`--velocity-test-load-extension=${EXT}`, 'velocity://extensions']);
cdp = null;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  await openManager(tab);
  await check('Added again: unpinned, waiting for approval', async () => {
    const row = await until(async () => (await menuRows(tab)).find((r) => r.id === extId),
                            20000, 'listed again');
    expect(row.state === 'waiting' && !row.pinned, JSON.stringify(row));
    expect(!(await toolbar(tab)).some((i) => i.id === extId), 'icon shown');
    return JSON.stringify(row);
  });
} catch (e) {
  results.push({name: 'harness (re-add)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

notifyd.kill();
server.close();
const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
if (failed) fs.writeFileSync(path.join(os.tmpdir(), 'velocity-e2e-extension-apis.log'), log);
fs.rmSync(PROFILE, {recursive: true, force: true});
fs.rmSync(EXT, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
