// End-to-end checks for extension support: stage 1 (unpacked loading,
// content scripts, MV3 service worker, chrome.storage, chrome.runtime
// messaging, isolation rules) and stage 2 (velocity://extensions,
// deny-by-default approval, signed .crx installs, security log).
// Run via scripts/e2e/run.sh extensions.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {attachPage, connect, sleep, until} from './cdp.mjs';
import {buildCrx} from './crx3.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const HERE = path.dirname(fileURLToPath(import.meta.url));
const EXT_SRC = path.join(HERE, 'data/test_extension');
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
// Loaded from a copy: unpacked extensions are read from their folder.
const EXT = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-ext-'));
fs.cpSync(EXT_SRC, EXT, {recursive: true});
// The page's file dialog can't be scripted: test runs read the "picked"
// path from this file (--velocity-test-pick-file, dev builds only).
const PICK = path.join(EXT, '..', path.basename(EXT) + '.pick');
// A small extension packed and signed as a .crx.
const CRX_SRC = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-crxsrc-'));
fs.writeFileSync(path.join(CRX_SRC, 'manifest.json'), JSON.stringify({
  manifest_version: 3, name: 'VELOCITY e2e packed extension', version: '2.0',
  permissions: ['alarms'], host_permissions: ['https://example.com/*'],
}));
const {crx: CRX_BYTES, id: CRX_ID} = buildCrx(CRX_SRC);
const CRX = path.join(CRX_SRC, '..', path.basename(CRX_SRC) + '.crx');
fs.writeFileSync(CRX, CRX_BYTES);
const BAD_CRX = CRX.replace(/\.crx$/, '-tampered.crx');
const tampered = Buffer.from(CRX_BYTES);
tampered[tampered.length - 40] ^= 0xff;  // inside the zip: signature no longer matches
fs.writeFileSync(BAD_CRX, tampered);
const results = [];
let log = '';

