// End-to-end checks for site permissions. Run via
// scripts/e2e/run.sh permissions (hidden KWin session, throwaway profile).
// The prompt is a native bubble the test can't click, so decisions are made
// through Settings' own handlers; the page side (permissions API, real
// getUserMedia with Chromium's fake camera) is checked as a site sees it.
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

const PAGE = `<!doctype html><title>perm</title><script>
  window.query = (name) => navigator.permissions.query({name}).then((s) => s.state);
  window.camera = () => Promise.race([
    navigator.mediaDevices.getUserMedia({video: true}).then((s) => {
      const t = s.getVideoTracks()[0]; const label = t.label; t.stop(); return 'got ' + label; },
      (e) => 'refused ' + e.name + (window.verbose ? ': ' + e.message : '')),
    new Promise((r) => setTimeout(() => r('waiting (prompt)'), 3000))]);
</script>`;
const server = http.createServer((req, res) => {
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(PAGE);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const ORIGIN = `http://localhost:${server.address().port}`;

const browser = spawn(BIN, [
  `--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--use-fake-device-for-media-stream', '--no-first-run', 'about:blank'],
  {stdio: ['ignore', 'ignore', 'pipe']});
let log = '';
browser.stderr.on('data', (d) => { log += d; if (process.env.VELOCITY_E2E_LOG) fs.appendFileSync(process.env.VELOCITY_E2E_LOG, d); });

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
  const tab = await attachPage(cdp);
  const load = async (url) => {
    await tab.go(url);
    await sleep(300);
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 20000, url);
  };
  const site = () => load(ORIGIN + '/');
  const settings = async (js) => {
    await load('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('perm-defaults')`), 10000, 'settings');
    await sleep(400);
    return tab.eval(js);
  };
  const setSite = (type, value) =>
      settings(`send('setSitePermission', '${ORIGIN}', '${type}', '${value}')`);

  await check('Sites can ask now (camera, mic, location: "prompt"; notifications still denied)', async () => {
    await site();
    const s = {};
    for (const n of ['camera', 'microphone', 'geolocation', 'notifications']) s[n] = await tab.eval(`query('${n}')`);
    expect(s.camera === 'prompt' && s.microphone === 'prompt' && s.geolocation === 'prompt',
           JSON.stringify(s));
    expect(s.notifications === 'denied', `notifications ${s.notifications}`);
    return JSON.stringify(s);
  });
  await check('A camera request waits for the prompt (page stays responsive)', async () => {
    await site();
    const r = await tab.eval('camera()');
    expect(r === 'waiting (prompt)', r);
    expect(await tab.eval('1+1') === 2, 'page stuck');
    return r;
  });
  await check('Allowed in Settings: getUserMedia gets the (fake) camera', async () => {
    await setSite('camera', 'allow');
    await site();
    expect(await tab.eval(`query('camera')`) === 'granted', 'not granted');
    const r = await tab.eval('window.verbose = true; camera()');
    expect(r.startsWith('got '), r);
    return r;
  });
  await check('Settings lists the site with its answer', async () => {
    const state = await settings(`send('sitePermissions')`);
    const entry = state.sites.find((s) => s.origin.includes('localhost'));
    expect(entry && entry.settings.camera === 'allow', JSON.stringify(state.sites));
    return `${entry.origin}: camera ${entry.settings.camera}`;
  });
  await check('Blocked: refused at once; Reset: asks again', async () => {
    await setSite('camera', 'block');
    await site();
    const r = await tab.eval('camera()');
    expect(r === 'refused NotAllowedError', r);
    await setSite('camera', 'default');
    await site();
    expect(await tab.eval(`query('camera')`) === 'prompt', 'not back to prompt');
    return 'blocked → NotAllowedError, reset → prompt';
  });
  await check('"Don\'t allow any site" default for location', async () => {
    await settings(`send('setDefaultPermission', 'location', 'block')`);
    await site();
    const s = await tab.eval(`query('geolocation')`);
    expect(s === 'denied', s);
    await settings(`send('setDefaultPermission', 'location', 'ask')`);
    await site();
    expect(await tab.eval(`query('geolocation')`) === 'prompt', 'not back to ask');
    return 'denied, then prompt again';
  });
  await check('Settings refuses made-up permissions and values', async () => {
    const before = JSON.stringify(await settings(`send('sitePermissions')`));
    await tab.eval(`send('setSitePermission', 'javascript:alert(1)', 'camera', 'allow')`);
    await tab.eval(`send('setSitePermission', '${ORIGIN}', 'notifications', 'allow')`);
    await tab.eval(`send('setSitePermission', '${ORIGIN}', 'camera', 'sure')`);
    await tab.eval(`send('setDefaultPermission', 'camera', 'allow')`);
    const after = JSON.stringify(await tab.eval(`send('sitePermissions')`));
    expect(before === after, `changed: ${after}`);
    return '4/4 refused';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  cdp?.close();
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
