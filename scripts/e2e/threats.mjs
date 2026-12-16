// End-to-end checks for dangerous-site protection. Run via
// scripts/e2e/run.sh threats (hidden KWin session, throwaway profile).
// The profile is seeded with small phishing / malware / badware lists
// (padded past the "real list" size checks) dated now, so nothing is
// downloaded. *.localhost names are separate sites on this test server.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const LISTS = path.join(PROFILE, 'Threat Lists');
const results = [];
// Downloads go to $HOME/Downloads: a throwaway home keeps them out of yours.
const HOME = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-home-'));

const pad = (n, f) => Array.from({length: n}, (_, i) => f(i)).join('\n');
fs.mkdirSync(LISTS, {recursive: true});
fs.writeFileSync(path.join(LISTS, 'phishing-filter.txt'),
    '! Title: e2e phishing\nphish.localhost\n' + pad(1200, (i) => `p${i}.invalid`) + '\n');
fs.writeFileSync(path.join(LISTS, 'urlhaus-filter.txt'),
    '! Title: e2e malware\n||malware.localhost^\n' + pad(150, (i) => `||m${i}.invalid^`) + '\n');
fs.writeFileSync(path.join(LISTS, 'threat-badware.txt'),
    '! Title: e2e badware\n||scam.localhost^$doc\n||cdnbad.localhost/x.js$script\n' +
    pad(150, (i) => `||s${i}.invalid^$doc`) + '\n');

