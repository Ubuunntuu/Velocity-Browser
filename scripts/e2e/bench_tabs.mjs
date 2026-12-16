// Benchmark: what freezing and suspending background tabs save.
// Run via scripts/e2e/run.sh bench_tabs (hidden KWin session, throwaway
// profile). Opens 8 background tabs, each a different site (own process)
// with a moderately heavy page: ~15k DOM nodes, ~20 MB of JS data, a
// canvas, and a timer doing a little work every 100 ms (like an ad or
// analytics loop). Measures the whole VELOCITY process tree:
//   1. all tabs running, 2. after they're frozen (Custom profile, freeze
//   after 1 min), 3. after "Suspend background tabs".
// Memory = private dirty (what the browser wrote itself); CPU = % of one
// core over 10 s.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {attachPage, connect, sleep, until} from './cdp.mjs';

const BIN = process.env.VELOCITY_BIN ??
    `${os.homedir()}/chromium/src/out/Velocity/velocity`;
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), 'velocity-e2e-'));
const TABS = 8;

const HEAVY = `<!doctype html><title>heavy</title><body><canvas id=c width=800 height=600></canvas>
<script>
  const root = document.body;
  for (let i = 0; i < 1500; i++) {
    const d = document.createElement('div');
    d.innerHTML = '<p>row ' + i + ' <span>a</span><span>b</span><a href="#">c</a></p><ul><li>x</li><li>y</li></ul>';
    root.append(d);
  }
  window.data = [];
  for (let i = 0; i < 200; i++) window.data.push(new Float64Array(12500).fill(i));  // ~20 MB
  const ctx = document.getElementById('c').getContext('2d');
  let n = 0;
  setInterval(() => {  // a little work, like an analytics/ad loop
    n++;
    ctx.fillStyle = 'hsl(' + (n % 360) + ',60%,50%)';
    ctx.fillRect(n % 800, (n * 7) % 600, 20, 20);
    let s = 0; for (let i = 0; i < 20000; i++) s += Math.sqrt(i * n);
    window.sum = s;
  }, 100);
</script></body>`;
const server = http.createServer((req, res) => {
  res.writeHead(200, {'content-type': 'text/html'});
  res.end(req.url.startsWith('/heavy') ? HEAVY : '<!doctype html><title>start</title>');
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const port = server.address().port;

const browser = spawn(BIN, [`--user-data-dir=${PROFILE}`, '--velocity-test-automation-port=0',
                            '--no-first-run', `http://start.localhost:${port}/`],
                      {stdio: ['ignore', 'ignore', 'pipe']});
let log = '';
browser.stderr.on('data', (d) => { log += d; });

const tick = 100;  // CLK_TCK on Linux
function tree(pid) {
  let out = [pid];
  try {
    for (const t of fs.readdirSync(`/proc/${pid}/task`)) {
      for (const c of fs.readFileSync(`/proc/${pid}/task/${t}/children`, 'utf8').trim().split(' ').filter(Boolean))
        out = out.concat(tree(Number(c)));
    }
  } catch {}
  return out;
}
function sample() {
  let dirty = 0, cpu = 0, n = 0;
  for (const p of tree(browser.pid)) {
    try {
      const roll = fs.readFileSync(`/proc/${p}/smaps_rollup`, 'utf8');
      dirty += Number(/Private_Dirty:\s+(\d+)/.exec(roll)[1]);
      const f = fs.readFileSync(`/proc/${p}/stat`, 'utf8').split(') ')[1].split(' ');
      cpu += Number(f[11]) + Number(f[12]);
      n++;
    } catch {}
  }
  return {dirtyMb: dirty / 1024, cpuTicks: cpu, processes: n};
}
async function measure(label) {
  const a = sample();
  await sleep(10000);
  const b = sample();
  const r = {label, mb: Math.round(b.dirtyMb), cpu: Math.round((b.cpuTicks - a.cpuTicks) / tick / 10 * 100),
             processes: b.processes};
  console.log(`${label.padEnd(34)} ${String(r.mb).padStart(5)} MB private dirty   CPU ${String(r.cpu).padStart(3)}% of a core   ${r.processes} processes`);
  return r;
}

let cdp;
try {
  cdp = await connect(PROFILE);
  const tab = await attachPage(cdp);
  await until(async () => (await tab.eval('document.readyState')) === 'complete', 10000, 'start');
  // Custom profile: freeze after 1 min, suspend after 60 min (so only the
  // button suspends).
  await tab.go('chrome://settings/');
  await until(() => tab.eval(`typeof send === 'function'`), 10000, 'settings');
  for (const [k, v] of [['freeze_after_minutes', 1], ['suspend_after_minutes', 60], ['performance_profile', 'custom']])
    if (!(await tab.eval(`send('set', '${k}', ${JSON.stringify(v)})`))) throw new Error(`setting ${k} refused`);
  // Background tabs (opened with a user gesture so the popup blocker allows them).
  for (let i = 0; i < TABS; i++) {
    await cdp.send('Runtime.evaluate', {expression: `window.open('http://site${i}.localhost:${port}/heavy')`,
                                        userGesture: true}, tab.sessionId);
    await sleep(300);
  }
  // Back to the first tab: everything else is in the background.
  await cdp.send('Target.activateTarget', {targetId: tab.targetId});
  await tab.go(`http://start.localhost:${port}/`);
  await sleep(8000);  // pages loaded and settled
  const before = await measure('8 background tabs running');

  // Freezing: checked every 30 s, after 1 min hidden.
  await tab.go('chrome://performance/');
  const frozen = await until(async () => {
    const s = await tab.eval(`send('snapshot')`);
    const n = s.tabs.filter((t) => t.state === 'Frozen').length;
    return n >= TABS && n;
  }, 150000, 'tabs frozen');
  await tab.go(`http://start.localhost:${port}/`);
  await sleep(3000);
  const afterFreeze = await measure(`${frozen} frozen`);

  await tab.go('chrome://performance/');
  await until(() => tab.eval(`typeof send === 'function'`), 10000, 'performance page');
  console.log('- suspending');
  const n = await Promise.race([tab.eval(`send('suspendAll')`), sleep(10000).then(() => 'no reply')]);
  console.log('- suspendAll ->', n);
  if (n === 'no reply') {
    const alive = (() => { try { process.kill(browser.pid, 0); return true; } catch { return false; } })();
    throw new Error(`suspendAll never answered (browser ${alive ? 'still running' : 'gone'}); log:\n` +
                    log.split('\n').slice(-25).join('\n'));
  }
  await tab.go(`http://start.localhost:${port}/`);
  await sleep(5000);  // renderers exit
  const afterSuspend = await measure(`${n} suspended`);

  console.log(`\nfreezing:   memory ${afterFreeze.mb - before.mb >= 0 ? '+' : ''}${afterFreeze.mb - before.mb} MB, CPU ${before.cpu}% -> ${afterFreeze.cpu}%`);
  console.log(`suspending: memory ${before.mb} -> ${afterSuspend.mb} MB (${Math.round((1 - afterSuspend.mb / before.mb) * 100)}% less), ${before.processes} -> ${afterSuspend.processes} processes`);
} catch (e) {
  console.log('FAIL ' + e.message);
} finally {
  try { cdp?.close(); } catch {}
  console.log('- closing');
  const t0 = Date.now();
  browser.kill('SIGTERM');
  const how = await Promise.race([new Promise((r) => browser.once('exit', () => r('exited'))),
                                  sleep(15000).then(() => 'STILL RUNNING after 15 s')]);
  console.log(`- ${how} (${Date.now() - t0} ms)`);
  if (how !== 'exited') browser.kill('SIGKILL');
  server.close();
  fs.rmSync(PROFILE, {recursive: true, force: true});
}
if (/FATAL|Check failed/.test(log)) console.log('CRASH: ' + log.match(/.*(FATAL|Check failed).*/)[0]);
