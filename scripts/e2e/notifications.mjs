// End-to-end checks for web notifications. Run via
// scripts/e2e/run.sh notifications (hidden KWin session with its own
// D-Bus). fake_notifyd.py plays the desktop's notification service and
// records what VELOCITY sends; it can also "click" a notification.
import {execFileSync, spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const DIR = path.dirname(fileURLToPath(import.meta.url));
const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const DESKTOP_LOG = path.join(PROFILE, 'desktop.jsonl');
const results = [];

const PAGE = `<!doctype html><title>notify</title><script>
  window.events = [];
  window.notify = (title, body, icon) => {
    const n = new Notification(title, icon ? {body, icon} : {body});
    n.onshow = () => events.push('show');
    n.onclick = () => events.push('click');
    n.onclose = () => events.push('close');
    window.last = n;
    return Notification.permission;
  };
</script>`;
const server = http.createServer((req, res) => {
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(PAGE);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const ORIGIN = `http://localhost:${server.address().port}`;

const notifyd = spawn('python3', ['-I', path.join(DIR, 'fake_notifyd.py'), DESKTOP_LOG],
                      {stdio: 'ignore'});
const desktop = () => fs.existsSync(DESKTOP_LOG)
    ? fs.readFileSync(DESKTOP_LOG, 'utf8').trim().split('\n').map((l) => JSON.parse(l)) : [];
await until(() => desktop().some((e) => e.call === 'ready'), 10000, 'fake notification service');

const browser = spawn(BIN, [
  `--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--no-first-run', 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe']});
let log = '';
browser.stderr.on('data', (d) => { log += d; });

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
  const settings = async (js) => {
    await load('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('perm-defaults')`), 10000, 'settings');
    await sleep(400);
    return tab.eval(js);
  };

  await check('Sites can ask for notifications', async () => {
    await load(ORIGIN + '/');
    const s = await tab.eval(`navigator.permissions.query({name: 'notifications'}).then((p) => p.state)`);
    expect(s === 'prompt', s);
    return s;
  });
  await check('Allowed: shown on the desktop with the site named and text escaped', async () => {
    await settings(`send('setSitePermission', '${ORIGIN}', 'notifications', 'allow')`);
    await load(ORIGIN + '/');
    const perm = await tab.eval(`notify('New <b>message</b>', 'Hi & <i>bye</i>')`);
    expect(perm === 'granted', `permission ${perm}`);
    const n = await until(() => desktop().find((e) => e.call === 'Notify'), 8000, 'Notify call');
    expect(n.app === 'VELOCITY', `app ${n.app}`);
    expect(n.summary === 'New <b>message</b>', `summary ${n.summary}`);
    expect(n.body === 'Hi &amp; &lt;i&gt;bye&lt;/i&gt;\nlocalhost', `body ${JSON.stringify(n.body)}`);
    expect(n.actions.includes('default'), 'no click action');
    await until(() => tab.eval(`events.includes('show')`), 5000, 'show event');
    return `summary "${n.summary}", body ${JSON.stringify(n.body)}`;
  });
  await check('Clicking it on the desktop reaches the page', async () => {
    const id = desktop().filter((e) => e.call === 'Notify').at(-1).id;
    execFileSync('gdbus', ['call', '--session', '--dest', 'org.freedesktop.Notifications',
                           '--object-path', '/org/freedesktop/Notifications',
                           '--method', 'com.velocity.Test.Click', String(id)]);
    await until(() => tab.eval(`events.includes('click')`), 5000, 'click event');
    return 'click event fired';
  });
  await check('Closing from the page removes it from the desktop', async () => {
    await tab.eval(`notify('Second', 'two')`);
    await until(() => desktop().filter((e) => e.call === 'Notify').length >= 2, 8000, '2nd Notify');
    await tab.eval('last.close()');
    const closed = await until(() => desktop().find((e) => e.call === 'CloseNotification'),
                               5000, 'CloseNotification');
    return `closed id ${closed.id}`;
  });
  await check('The site\'s icon is shown (decoded in the page process, size-capped)', async () => {
    await tab.eval(`notify('With icon', 'x', 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAABgAAAAYCAYAAADgdz34AAAAJUlEQVR4nGM4oaHxn5aYYdSCUQtGLRi1YNSCUQtGLRi1YGhYAADdJ7P94pSU6wAAAABJRU5ErkJggg==')`);
    const n = await until(() => desktop().find((e) => e.call === 'Notify' && e.summary === 'With icon'), 8000, 'Notify call');
    expect(n.image, 'no image-data hint');
    const [w, h, ch, bytes] = n.image;
    expect(w === 24 && h === 24 && ch === 4 && bytes === 24 * 24 * 4, `image ${JSON.stringify(n.image)}`);
    return `${w}×${h} RGBA`;
  });
  await check('Blocked: nothing reaches the desktop', async () => {
    await settings(`send('setSitePermission', '${ORIGIN}', 'notifications', 'block')`);
    await load(ORIGIN + '/');
    const before = desktop().filter((e) => e.call === 'Notify').length;
    const perm = await tab.eval(`notify('Should not show', 'x')`);
    await sleep(1500);
    const after = desktop().filter((e) => e.call === 'Notify').length;
    expect(perm === 'denied' && after === before, `permission ${perm}, notifies ${before}->${after}`);
    return 'denied, nothing sent';
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  cdp?.close();
  browser.kill('SIGTERM');
  await sleep(1500);
  notifyd.kill();
  server.close();
}

const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
