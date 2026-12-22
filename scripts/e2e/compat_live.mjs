// Opt-in, needs the internet: real-world compatibility run (stage 5).
// Adds popular extensions from the real Chrome Web Store and Firefox
// Add-ons through velocity://store, approves each, then exercises it:
// its background starts and stays up without errors, its toolbar popup
// opens and renders, and (where there's a simple probe) it does its job on
// a real page. Prints a table for docs/EXTENSIONS.md.
//   COMPAT=cws|amo (default cws)  COMPAT_ONLY=<name,name>  COMPAT_OUT=<file.json>
// Run via scripts/e2e/run.sh compat_live (one store per run: the hidden
// session has a 10-minute limit).
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const STORE = process.env.COMPAT ?? 'cws';
const SITE = 'https://example.com/';
// A request ad blockers block.
const AD = 'https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js';

// Where each probe runs: a page that stays light whatever the browser's
// colour scheme (example.com and danluu.com turn dark by themselves under VELOCITY's default
// "dark websites", so Dark Reader rightly leaves it alone).
const PROBE_SITE = {dark: 'https://www.gnu.org/gnu/about-gnu.html', ads: SITE};
const PROBES = {
  // Page made dark?
  dark: `(async () => {
    for (let i = 0; i < 20; i++) {
      const lum = (el) => {
        const c = getComputedStyle(el).backgroundColor.match(/[\\d.]+/g)?.map(Number) ?? [];
        return c.length >= 3 && (c[3] ?? 1) !== 0 ? c[0] + c[1] + c[2] : null;
      };
      const l = lum(document.body) ?? lum(document.documentElement) ?? 765;
      const dark = l < 200;
      const styled = !!document.querySelector('style.darkreader, meta[name="darkreader"]');
      if (dark || styled) return 'page darkened';
      await new Promise((r) => setTimeout(r, 500));
    }
    return 'FAIL: page not darkened (' + JSON.stringify({
      bg: getComputedStyle(document.body).backgroundColor,
      htmlBg: getComputedStyle(document.documentElement).backgroundColor,
      prefersDark: matchMedia('(prefers-color-scheme: dark)').matches,
      colorScheme: getComputedStyle(document.documentElement).colorScheme,
      meta: document.querySelector('meta[name=color-scheme]')?.content ?? null,
      wasEnabled: sessionStorage.getItem('__darkreader__wasEnabledForHost'),
      text: getComputedStyle(document.body).color,
      dr: [...document.querySelectorAll('[class*=darkreader],[name*=darkreader]')].length,
      styles: document.querySelectorAll('style').length}) + ')';
  })()`,
  // A known ad script blocked?
  ads: `fetch(${JSON.stringify(AD)}, {mode: 'no-cors'}).then(() => 'FAIL: ad request went through',
                                                              () => 'ad request blocked')`,
};

const LISTS = {
  cws: [
    {name: 'uBlock Origin Lite', key: 'ddkjiahejlhfcafbddmgiahcphecmpfh', probe: 'ads'},
    {name: 'Dark Reader', key: 'eimadpbcbfnmbkopoojfekhnkhdbieeh', probe: 'dark'},
    {name: 'Bitwarden', key: 'nngceckbapebfimnlniiiahkandclblb'},
    {name: 'Proton Pass', key: 'ghmbeldphafepmbegfdlkpapadhbakde'},
    {name: '1Password', key: 'aeblfdkhhhdcdjpifhhbdiojplfjncoa'},
    {name: 'Privacy Badger', key: 'pkehgijcmpdhfbdbbnkijodmdjhbjlgp'},
    {name: 'SponsorBlock', key: 'mnjggcdmjocbbbhaepdhchncahnbgone'},
    {name: 'Google Translate', key: 'aapbdbdomjkkjkaonfhkkikfgjllcleb'},
    {name: 'uBlock Origin (MV2)', key: 'cjpalhdlnbpafiamejdnhcphjbkeiagm', probe: 'ads'},
    // Last: its button gathers every tab into its own page.
    {name: 'OneTab', key: 'chphlpgkkbolifaimnlloiipkdnihall'},
  ],
  amo: [
    {name: 'uBlock Origin', key: 'ublock-origin', probe: 'ads'},
    {name: 'Dark Reader', key: 'darkreader', probe: 'dark'},
    {name: 'Bitwarden', key: 'bitwarden-password-manager'},
    {name: 'Proton Pass', key: 'proton-pass'},
    {name: 'Privacy Badger', key: 'privacy-badger17'},
    {name: 'SponsorBlock', key: 'sponsorblock'},
    {name: 'Simple Translate', key: 'simple-translate'},
    {name: 'Tree Style Tab', key: 'tree-style-tab'},
    {name: 'Firefox Multi-Account Containers', key: 'multi-account-containers'},
    {name: 'OneTab', key: 'onetab'},
  ],
};
let list = LISTS[STORE];
if (process.env.COMPAT_ONLY) {
  const only = process.env.COMPAT_ONLY.split(',');
  list = list.filter((e) => only.includes(e.name) || only.includes(e.key));
}

