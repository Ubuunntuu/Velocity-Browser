// Opt-in, needs the internet: adds a real extension from the real Chrome
// Web Store (Google's update server and packages, the store's publisher
// signature checked) through velocity://store's paste-a-link form, and
// checks it lands turned off, waiting for approval. Sends Google only the
// extension's id and VELOCITY's Chromium version (no cookies).
// Run via scripts/e2e/run.sh store_live.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
// uBlock Origin Lite (MV3).
const ID = process.env.STORE_LIVE_ID ?? 'ddkjiahejlhfcafbddmgiahcphecmpfh';
const results = [];
let log = '';
const p = spawn(BIN, [`--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--no-first-run', 'velocity://store'], {stdio: ['ignore', 'ignore', 'pipe']});
p.stderr.on('data', (d) => { log += d; });
const expect = (cond, msg) => { if (!cond) throw new Error(msg); };
let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  await until(() => tab.eval(`typeof send === 'function' && !!document.getElementById('link')`),
              15000, 'store page');
  const state = await tab.eval(`send('state')`);
  expect(!state.testStore, 'test store in use');
  await tab.eval(`document.getElementById('link').value =
      'https://chromewebstore.google.com/detail/x/${ID}';
      document.getElementById('add').requestSubmit()`);
  const job = await until(async () => {
    const s = await tab.eval(`send('state')`);
    const j = s.jobs.find((x) => x.id === ID);
    return j?.done && j;
  }, 120000, 'install from the real store');
  results.push({name: 'Real store package: publisher signature verified, installed',
                ok: !job.error, detail: job.error || job.name});
  const s = await tab.eval(`send('state')`);
  const it = s.installed.find((x) => x.id === ID);
  results.push({name: 'It is off, waiting for approval', ok: it?.state === 'waiting',
                detail: JSON.stringify(it)});

  // The real store's own page calls its private API (webstorePrivate) as
  // soon as an extension's page opens; a function VELOCITY didn't refuse
  // once crashed the browser there. Open the page, let its scripts run,
  // then call the function that crashed directly.
  await tab.go(`https://chromewebstore.google.com/detail/x/${ID}`);
  await until(() => tab.eval(`location.host === 'chromewebstore.google.com' &&
                              document.readyState === 'complete'`),
              60000, 'the real store page');
  await sleep(8000);
  const banner = await tab.eval(`new Promise((resolve) => {
    if (!chrome.webstorePrivate) return resolve('no webstorePrivate');
    chrome.webstorePrivate.shouldShowEnterprisePromotionBanner(() =>
        resolve(chrome.runtime.lastError?.message ?? 'answered'));
  })`);
  // chrome.management (the store asks it which extensions you have) needs
  // a //chrome-only delegate and once crashed the browser here too.
  const mgmt = await tab.eval(`new Promise((resolve) => {
    if (!chrome.management) return resolve('no management');
    chrome.management.getAll(() =>
        resolve(chrome.runtime.lastError?.message ?? 'answered'));
  })`);
  results.push({name: "The store's extension page opens; its private API answers no, no crash",
                ok: /not supported/i.test(banner) && await tab.eval('1 + 1') === 2,
                detail: banner});
  results.push({name: 'chrome.management answers no instead of crashing',
                ok: /not supported|no management/i.test(mgmt) && await tab.eval('1 + 1') === 2,
                detail: mgmt});

  // The store's own button: says "Add to VELOCITY", and clicking it adds
  // the extension through the same checks (here Dark Reader, not yet in).
  const BUTTON_ID = process.env.STORE_LIVE_BUTTON_ID ?? 'eimadpbcbfnmbkopoojfekhnkhdbieeh';
  await tab.go(`https://chromewebstore.google.com/detail/x/${BUTTON_ID}`);
  // Wait for the store's own script to be ready (its button works), then
  // the label must already be ours: never "Add to Chrome" afterwards.
  await until(() => tab.eval(`document.readyState === 'complete'`), 60000, 'store page');
  await sleep(4000);
  const label = await tab.eval(`(() => {
      const b = [...document.querySelectorAll('button')].find((b) =>
          /^Add to /.test(b.innerText.trim()));
      return b ? b.innerText.trim() : 'no button'; })()`);
  results.push({name: 'The store\'s button says "Add to VELOCITY"',
                ok: label === 'Add to VELOCITY', detail: label});
  const {sessionId: sid} = await cdp.send('Target.attachToTarget',
                                          {targetId: tab.targetId, flatten: true});
  // A real (trusted) mouse click: the store ignores script-made clicks.
  const box = await tab.eval(`(() => {
      const b = [...document.querySelectorAll('button')].find((b) =>
          /^Add to /.test(b.innerText.trim()));
      b.scrollIntoView({block: 'center'});
      const r = b.getBoundingClientRect();
      return {x: r.x + r.width / 2, y: r.y + r.height / 2}; })()`);
  for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) {
    await cdp.send('Input.dispatchMouseEvent', {type, x: box.x, y: box.y,
        button: 'left', clickCount: type === 'mouseMoved' ? 0 : 1}, sid);
  }
  // It opens velocity://store (progress), then the extension's card.
  await until(async () => (await cdp.send('Target.getTargets')).targetInfos.some((t) =>
      t.type === 'page' && /^(chrome|velocity):\/\/(store|extensions)\/\?id=/.test(t.url) &&
      t.url.includes(BUTTON_ID)), 30000, 'its progress / approval tab');
  await tab.go('velocity://store');
  const added = await until(async () => {
    if (!await tab.eval(`typeof send === 'function'`)) return false;
    const s = await tab.eval(`send('state')`);
    return s.installed?.find((x) => x.id === BUTTON_ID);
  }, 120000, 'the extension added from the store button');
  results.push({name: "Clicking it: verified, added turned off, waiting for approval",
                ok: added.state === 'waiting', detail: `${added.name} ${added.version}: ${added.state}`});

  // Approve it the way the user does (the card's button), then browse with
  // a real-world extension running: it uses APIs the test extensions don't.
  await tab.go('velocity://extensions');
  await until(() => tab.eval(`!!document.querySelector('.card[data-id="${ID}"] [data-action="approve"]')`),
              15000, 'its card');
  await tab.eval(`document.querySelector('.card[data-id="${ID}"] [data-action="approve"]').click()`);
  await tab.go('velocity://store');
  const on = await until(async () => {
    if (!await tab.eval(`typeof send === 'function'`)) return false;
    const s = await tab.eval(`send('state')`);
    return s.installed.find((x) => x.id === ID && x.state === 'on');
  }, 15000, 'it to be on');
  for (const site of ['https://example.com/', 'https://en.wikipedia.org/wiki/Web_browser',
                      `https://chromewebstore.google.com/detail/x/${ID}`]) {
    await tab.go(site);
    await until(() => tab.eval(`document.readyState === 'complete'`), 60000, site);
    await sleep(4000);
  }
  results.push({name: 'Approved and on; browsing 3 sites with it running, no crash',
                ok: !!on && await tab.eval('1 + 1') === 2, detail: on?.version});
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  p.kill('SIGTERM');
  await Promise.race([new Promise((r) => p.once('exit', r)), sleep(8000)]);
  if (p.exitCode === null) p.kill('SIGKILL');
}
const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