let port;
const url = (host, p = '/') => `http://${host}.localhost:${port}${p}`;
const requests = [];  // "host path", to see what reached the network
const server = http.createServer((req, res) => {
  const host = (req.headers.host || '').split('.')[0];
  const p = req.url.split('?')[0];
  requests.push(`${host} ${p}`);
  if (p === '/redirect') {
    res.writeHead(302, {location: url('phish', '/landing')});
    res.end();
    return;
  }
  if (p === '/multi') {  // starts three downloads with no click
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<!doctype html><title>multi</title><body><script>
      for (const n of [1, 2, 3]) {
        const a = document.createElement('a');
        a.href = '/file.txt?' + n; a.download = 'auto' + n + '.txt';
        document.body.append(a);
        setTimeout(() => a.click(), n * 300);
      }</script>`);
    return;
  }
  if (p === '/newtab') {  // a link that opens a new tab only to download
    res.writeHead(200, {'content-type': 'text/html'});
    res.end(`<!doctype html><title>newtab</title>
      <a id="nt" href="/attach.txt" target="_blank">get it</a>`);
    return;
  }
  if (p === '/attach.txt') {
    res.writeHead(200, {'content-type': 'text/plain',
                        'content-disposition': 'attachment; filename="fromtab.txt"'});
    res.end('payload');
    return;
  }
  if (p === '/file.txt') {
    res.writeHead(200, {'content-type': 'text/plain'});
    res.end('payload');
    return;
  }
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(`<!doctype html><title>${host} page</title><p>${host}</p>
    <a id="dl" href="/file.txt" download="file.txt">download</a>
    <script>
      window.frameResult = new Promise((r) => {
        const f = document.createElement('iframe');
        f.onload = () => {
          let ok = false;
          try { ok = f.contentDocument === null; } catch (e) { ok = true; }
          r(ok ? 'loaded' : 'blocked');
        };
        f.src = new URLSearchParams(location.search).get('frame') || 'about:blank';
        document.body.append(f);
        setTimeout(() => r('timeout'), 4000);
      });
    </script>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
port = server.address().port;

const browser = spawn(BIN, [
  `--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
  '--no-first-run', 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe'],
                                    env: {...process.env, HOME}});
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
  const href = () => tab.eval('location.href');
  const ready = () => until(async () => (await tab.eval('document.readyState')) === 'complete', 15000, 'load');
  const warning = async () => {
    await until(async () => (await href()).startsWith('chrome://velocity-dangerous/'), 8000, 'warning page');
    await ready();
    await until(() => tab.eval(`document.getElementById('why').textContent.length > 0`), 5000, 'warning text');
    return tab.eval(`({title: document.getElementById('title').textContent,
                      why: document.getElementById('why').textContent,
                      proceed: !document.getElementById('proceed').hidden})`);
  };

  await check('Lists loaded', async () => {
    await until(() => (log.match(/threat list \S+: \d+ rules/g) || []).length >= 3, 15000, 'three lists');
    return log.match(/threat list \S+: \d+ rules/g).join('; ');
  });

  await check('Phishing site: warning page instead of the site', async () => {
    await tab.go(url('good'));
    await ready();
    await tab.go(url('phish', '/login'));
    const w = await warning();
    expect(w.title === 'Deceptive site ahead', `title ${w.title}`);
    expect(w.why.includes('phish.localhost'), `why: ${w.why}`);
    expect(w.proceed, 'continue button missing');
    expect(!requests.includes('phish /login'), 'the phishing page was fetched');
    return w.title + '; nothing fetched from the site';
  });

  await check('"Go back to safety" returns to the previous page', async () => {
    await tab.eval(`document.getElementById('back').click()`);
    await until(async () => (await href()).startsWith(url('good')), 8000, 'back');
    return await href();
  });

  await check('A redirect to a phishing site is caught too', async () => {
    await tab.go(url('good', '/redirect'));
    const w = await warning();
    expect(w.title === 'Deceptive site ahead', `title ${w.title}`);
    return 'good.localhost/redirect -> warning';
  });

  await check('Malware and scam ($doc) sites get their own warning; non-$doc badware rules don\'t', async () => {
    await tab.go(url('malware'));
    const m = await warning();
    expect(m.title === 'This site serves malware', `malware title ${m.title}`);
    await tab.go(url('scam'));
    const s = await warning();
    expect(s.title === 'Dangerous site ahead' && s.why.includes('scam'), `scam: ${s.title} / ${s.why}`);
    await tab.go(url('cdnbad', '/x.js'));
    await ready();
    expect(!(await href()).startsWith('chrome://'), 'script-only rule warned');
    return 'malware + scam warned; cdnbad not';
  });

  await check('A warning page opened directly can\'t approve a site', async () => {
    await tab.go(`chrome://velocity-dangerous/?kind=phishing&url=${encodeURIComponent(url('phish', '/x'))}`);
    await ready();
    await until(() => tab.eval(`document.getElementById('why').textContent.length > 0`), 5000, 'text');
    const visible = await tab.eval(`!document.getElementById('proceed').hidden`);
    expect(!visible, 'continue offered on a forged warning');
    await tab.eval(`chrome.send('proceed', [])`);  // forced: must do nothing
    await sleep(1500);
    expect((await href()).startsWith('chrome://velocity-dangerous/'), `navigated to ${await href()}`);
    await tab.go(url('phish', '/x'));
    await warning();
    return 'continue hidden and refused; site still warned';
  });

  await check('Phishing subframe is blocked inside a normal page', async () => {
    await tab.go(url('good', `/?frame=${encodeURIComponent(url('phish', '/frame'))}`));
    await ready();
    await tab.eval('window.frameResult');
    expect((await href()).startsWith(url('good')), 'whole tab was replaced');
    expect(!requests.includes('phish /frame'), 'the phishing frame reached the server');
    expect(requests.includes('good /'), 'page itself not loaded');
    return 'page stays; the frame request never left the browser';
  });

  await check('"Open the site anyway" loads it and stops warning for the session', async () => {
    await tab.go(url('malware'));
    await warning();
    await tab.eval(`document.getElementById('details').click(); document.getElementById('proceed').click()`);
    await until(async () => (await href()).startsWith(url('malware')), 8000, 'proceed');
    await ready();
    await tab.go(url('good'));
    await ready();
    await tab.go(url('malware', '/again'));
    await ready();
    expect((await href()).startsWith(url('malware')), `warned again: ${await href()}`);
    return 'loaded, not warned again';
  });

  await check('Downloads from a malware site wait for Keep/Discard as dangerous', async () => {
    await tab.eval(`document.getElementById('dl').click()`);
    await sleep(1500);
    await tab.go('chrome://downloads/');
    await ready();
    const items = await until(async () => {
      const l = await tab.eval(`send('list')`);
      return l.length && l;
    }, 8000, 'download listed');
    const d = items[0];
    expect(d.state === 'dangerous' && d.danger === 'url', `download ${JSON.stringify({state: d.state, danger: d.danger})}`);
    return `${d.name}: ${d.state} (${d.danger})`;
  });

  await check('Turning the warnings off in Settings lets sites load', async () => {
    await tab.go('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('warn_dangerous_sites')`), 10000, 'settings');
    await sleep(500);
    const on = await tab.eval(`document.getElementById('warn_dangerous_sites').checked`);
    expect(on === true, 'not on by default');
    await tab.eval(`document.getElementById('warn_dangerous_sites').click()`);
    await sleep(500);
    await tab.go(url('scam', '/off'));
    await ready();
    expect((await href()).startsWith(url('scam')), `still warned: ${await href()}`);
    await tab.go('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('warn_dangerous_sites')`), 10000, 'settings');
    await sleep(500);
    await tab.eval(`document.getElementById('warn_dangerous_sites').click()`);
    await sleep(500);
    await tab.go(url('scam', '/on'));
    await warning();
    return 'off: loads; on again: warned';
  });

  await check('Security center lists what happened and what protects you', async () => {
    await tab.go('velocity://security');
    await until(async () => (await href()).startsWith('chrome://velocity-security'), 8000, 'security page');
    await ready();
    const s = await until(async () => {
      const x = await tab.eval(`send('get')`);
      return x && x.events && x.events.length && x;
    }, 8000, 'events');
    const has = (event, host, detail) => s.events.some((e) => e.event === event &&
        e.host.startsWith(host) && (!detail || e.detail === detail));
    expect(has('dangerous_blocked', 'phish.localhost', 'phishing'), 'no phishing block event');
    expect(has('dangerous_blocked', 'scam.localhost', 'scam'), 'no scam block event');
    expect(has('dangerous_bypassed', 'malware.localhost'), 'no bypass event');
    expect(has('download_held', 'malware.localhost', 'dangerous address'), 'no held download event');
    expect(s.events.every((e) => !e.host.includes('/') && !e.host.includes('?')), 'full URLs stored');
    expect(s.sandbox.seccomp && s.siteIsolation, `status ${JSON.stringify(s.sandbox)} ${s.siteIsolation}`);
    expect(s.threatRules > 1000, `threat rules ${s.threatRules}`);
    const shown = await tab.eval(`document.querySelectorAll('#events li').length`);
    expect(shown === s.events.length, `page shows ${shown} of ${s.events.length}`);
    const summary = await tab.eval(`document.getElementById('summary').textContent`);
    return `${s.events.length} events, hosts only; "${summary}"`;
  });

  await check('Events are saved in the profile and cleared with history', async () => {
    const file = path.join(PROFILE, 'Default', 'Security Events');
    await until(() => fs.existsSync(file) && fs.readFileSync(file, 'utf8').includes('phish.localhost'), 8000, 'saved file');
    const mode = (fs.statSync(file).mode & 0o777).toString(8);
    expect(mode === '600', `file mode ${mode}`);
    await tab.go('chrome://settings/#privacy');
    await until(() => tab.eval(`!!document.getElementById('learn_trackers')`), 10000, 'settings');
    await sleep(300);
    await tab.eval(`send('clearData', ['history'], 'all')`);
    await tab.go('velocity://security');
    await ready();
    const s = await tab.eval(`send('get')`);
    expect(s.events.length === 0, `${s.events.length} events left`);
    await until(() => !fs.readFileSync(file, 'utf8').includes('phish.localhost'), 8000, 'file cleared');
    return `saved (${mode}), cleared with history`;
  });

  const listed = async (prefix) => {
    await tab.go('chrome://downloads/');
    await ready();
    return (await tab.eval(`send('list')`)).filter((d) => d.name.startsWith(prefix));
  };

  await check('A page can start one download on its own; more wait for your OK', async () => {
    await tab.go(url('good', '/multi'));
    await ready();
    await sleep(3000);  // all three clicks fired
    const l = await listed('auto');
    expect(l.length === 1, `${l.length} automatic downloads went through`);
    return `1 of 3 started, the other 2 wait for "download multiple files?"`;
  });

  await check('A link that opens a tab just to download doesn\'t leave a blank tab', async () => {
    await tab.go(url('good', '/newtab'));
    await ready();
    const pages = async () => (await cdp.send('Target.getTargets')).targetInfos.filter((t) => t.type === 'page').length;
    const before = await pages();
    await cdp.send('Runtime.evaluate', {expression: `document.getElementById('nt').click()`, userGesture: true},
                   tab.sessionId);
    await until(async () => (await listed('fromtab')).some((d) => d.state === 'complete'), 10000, 'download');
    await sleep(1000);
    const after = await pages();
    expect(after === before, `${after - before} extra tab(s) left open`);
    return `downloaded; tabs ${before} → ${after}`;
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  browser.kill('SIGTERM');
  await sleep(1500);
  server.close();
}

// The malware-site download above was never kept or discarded: quitting
// must delete its partial file.
{
  const dir = path.join(HOME, 'Downloads');
  const left = fs.existsSync(dir) ? fs.readdirSync(dir).filter((f) => f.endsWith('.crdownload')) : [];
  results.push({name: 'Quitting discards undecided dangerous downloads (no .crdownload left)',
                ok: left.length === 0, detail: left.length ? left.join(', ') : 'none left'});
  fs.rmSync(HOME, {recursive: true, force: true});
}

const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
