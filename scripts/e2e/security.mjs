// End-to-end security checks (spec §4): sandbox, site isolation, local
// files and internal pages out of reach of the web, no privileged APIs in
// web pages, certificate validation, refused switches, profile file
// permissions. Run via scripts/e2e/run.sh security.
import {execFileSync, spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import https from 'node:https';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const CERTS = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-cert-'));
const results = [];

// Plain http server: a page on 127.0.0.1 with probes, a frame page.
let port;
const server = http.createServer((req, res) => {
  const p = req.url.split('?')[0];
  res.writeHead(200, {'content-type': 'text/html'});
  if (p === '/frame') { res.end('<p>frame</p>'); return; }
  res.end(`<!doctype html><title>probe</title><body>
    <iframe id="x" src="http://localhost:${port}/frame"></iframe></body>`);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
port = server.address().port;

// https server with a self-signed certificate.
execFileSync('openssl', ['req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '1',
  '-subj', '/CN=localhost', '-keyout', `${CERTS}/key.pem`, '-out', `${CERTS}/cert.pem`],
  {stdio: 'ignore'});
let httpsRequests = 0;
const tlsServer = https.createServer(
    {key: fs.readFileSync(`${CERTS}/key.pem`), cert: fs.readFileSync(`${CERTS}/cert.pem`)},
    (req, res) => { httpsRequests++; res.writeHead(200); res.end('<title>served</title>'); });
await new Promise((r) => tlsServer.listen(0, '127.0.0.1', r));
const tlsPort = tlsServer.address().port;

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

// Child processes of the browser with their --type.
function children() {
  const out = [];
  for (const pid of fs.readdirSync('/proc').filter((d) => /^\d+$/.test(d))) {
    try {
      // Children rewrite their command line into one space-separated
      // process title, so match on the joined string.
      const line = fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8').replace(/\0/g, ' ');
      if (!line.includes('velocity')) continue;
      if (Number(pid) !== browser.pid && !isDescendant(Number(pid), browser.pid)) continue;
      const type = (/--type=(\S+)/.exec(line) || [null, 'browser'])[1];
      out.push({pid: Number(pid), type, cmd: line.split(' ')});
    } catch {}
  }
  return out;
}
function isDescendant(pid, ancestor) {
  for (let p = pid, i = 0; p > 1 && i < 10; i++) {
    if (p === ancestor) return true;
    try {
      p = Number(fs.readFileSync(`/proc/${p}/stat`, 'utf8').split(') ')[1].split(' ')[1]);
    } catch { return false; }
  }
  return false;
}
const status = (pid) => Object.fromEntries(fs.readFileSync(`/proc/${pid}/status`, 'utf8')
    .split('\n').filter(Boolean).map((l) => l.split(/:\s+/)));
const ns = (pid, kind) => { try { return fs.readlinkSync(`/proc/${pid}/ns/${kind}`); } catch { return null; } };

let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  const ready = () => until(async () => (await tab.eval('document.readyState')) === 'complete', 15000, 'load');
  await tab.go(`http://127.0.0.1:${port}/`);
  await ready();
  await sleep(1000);

  await check('Page processes are sandboxed (seccomp-bpf, own namespaces, no new privileges)', async () => {
    const renderers = children().filter((c) => c.type === 'renderer');
    expect(renderers.length > 0, 'no renderer processes found');
    for (const r of renderers) {
      const s = status(r.pid);
      expect(s.Seccomp === '2', `renderer ${r.pid} Seccomp=${s.Seccomp}`);
      expect(s.NoNewPrivs === '1', `renderer ${r.pid} NoNewPrivs=${s.NoNewPrivs}`);
      expect(!r.cmd.includes('--no-sandbox'), `renderer ${r.pid} has --no-sandbox`);
      expect(ns(r.pid, 'pid') !== ns(browser.pid, 'pid'), `renderer ${r.pid} shares the browser's PID namespace`);
      expect(ns(r.pid, 'net') !== ns(browser.pid, 'net'), `renderer ${r.pid} shares the network namespace`);
    }
    const gpu = children().find((c) => c.type === 'gpu-process');
    const gpuNote = gpu ? `; GPU process Seccomp=${status(gpu.pid).Seccomp}` : '';
    return `${renderers.length} renderers: Seccomp=2, NoNewPrivs=1, own PID+net namespaces${gpuNote}`;
  });

  await check('Site isolation: a cross-site iframe runs in its own process', async () => {
    const {targetInfos} = await cdp.send('Target.getTargets');
    const frames = targetInfos.filter((t) => t.type === 'iframe');
    expect(frames.some((t) => t.url.startsWith(`http://localhost:${port}/frame`)),
           `no out-of-process frame: ${JSON.stringify(targetInfos.map((t) => [t.type, t.url]))}`);
    const blocked = await tab.eval(`(() => { try { return document.getElementById('x').contentDocument === null; } catch (e) { return true; } })()`);
    expect(blocked, 'page can read the cross-site frame');
    return 'frame is an out-of-process target; its document is unreachable';
  });

  await check('Websites\' console messages stay out of VELOCITY\'s log', async () => {
    await tab.eval(`console.log('VELOCITY-CONSOLE-PROBE'); console.error('VELOCITY-CONSOLE-PROBE')`);
    await sleep(800);
    expect(!log.includes('VELOCITY-CONSOLE-PROBE'), 'page console message written to the log');
    return 'console.log/error from a page not in the browser log';
  });

  await check('Web pages can\'t read local files', async () => {
    const r = await tab.eval(`fetch('file:///etc/passwd').then(() => 'read', (e) => 'refused')`);
    expect(r === 'refused', `fetch file:// ${r}`);
    const x = await tab.eval(`new Promise((ok) => { const q = new XMLHttpRequest();
      try { q.open('GET', 'file:///etc/hostname'); q.onload = () => ok('read'); q.onerror = () => ok('refused'); q.send(); }
      catch (e) { ok('refused'); } })`);
    expect(x === 'refused', `xhr file:// ${x}`);
    await tab.eval(`location.href = 'file:///etc/passwd'`);
    await sleep(1500);
    const where = await tab.eval('location.href');
    expect(!where.startsWith('file:'), `navigated to ${where}`);
    return 'fetch, XHR and navigation to file:// refused';
  });

  await check('Web pages can\'t open or embed internal pages', async () => {
    await tab.go(`http://127.0.0.1:${port}/`);
    await ready();
    await tab.eval(`location.href = 'chrome://settings/'`);
    await sleep(1500);
    const where = await tab.eval('location.href');
    expect(!where.startsWith('chrome://settings'), `web page navigated to ${where}`);
    const framed = await tab.eval(`new Promise((ok) => { const f = document.createElement('iframe');
      f.src = 'chrome://settings/'; f.onload = () => { let reach = false;
      try { reach = !!f.contentDocument && f.contentDocument.URL.startsWith('chrome://'); } catch (e) {}
      ok(reach ? 'embedded' : 'blocked'); }; document.body.append(f); setTimeout(() => ok('blocked'), 3000); })`);
    expect(framed === 'blocked', `iframe ${framed}`);
    const popup = await tab.eval(`(() => { try { const w = window.open('chrome://settings/'); return w ? 'opened' : 'blocked'; } catch (e) { return 'blocked'; } })()`);
    await sleep(1000);
    const {targetInfos} = await cdp.send('Target.getTargets');
    // Pages report as velocity://… (what the address bar shows): check both.
    expect(!targetInfos.some((t) => /^(chrome|velocity):\/\/settings/.test(t.url)), `settings reachable (window.open: ${popup})`);
    return 'navigation, iframe and window.open to chrome:// refused';
  });

  await check('No privileged APIs in web pages (chrome.send, Mojo)', async () => {
    const r = await tab.eval(`({send: typeof (window.chrome && chrome.send), mojo: typeof window.Mojo})`);
    expect(r.send === 'undefined' && r.mojo === 'undefined', JSON.stringify(r));
    return JSON.stringify(r);
  });

  await check('Invalid certificates are refused (no way around them)', async () => {
    await tab.go(`https://localhost:${tlsPort}/`);
    await sleep(2500);
    const r = await tab.eval(`({href: location.href, title: document.title})`);
    expect(r.title !== 'served', `self-signed page loaded: ${JSON.stringify(r)}`);
    expect(httpsRequests === 0, `${httpsRequests} requests reached the server`);
    await tab.go('velocity://security');
    await until(async () => (await tab.eval('document.readyState')) === 'complete' &&
                (await tab.eval('location.href')).startsWith('chrome://velocity-security'), 8000, 'security page');
    const st = await tab.eval(`send('get')`);
    const ev = st.events.find((e) => e.event === 'certificate_error');
    expect(ev && ev.host === 'localhost' && /CERT/.test(ev.detail), `logged: ${JSON.stringify(st.events)}`);
    expect(st.sandbox.seccomp && st.sandbox.pidns && st.sandbox.netns, `center sandbox ${JSON.stringify(st.sandbox)}`);
    expect(st.ctEnforced === true, `center says CT not enforced (list ${new Date(st.ctListDate).toISOString()})`);
    return `${r.href || 'error page'}; 0 requests reached the server; logged ${ev.detail}`;
  });

  await check('Certificate Transparency is checked (real site: compliant, SCTs verified)', async () => {
    await cdp.send('Network.enable', {}, tab.sessionId);
    const seen = new Promise((resolve) => {
      cdp.listeners.push((msg) => {
        if (msg.method === 'Network.responseReceived' && msg.sessionId === tab.sessionId &&
            msg.params.type === 'Document' && msg.params.response.url.startsWith('https://www.wikipedia.org/')) {
          resolve(msg.params.response.securityDetails);
        }
      });
    });
    await tab.go('https://www.wikipedia.org/');
    const sec = await Promise.race([seen, sleep(20000).then(() => null)]);
    expect(sec, 'no https response seen (network down?)');
    const scts = sec.signedCertificateTimestampList || [];
    const verified = scts.filter((t) => t.status === 'Verified');
    expect(sec.certificateTransparencyCompliance === 'compliant',
           `compliance ${sec.certificateTransparencyCompliance}`);
    expect(verified.length >= 2, `${verified.length} verified SCTs of ${scts.length}`);
    await cdp.send('Network.disable', {}, tab.sessionId);
    return `compliant; ${verified.length} SCTs verified (${[...new Set(verified.map((t) => t.logDescription))].slice(0, 3).join(', ')})`;
  });

  await check('CT log list: Google\'s signed list is downloaded, checked and used', async () => {
    // Fetched ~20 s after start when there's no fresh saved copy.
    await until(() => /VELOCITY CT log list from .*: \d+ logs/.test(log), 60000, 'list update');
    const line = log.match(/VELOCITY CT log list from .*/)[0];
    const dir = path.join(PROFILE, 'Certificate Transparency');
    expect(fs.existsSync(path.join(dir, 'log_list.json')) && fs.existsSync(path.join(dir, 'log_list.sig')),
           'list not saved');
    await tab.go('chrome://velocity-security/');
    await until(() => tab.eval(`typeof send === 'function'`), 10000, 'security page');
    const s = await tab.eval(`send('get')`);
    expect(s.ctListUpdated === true && s.ctEnforced === true, `page: ${JSON.stringify({u: s.ctListUpdated, e: s.ctEnforced})}`);
    // Still compliant with the new list in the network service.
    await cdp.send('Network.enable', {}, tab.sessionId);
    const seen = new Promise((resolve) => {
      cdp.listeners.push((msg) => {
        if (msg.method === 'Network.responseReceived' && msg.sessionId === tab.sessionId &&
            msg.params.type === 'Document' && msg.params.response.url.startsWith('https://www.mozilla.org/')) {
          resolve(msg.params.response.securityDetails);
        }
      });
    });
    await tab.go('https://www.mozilla.org/');
    const sec = await Promise.race([seen, sleep(20000).then(() => null)]);
    await cdp.send('Network.disable', {}, tab.sessionId);
    expect(sec && sec.certificateTransparencyCompliance === 'compliant',
           `compliance with updated list: ${sec?.certificateTransparencyCompliance}`);
    return `${line.replace(/^.*VELOCITY /, '')}; saved; security center shows it; mozilla.org compliant`;
  });

  await check('Profile files are private to this user', async () => {
    const mode = (p) => (fs.statSync(p).mode & 0o777).toString(8);
    const dirs = [PROFILE, path.join(PROFILE, 'Default')].filter((p) => fs.existsSync(p));
    for (const d of dirs) expect(mode(d) === '700', `${d} is ${mode(d)}`);
    const sensitive = ['Cookies', 'History', 'Preferences', 'Bookmarks', 'Login Data']
        .map((f) => path.join(PROFILE, 'Default', f)).filter((p) => fs.existsSync(p));
    const loose = sensitive.filter((p) => (fs.statSync(p).mode & 0o077) !== 0);
    expect(!loose.length, `readable by others: ${loose.map((p) => `${path.basename(p)} ${mode(p)}`).join(', ')}`);
    return `dirs 700; ${sensitive.map((p) => `${path.basename(p)} ${mode(p)}`).join(', ') || 'no files yet'}`;
  });
} catch (e) {
  results.push({name: 'harness', ok: false, detail: e.message});
} finally {
  try { cdp?.close(); } catch {}
  browser.kill('SIGTERM');
  await sleep(1500);
}

await check('Switches that weaken security are refused at startup', async () => {
  const refused = [];
  for (const flag of ['--no-sandbox', '--disable-web-security', '--ignore-certificate-errors',
                      '--disable-site-isolation-trials', '--single-process',
                      '--disable-features=IsolateOrigins', '--use-fake-ui-for-media-stream']) {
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
tlsServer.close();
const crashed = /FATAL|Check failed|NOTREACHED/.test(log);
if (crashed) results.push({name: 'no crash', ok: false, detail: log.match(/.*(FATAL|Check failed|NOTREACHED).*/)[0]});
for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
const failed = results.filter((r) => !r.ok).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
fs.rmSync(PROFILE, {recursive: true, force: true});
fs.rmSync(CERTS, {recursive: true, force: true});
process.exit(failed ? 1 : 0);