let log = '';
const p = spawn(BIN, [`--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--no-first-run', 'velocity://store'], {stdio: ['ignore', 'ignore', 'pipe']});
p.stderr.on('data', (d) => {
  log += d;
  if (process.env.E2E_BROWSER_LOG) fs.appendFileSync(process.env.E2E_BROWSER_LOG, d);
});
const crashed = () => /FATAL|Check failed|NOTREACHED/.test(log);

const internal = (url) => url.replace(/^velocity:\/\//, 'chrome://');
const targets = async (cdp) => (await cdp.send('Target.getTargets')).targetInfos
    .map((t) => ({...t, url: internal(t.url)}));
// Errors the target has logged so far (the inspector replays them on
// Runtime.enable), plus the value of `expression` if given.
async function inspect(cdp, targetId, expression) {
  const {sessionId} = await cdp.send('Target.attachToTarget', {targetId, flatten: true});
  const errors = [];
  const worlds = [];
  const listener = (m) => {
    if (m.sessionId !== sessionId) return;
    if (m.method === 'Runtime.executionContextCreated') {
      const c = m.params.context;
      if (c.auxData?.type === 'isolated') worlds.push(c.name || c.origin);
    }
    if (m.method === 'Runtime.exceptionThrown') {
      const d = m.params.exceptionDetails;
      errors.push((d.exception?.description ?? d.text).split('\n')[0]);
    } else if (m.method === 'Runtime.consoleAPICalled' && m.params.type === 'error') {
      errors.push(m.params.args.map((a) => a.value ?? a.description ?? '').join(' ').split('\n')[0]);
    }
  };
  cdp.listeners.push(listener);
  let value;
  try {
    await Promise.race([cdp.send('Runtime.enable', {}, sessionId), sleep(5000)]);
    await sleep(800);
    if (expression) {
      const r = await Promise.race([
        cdp.send('Runtime.evaluate', {expression, awaitPromise: true, returnByValue: true}, sessionId),
        sleep(20000).then(() => ({result: {value: 'FAIL: no answer'}}))]);
      value = r.exceptionDetails ? 'FAIL: ' + (r.exceptionDetails.exception?.description ?? '')
          .split('\n')[0] : r.result.value;
    }
  } finally {
    cdp.listeners.splice(cdp.listeners.indexOf(listener), 1);
    await cdp.send('Target.detachFromTarget', {sessionId}).catch(() => {});
  }
  return {errors: [...new Set(errors)], value, worlds: [...new Set(worlds)]};
}

const rows = [];
let cdp;
try {
  cdp = await connect(PROFILE);
  let tab = await attachPage(cdp);
  const page = async (url, ready) => {
    await tab.go(url);
    await until(() => tab.eval(ready), 30000, url);
  };
  const store = () => page('velocity://store', `typeof send === 'function' && !!document.getElementById('link')`);
  await store();
  expect(!(await tab.eval(`send('state')`)).testStore, 'test store in use');

  for (const e of list) {
    console.error('>> ' + e.name);
    const row = {store: STORE, name: e.name, key: e.key};
    rows.push(row);
    try {
      // A tab of our own each time (extensions open welcome tabs, and
      // some close or take over tabs).
      if (!(await targets(cdp)).some((t) => t.targetId === tab.targetId)) tab = await attachPage(cdp);
      for (const t of await targets(cdp)) {
        if (t.type === 'page' && t.targetId !== tab.targetId) {
          await cdp.send('Target.closeTarget', {targetId: t.targetId}).catch(() => {});
        }
      }
      await store();
      // Install.
      let id;
      if (STORE === 'cws') {
        id = e.key;
        const r = await tab.eval(`send('add', ${JSON.stringify(id)})`);
        if (r.error) throw new Error(r.error);
      } else {
        const card = await tab.eval(`send('firefoxDetail', ${JSON.stringify(e.key)})`);
        if (card.error) throw new Error(card.error);
        row.missing = card.missing;
        row.version = card.version;
        id = card.id;
        const r = await tab.eval(`send('addFirefox', ${JSON.stringify(card.guid)})`);
        if (r.error) throw new Error(r.error);
      }
      row.id = id;
      const job = await until(async () => {
        const j = (await tab.eval(`send('state')`)).jobs.find((x) => x.id === id);
        return j?.done && j;
      }, 150000, 'install');
      row.notes = job.notes ?? [];
      if (job.error) {
        row.result = 'refused';
        row.detail = job.error;
        continue;
      }
      // Approve (velocity://extensions), as the user would.
      await page('velocity://extensions', `typeof send === 'function' && !!document.getElementById('list')`);
      await tab.eval(`send('approve', ${JSON.stringify(id)})`);
      await until(() => tab.eval(`!!document.querySelector('.card[data-id="${id}"][data-state="on"]')`),
                  15000, 'turned on');
      const card = await tab.eval(`document.querySelector('.card[data-id="${id}"]').innerText`);
      row.version ??= (card.match(/Version (\S+)/) || [])[1];
      row.unsupported = (card.match(/may not work: (.*)/) || [])[1] ?? '';
      // Background: up, and what it logged.
      await sleep(4000);
      const own = (t) => t.url.startsWith(`chrome-extension://${id}/`);
      const bg = (await targets(cdp)).find((t) => own(t) && (t.type === 'service_worker' ||
          t.type === 'background_page' || t.url.endsWith('_generated_background_page.html') ||
          /background/.test(t.url)));
      if (bg) {
        const r = await inspect(cdp, bg.targetId, '1 + 1');
        row.background = r.value === 2 ? `${bg.type} up` : `${bg.type}: ${r.value}`;
        row.bgErrors = r.errors;
      } else {
        row.background = 'none running';
      }
      // A real page: its content scripts, and the probe.
      await page(SITE, `document.readyState === 'complete'`);
      await sleep(2500);
      if (e.probe) {
        if (PROBE_SITE[e.probe] !== SITE) {
          await page(PROBE_SITE[e.probe], `document.readyState === 'complete'`);
          await sleep(2500);
        }
        row.worlds = (await inspect(cdp, tab.targetId)).worlds;
        if (process.env.COMPAT_BG_EVAL) {
          const w = (await targets(cdp)).find((t) => own(t) && t.type === 'service_worker');
          if (w) row.bgEval = JSON.stringify((await inspect(cdp, w.targetId, process.env.COMPAT_BG_EVAL)).value).slice(0, 1500);
        }
        row.probe = await Promise.race([
          tab.eval(PROBES[e.probe]).catch((err) => 'FAIL: ' + err.message),
          sleep(25000).then(async () => 'FAIL: no answer (page: ' +
              await Promise.race([tab.eval('location.href + " " + document.readyState'), sleep(3000)]) + ')')]);
      }
      // Its toolbar popup (clicked from velocity://extensions, where the
      // test hook is; the popup renders the same over any page).
      await page('velocity://extensions', `typeof send === 'function' && !!document.getElementById('list')`);
      const before = new Set((await targets(cdp)).map((t) => t.targetId));
      const pop = await tab.eval(`send('testClickAction', 0, ${JSON.stringify(id)})`);
      if (pop?.ok) {
        const popup = await until(async () => (await targets(cdp)).find((t) => own(t) &&
            !before.has(t.targetId) && t.type !== 'service_worker'), 8000, 'popup').catch(() => null);
        if (popup) {
          await sleep(2500);
          const r = await inspect(cdp, popup.targetId,
              `document.body ? document.body.innerText.trim().length + ' chars, ' +
               document.querySelectorAll('*').length + ' elements' : 'no body'`);
          row.popup = r.value;
          row.popupErrors = r.errors;
          await cdp.send('Target.closeTarget', {targetId: popup.targetId}).catch(() => {});
        } else {
          row.popup = 'opened nothing (action.onClicked or a tab)';
        }
      } else {
        row.popup = 'no toolbar action';
      }
      row.result = 'installed';
    } catch (err) {
      row.result = row.result ?? 'error';
      row.detail = err.message;
    } finally {
      if (crashed()) {
        row.crash = log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0];
        break;
      }
    }
  }
} catch (err) {
  rows.push({name: 'harness', result: 'error', detail: err.message});
} finally {
  try { cdp?.close(); } catch {}
  p.kill('SIGTERM');
  await Promise.race([new Promise((r) => p.once('exit', r)), sleep(8000)]);
  if (p.exitCode === null) p.kill('SIGKILL');
}

function expect(cond, msg) { if (!cond) throw new Error(msg); }
for (const r of rows) {
  console.log(`\n== ${r.name} (${r.store} ${r.key}) ${r.version ?? ''}: ${r.result}` +
              (r.detail ? ` — ${r.detail}` : ''));
  for (const k of ['missing', 'unsupported', 'notes', 'background', 'bgErrors', 'worlds', 'bgEval', 'probe', 'popup',
                   'popupErrors', 'crash']) {
    const v = r[k];
    if (v === undefined || (Array.isArray(v) && !v.length) || v === '') continue;
    console.log(`   ${k}: ${Array.isArray(v) ? v.join(' | ') : v}`);
  }
}
if (process.env.COMPAT_OUT) fs.writeFileSync(process.env.COMPAT_OUT, JSON.stringify(rows, null, 1));
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(rows.some((r) => r.crash) ? 1 : 0);
