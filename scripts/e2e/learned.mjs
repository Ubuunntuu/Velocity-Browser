// End-to-end checks for learned tracker blocking. Run via
// scripts/e2e/run.sh learned (hidden KWin session, throwaway profile).
// *.localhost names are separate sites that all reach this test server.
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
const PNG = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==', 'base64');

let port;
const url = (host, p) => `http://${host}.localhost:${port}${p}`;
const server = http.createServer((req, res) => {
  const host = (req.headers.host || '').split('.')[0];
  const p = req.url.split('?')[0];
  if (p === '/pixel.png') {
    // An identifying cookie, as a tracker would set it from every site.
    const id = 'Ux7' + Math.random().toString(36).slice(2) + 'Q9z';
    res.writeHead(200, {'content-type': 'image/png',
                        'set-cookie': `tid=${id}; SameSite=None; Secure; Max-Age=600`});
    res.end(PNG);
    return;
  }
  if (p === '/own.png') { res.writeHead(200, {'content-type': 'image/png'}); res.end(PNG); return; }
  if (p === '/embed.html') {
    // The tracker's own frame loading its own resource.
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<img src="${url(host, '/own.png')}" onload="parent.postMessage('embed loaded', '*')"
                  onerror="parent.postMessage('embed blocked', '*')">`);
    return;
  }
  res.writeHead(200, {'content-type': 'text/html'});
  const tracker = new URLSearchParams(req.url.split('?')[1] || '').get('t') || 't';
  res.end(`<!doctype html><title>${host}</title><script>
    window.result = new Promise((r) => {
      const i = new Image();
      i.onload = () => r('loaded'); i.onerror = () => r('blocked');
      i.src = '${url(tracker, '/pixel.png')}?' + Math.random();
    });
    window.embed = new Promise((r) => {
      addEventListener('message', (e) => r(e.data));
      const f = document.createElement('iframe');
      f.src = '${url(tracker, '/embed.html')}';
      document.documentElement.append(f);
    });
  </script>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
port = server.address().port;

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
  const visit = async (site, tracker = 't') => {
    await tab.go(url(site, `/?t=${tracker}`));
    await sleep(300);
    await until(async () => (await tab.eval('document.readyState')) === 'complete', 20000, site);
    const r = await Promise.race([tab.eval('window.result'), sleep(8000).then(() => 'timeout')]);
    await sleep(400);  // cookie report reaches the browser
    return r;
  };
  const settings = async (js) => {
    await tab.go('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('learn_trackers')`), 10000, 'settings');
    await sleep(500);
    return tab.eval(js);
  };
  const learned = () => settings(`send('get').then((s) => s.learned_trackers)`);

  await check('Not learned after 2 sites', async () => {
    expect(await visit('a') === 'loaded', 'tracker blocked too early on a');
    expect(await visit('b') === 'loaded', 'tracker blocked too early on b');
    const l = await learned();
    expect(!l.includes('t.localhost'), `learned already: ${l}`);
    return 'still loading on a and b';
  });
  await check('Learned on the 3rd site, listed in Settings', async () => {
    await visit('c');
    const l = await until(async () => { const x = await learned(); return x.includes('t.localhost') && x; },
                          8000, 'learned list');
    expect(/learned tracker: t\.localhost/.test(log), 'no log line');
    return `learned: ${l.join(', ')}`;
  });
  await check('Blocked on a 4th site; its own embed still works', async () => {
    const r = await visit('d');
    expect(r === 'blocked', `pixel ${r}`);
    const e = await Promise.race([tab.eval('window.embed'), sleep(8000).then(() => 'timeout')]);
    expect(e === 'embed loaded', `embed: ${e}`);
    return 'pixel blocked, embed loaded';
  });
  await check('Unblock in Settings lets it load again (and it stays unlearned)', async () => {
    await settings(`[...document.querySelectorAll('#learned button')]
        .find((b) => b.getAttribute('aria-label') === 'Unblock t.localhost').click()`);
    await sleep(800);
    expect(await visit('e') === 'loaded', 'still blocked');
    await visit('f'); await visit('g');
    const l = await learned();
    expect(!l.includes('t.localhost'), 'learned again after unblock');
    return 'loads again, not re-learned';
  });
  await check('Clearing history forgets sightings', async () => {
    await visit('a', 'u'); await visit('b', 'u');           // 2 sightings of u
    await settings(`(() => { document.getElementById('range').value = 'all';
      for (const c of document.querySelectorAll('input[name="clear"]')) c.checked = c.value === 'history';
      const b = document.getElementById('clear'); b.click(); b.click(); })()`);
    await sleep(1500);
    await visit('c', 'u');                                  // would be the 3rd
    const l = await learned();
    expect(!l.includes('u.localhost'), `learned despite cleared history: ${l}`);
    return 'u.localhost not learned after history was cleared';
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