const server = http.createServer((req, res) => {
  res.writeHead(200, {'content-type': 'text/html'});
  res.end('<!doctype html><title>plain page</title><p>hello</p>');
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PAGE = `http://127.0.0.1:${server.address().port}/`;

function launch(extraArgs, profile = PROFILE) {
  const p = spawn(BIN, [`--user-data-dir=${profile}`, '--velocity-test-automation-port=0',
    '--no-first-run', `--velocity-test-pick-file=${PICK}`, ...extraArgs],
    {stdio: ['ignore', 'ignore', 'pipe']});
  p.stderr.on('data', (d) => { log += d; });
  return p;
}

async function stop(p) {
  p.kill('SIGTERM');
  await Promise.race([new Promise((r) => p.once('exit', r)), sleep(8000)]);
  if (p.exitCode === null) p.kill('SIGKILL');
  // The DevTools port file is rewritten by the next run.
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

async function workerTarget(cdp) {
  const {targetInfos} = await cdp.send('Target.getTargets');
  return targetInfos.find((t) => t.type === 'service_worker' &&
                                 t.url.startsWith('chrome-extension://'));
}

async function evalIn(cdp, targetId, expression) {
  const {sessionId} = await cdp.send('Target.attachToTarget', {targetId, flatten: true});
  const r = await cdp.send('Runtime.evaluate',
      {expression, awaitPromise: true, returnByValue: true}, sessionId);
  await cdp.send('Target.detachFromTarget', {sessionId}).catch(() => {});
  if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails.exception?.description));
  return r.result.value;
}

const dataset = (tab) => tab.eval(`({...document.documentElement.dataset})`);

// velocity://extensions helpers.
const PAGE_EXT = 'velocity://extensions';
async function openManager(tab) {
  if (!/^(chrome|velocity):\/\/extensions/.test(await tab.url())) await tab.go(PAGE_EXT);
  await until(() => tab.eval(`!!document.getElementById('list')`), 10000, 'extensions page');
}
const cards = (tab) => tab.eval(`[...document.querySelectorAll('.card')].map((c) =>
    ({id: c.dataset.id, state: c.dataset.state, text: c.innerText}))`);
const cardFor = async (tab, id) => (await cards(tab)).find((c) => c.id === id);
async function stateOf(tab, id, want, ms = 10000) {
  return until(async () => {
    const c = await cardFor(tab, id);
    return c && c.state === want && c;
  }, ms, `${id} to be "${want}"`);
}
async function press(tab, id, action, times = 1) {
  for (let i = 0; i < times; i++) {
    const ok = await tab.eval(`(() => {
      const b = document.querySelector('.card[data-id="${id}"] [data-action="${action}"]');
      if (!b) return false; b.click(); return true; })()`);
    expect(ok, `no "${action}" button for ${id}`);
  }
}
async function pickAndAdd(tab, buttonId, file) {
  fs.writeFileSync(PICK, file);
  await tab.eval(`document.getElementById('status').hidden = true,
                  document.getElementById('${buttonId}').click()`);
  return until(async () => tab.eval(`(() => { const s = document.getElementById('status');
      return !s.hidden && s.textContent; })()`), 15000, 'install result');
}
async function noContentScript(tab) {
  await tab.go(PAGE + '?' + Date.now());
  await sleep(2500);
  return !(await dataset(tab)).velocityExt;
}

let extId;
let installedAt;
let browser = launch([`--velocity-test-load-extension=${EXT}`, 'about:blank']);
let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);

  await check('A new extension arrives turned off: nothing of it runs', async () => {
    await openManager(tab);
    const c = await until(async () => (await cards(tab)).find((x) =>
        x.text.includes('VELOCITY e2e test extension')), 20000, 'extension listed');
    extId = c.id;
    expect(/^[a-p]{32}$/.test(extId), `odd extension id ${extId}`);
    expect(c.state === 'waiting', `state ${c.state}`);
    expect(!(await workerTarget(cdp)), 'its service worker started before approval');
    expect(await noContentScript(tab), 'content script ran before approval');
    return `${extId} waiting for approval; no worker, no content script`;
  });

  await check('velocity://extensions shows its access in plain language', async () => {
    await openManager(tab);
    const c = await cardFor(tab, extId);
    for (const want of ['every website', 'Store its own data on this computer',
                        'Approve and turn on', 'From folder']) {
      expect(c.text.includes(want), `card lacks "${want}": ${c.text}`);
    }
    return 'every website + storage, before turning on';
  });

  await check('Approving it on velocity://extensions turns it on; its worker starts', async () => {
    await press(tab, extId, 'approve');
    await stateOf(tab, extId, 'on');
    const sw = await until(() => workerTarget(cdp), 20000, 'extension service worker');
    expect(new URL(sw.url).host === extId, `worker of ${sw.url}`);
    return `on; worker ${new URL(sw.url).pathname}`;
  });

  await check('chrome.storage works in the worker (runtime.onInstalled ran)', async () => {
    const sw = await workerTarget(cdp);
    const v = await until(() => evalIn(cdp, sw.targetId,
        `chrome.storage.local.get(['installedAt','reason'])`).then((x) => x.installedAt && x),
        10000, 'installedAt in storage');
    expect(v.reason === 'install', `reason ${v.reason}`);
    installedAt = v.installedAt;
    return `installedAt=${installedAt}, reason=${v.reason}`;
  });

  await check('Content script runs on a web page, in its own world', async () => {
    await tab.go(PAGE);
    const d = await until(async () => {
      const x = await dataset(tab);
      return x.velocityExt && x;
    }, 15000, 'content-script marker');
    expect(d.velocityExtApis === 'function,object', `APIs seen by content script: ${d.velocityExtApis}`);
    // Variables of the content script's world aren't visible to the page,
    // and the page itself gets no extension APIs.
    const pageView = await tab.eval(
        `[typeof window.__velocityContentSecret, typeof globalThis.chrome?.storage].join(',')`);
    expect(pageView === 'undefined,undefined', `page world sees ${pageView}`);
    return 'injected; page world sees no extension APIs or content-script variables';
  });

  await check('chrome.runtime messaging: content script <-> service worker', async () => {
    const d = await until(async () => {
      const x = await dataset(tab);
      return x.velocityReply && x;
    }, 15000, 'reply from worker');
    expect(!d.velocityReply.startsWith('error'), d.velocityReply);
    const r = JSON.parse(d.velocityReply);
    expect(r.pong === true && r.count >= 1, d.velocityReply);
    expect(r.installedAt === installedAt, 'reply should carry the stored install time');
    expect(r.from?.startsWith(PAGE), `sender.url ${r.from}`);
    return `reply count=${r.count}, sender=${r.from}`;
  });

  await check('Web pages cannot load the extension\'s files (not web-accessible)', async () => {
    expect(extId, 'extension id unknown (worker never started)');
    const r = await tab.eval(`fetch('chrome-extension://${extId}/sw.js').then(
        (x) => 'loaded ' + x.status, (e) => 'blocked')`);
    expect(r === 'blocked', r);
    // Control: the file the extension does list in web_accessible_resources
    // loads, so "blocked" above is the policy, not a broken scheme.
    const pub = await tab.eval(`fetch('chrome-extension://${extId}/public.txt').then(
        (x) => x.text(), (e) => 'blocked')`);
    expect(pub.trim() === 'public file', `web-accessible file: ${pub}`);
    return 'sw.js blocked; listed public.txt loads';
  });

  await check('Extensions never run on VELOCITY pages', async () => {
    expect(extId, 'extension id unknown (worker never started)');
    for (const page of ['velocity://settings', PAGE_EXT]) {
      await tab.go(page);
      await sleep(2500);
      const d = await dataset(tab);
      expect(!d.velocityExt, `content script ran on ${page}`);
    }
    return 'velocity://settings and velocity://extensions untouched (manifest asks for <all_urls>)';
  });

  await check('Extensions can\'t read local files (file:// pages)', async () => {
    const file = path.join(EXT, 'local.html');
    fs.writeFileSync(file, '<!doctype html><title>local</title><p>local file');
    await tab.go('file://' + file);
    await until(async () => (await tab.url()).startsWith('file://'), 10000, 'file page');
    await sleep(2500);
    const d = await dataset(tab);
    expect(!d.velocityExt, 'content script ran on a file:// page');
    return 'file:// page untouched (manifest asks for <all_urls>)';
  });

  await check('Turning it off stops it; turning it on again restores it', async () => {
    await openManager(tab);
    await press(tab, extId, 'turnOff');
    await stateOf(tab, extId, 'off');
    expect(await noContentScript(tab), 'content script ran while off');
    await openManager(tab);
    await press(tab, extId, 'approve');
    await stateOf(tab, extId, 'on');
    await tab.go(PAGE + '?again');
    await until(async () => (await dataset(tab)).velocityExt, 15000, 'content script back');
    return 'off: no injection; on: injected again';
  });

  await check('An update asking for more access turns it off until approved', async () => {
    const manifest = JSON.parse(fs.readFileSync(path.join(EXT, 'manifest.json')));
    manifest.permissions.push('alarms');
    fs.writeFileSync(path.join(EXT, 'manifest.json'), JSON.stringify(manifest, null, 2));
    await openManager(tab);
    await press(tab, extId, 'reload');
    const c = await stateOf(tab, extId, 'more', 15000);
    expect(c.text.includes('New: it now also asks to') && c.text.includes('Run on a schedule'),
           `card: ${c.text}`);
    expect(await noContentScript(tab), 'content script ran while awaiting approval');
    await openManager(tab);
    await press(tab, extId, 'approve');
    await stateOf(tab, extId, 'on');
    return 'off with "Run on a schedule" shown as new; on after approval';
  });

  await check('A signed .crx installs (verified), turned off until approved', async () => {
    await openManager(tab);
    const msg = await pickAndAdd(tab, 'install-crx', CRX);
    expect(msg.startsWith('Added "VELOCITY e2e packed extension"'), msg);
    const c = await stateOf(tab, CRX_ID, 'waiting');
    for (const want of ['example.com', 'Run on a schedule', 'Signed package']) {
      expect(c.text.includes(want), `card lacks "${want}": ${c.text}`);
    }
    return `${CRX_ID} (id from its signing key) waiting for approval`;
  });

  await check('A tampered .crx and a non-package are refused', async () => {
    await openManager(tab);
    const bad = await pickAndAdd(tab, 'install-crx', BAD_CRX);
    expect(/signature doesn't match/.test(bad), bad);
    const junk = path.join(EXT, 'public.txt');
    const notCrx = await pickAndAdd(tab, 'install-crx', junk);
    expect(/isn't a valid extension package/.test(notCrx), notCrx);
    expect((await cards(tab)).length === 2, 'something extra got installed');
    return 'tampered: bad signature; text file: not a package';
  });

  await check('Removing it deletes it and its stored data', async () => {
    await openManager(tab);
    await press(tab, extId, 'remove', 2);
    await until(async () => !(await cardFor(tab, extId)), 10000, 'card gone');
    await until(async () => !(await workerTarget(cdp)), 10000, 'worker gone');
    // Same folder again = same id. Its storage starts empty.
    const msg = await pickAndAdd(tab, 'load-unpacked', EXT);
    expect(msg.startsWith('Added'), msg);
    await stateOf(tab, extId, 'waiting');
    await press(tab, extId, 'approve');
    await stateOf(tab, extId, 'on');
    const sw = await until(() => workerTarget(cdp), 20000, 'worker after re-adding');
    const v = await until(() => evalIn(cdp, sw.targetId,
        `chrome.storage.local.get(['installedAt','count'])`).then((x) => x.installedAt && x),
        10000, 'installedAt after re-adding');
    expect(v.installedAt !== installedAt && !v.count, `old data survived: ${JSON.stringify(v)}`);
    installedAt = v.installedAt;
    return 'removed; re-added from the folder with empty storage';
  });

  await check('Installs, approvals, refusals and removals are in velocity://security', async () => {
    await tab.go('velocity://security');
    const text = await until(async () => {
      const t = await tab.eval(`document.body.innerText`);
      return t.includes('Extension removed') && t;
    }, 10000, 'security events');
    const want = ['Extension added', 'You turned on an extension', 'You turned off an extension',
                  'asks for more access', 'Refused to install an extension', 'Extension removed',
                  'VELOCITY e2e test extension', 'VELOCITY e2e packed extension'];
    const missing = want.filter((w) => !text.includes(w));
    expect(!missing.length, `missing: ${missing.join(', ')}`);
    return `${want.length} expected entries present`;
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

// Second run, same profile, no load switch: the extension comes back from
// the profile, with its stored data.
browser = launch([PAGE]);
cdp = null;
try {
  cdp = await connect(PROFILE);
  await check('Installed extension and its storage survive a restart', async () => {
    const sw = await until(() => workerTarget(cdp), 20000, 'worker after restart');
    expect(new URL(sw.url).host === extId, `different id ${sw.url}`);
    const v = await evalIn(cdp, sw.targetId, `chrome.storage.local.get(['installedAt','count'])`);
    expect(v.installedAt === installedAt, `installedAt ${v.installedAt} vs ${installedAt}`);
    const tab = await attachPage(cdp);
    await openManager(tab);
    await stateOf(tab, extId, 'on');
    await stateOf(tab, CRX_ID, 'waiting');
    return `same id, installedAt kept, count=${v.count}; approvals kept (packed one still waiting)`;
  });
} catch (e) {
  results.push({name: 'harness (restart)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

// Third run: a private window. Extensions are never active there.
browser = launch(['--private', PAGE]);
cdp = null;
try {
  cdp = await connect(PROFILE);
  await check('No content scripts in private windows', async () => {
    const tab = await attachPage(cdp);
    await until(async () => (await tab.url()).startsWith(PAGE), 10000, 'page loaded');
    await sleep(2500);
    const d = await dataset(tab);
    expect(!d.velocityExt, 'content script ran in a private window');
    await openManager(tab);
    expect(await tab.eval(`!document.getElementById('private').hidden`),
           'no private-window note on velocity://extensions');
    return 'private page untouched; manager says extensions never run here';
  });
} catch (e) {
  results.push({name: 'harness (private)', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  await stop(browser);
}

await check('Switches that loosen extension rules are refused at startup', async () => {
  const refused = [];
  for (const flag of ['--extensions-on-chrome-urls', '--extensions-on-extension-urls',
                      '--allowlisted-extension-id=abc', '--disable-extensions-file-access-check']) {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-flag-'));
    const p = spawn(BIN, [`--user-data-dir=${dir}`, flag, 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe']});
    let err = '';
    p.stderr.on('data', (d) => { err += d; });
    const code = await Promise.race([new Promise((r) => p.once('exit', r)),
                                     sleep(8000).then(() => 'running')]);
    if (code === 'running') p.kill('SIGKILL');
    fs.rmSync(dir, {recursive: true, force: true});
    expect(code === 1 && /refuses insecure switch/.test(err), `${flag}: exit ${code}`);
    refused.push(flag);
  }
  return `${refused.length} refused`;
});

server.close();
const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
if (failed) fs.writeFileSync(path.join(os.tmpdir(), 'velocity-e2e-extensions.log'), log);
fs.rmSync(PROFILE, {recursive: true, force: true});
fs.rmSync(EXT, {recursive: true, force: true});
for (const f of [PICK, CRX, BAD_CRX]) fs.rmSync(f, {force: true});
fs.rmSync(CRX_SRC, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
