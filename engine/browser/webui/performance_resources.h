#ifndef VELOCITY_BROWSER_WEBUI_PERFORMANCE_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_PERFORMANCE_RESOURCES_H_

// Static files for chrome://performance, compiled into the binary.
namespace velocity {

inline constexpr char kPerformanceHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Performance</title>
<link rel="stylesheet" href="performance.css">
<script src="performance.js" defer></script>
</head>
<body>
<header><h1>Performance</h1></header>
<main>
  <div class="cards">
    <div class="card"><div class="label">Memory</div><div id="mem" class="big">–</div></div>
    <div class="card"><div class="label">CPU</div><div id="cpu" class="big">–</div></div>
    <div class="card"><div class="label">Tabs</div><div id="tabcount" class="big">–</div>
      <div id="tabdetail" class="small"></div></div>
    <div class="card"><div class="label">Profile</div><div id="profile" class="mid">–</div>
      <div id="profiledetail" class="small"></div></div>
  </div>

  <section>
    <div class="head">
      <h2>Tabs</h2>
      <span id="status" role="status"></span>
      <button id="suspend-all" type="button">Suspend background tabs</button>
    </div>
    <table>
      <thead><tr><th>Tab</th><th>State</th><th class="num">Memory</th>
        <th class="num">CPU</th><th></th></tr></thead>
      <tbody id="tabs"></tbody>
    </table>
  </section>

  <section>
    <h2>Browser processes</h2>
    <table>
      <thead><tr><th>Process</th><th class="num">Memory</th><th class="num">CPU</th></tr></thead>
      <tbody id="procs"></tbody>
    </table>
    <p class="hint">Memory is private memory: what each process wrote itself.
      Tabs from the same site can share a process (marked “shared”); its
      memory is shown on each of them. CPU is a percentage of one core.</p>
  </section>
</main>
</body>
</html>
)HTML";

inline constexpr char kPerformanceCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; padding: 14px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; z-index: 1; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
main { max-width: 860px; margin: 0 auto; padding: 8px 24px 48px; }
.cards { display: grid; grid-template-columns: repeat(4, 1fr); gap: 12px;
         margin-top: 16px; }
.card { background: #1a1c23; border: 1px solid #262934; border-radius: 12px;
        padding: 14px 18px; }
.label { color: #8a8fa0; font-size: 12px; }
.big { font-size: 24px; font-weight: 600; margin-top: 4px;
       font-variant-numeric: tabular-nums; }
.mid { font-size: 16px; font-weight: 600; margin-top: 8px; }
.small.warn { color: #f0b34a; }
.small { color: #8a8fa0; font-size: 12px; margin-top: 2px; min-height: 15px; }
section { background: #1a1c23; border: 1px solid #262934; border-radius: 12px;
          padding: 16px 18px; margin-top: 16px; }
.head { display: flex; align-items: center; gap: 12px; }
h2 { font-size: 15px; font-weight: 600; margin: 0 0 8px; }
.head h2 { margin: 0; }
#status { color: #8a8fa0; margin-left: auto; font-size: 13px; }
table { width: 100%; border-collapse: collapse; margin-top: 10px;
        table-layout: fixed; }
th { text-align: left; color: #8a8fa0; font-weight: 500; font-size: 12px;
     padding: 6px 8px; border-bottom: 1px solid #262934; }
td { padding: 7px 8px; border-bottom: 1px solid #20222a;
     font-variant-numeric: tabular-nums; vertical-align: middle; }
tr:last-child td { border-bottom: 0; }
tbody tr:hover { background: #1f2129; }
th:first-child, td:first-child { width: 46%; }
.num { text-align: right; }
.title { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.url { color: #8a8fa0; font-size: 12px; white-space: nowrap; overflow: hidden;
       text-overflow: ellipsis; }
.state { display: inline-flex; align-items: center; gap: 6px; }
.dot { width: 8px; height: 8px; border-radius: 50%; background: #4caf7d; }
.dot.onscreen { background: #3d8bff; }
.dot.frozen { background: #7fc8ff; }
.dot.suspended { background: #5a5f70; }
.dot.audio { background: #f0b34a; }
.shared { color: #8a8fa0; font-size: 11px; margin-left: 4px; }
.hint { color: #8a8fa0; margin: 12px 0 0; font-size: 12px; }
button { padding: 6px 14px; border-radius: 999px; border: 1px solid #2e3240;
         background: #22252f; color: inherit; font: inherit; cursor: pointer; }
button:hover { background: #2a2e3a; }
button:disabled { opacity: .5; cursor: default; }
td button { padding: 3px 10px; font-size: 12px; }
)CSS";

// textContent/createElement only (Trusted Types enforced).
inline constexpr char kPerformanceJs[] = R"JS('use strict';
const pending = new Map();
let nextId = 0;
window.cr = {
  webUIResponse(id, ok, value) {
    const p = pending.get(id);
    if (!p) return;
    pending.delete(id);
    ok ? p.resolve(value) : p.reject(value);
  },
};
function send(message, ...args) {
  const id = 'cb' + nextId++;
  return new Promise((resolve, reject) => {
    pending.set(id, {resolve, reject});
    chrome.send(message, [id, ...args]);
  });
}

function mem(bytes) {
  if (bytes < 0) return '–';
  const mb = bytes / 1048576;
  return mb >= 1024 ? (mb / 1024).toFixed(2) + ' GB' : mb.toFixed(mb < 10 ? 1 : 0) + ' MB';
}
function cpu(pct) {
  return pct < 0 ? '–' : pct.toFixed(pct < 10 ? 1 : 0) + '%';
}
function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}
const DOT = {'On screen': 'onscreen', 'Frozen': 'frozen',
             'Suspended': 'suspended', 'Playing audio': 'audio'};

const status = document.getElementById('status');
function say(text) {
  status.textContent = text;
  clearTimeout(say.timer);
  say.timer = setTimeout(() => status.textContent = '', 4000);
}

function render(s) {
  document.getElementById('mem').textContent = mem(s.totalMem);
  document.getElementById('cpu').textContent = cpu(s.totalCpu);
  document.getElementById('tabcount').textContent = s.tabs.length;
  const parts = [];
  if (s.frozen) parts.push(s.frozen + ' frozen');
  if (s.suspended) parts.push(s.suspended + ' suspended');
  document.getElementById('tabdetail').textContent = parts.join(' · ');
  document.getElementById('profile').textContent = s.profile;
  const pd = document.getElementById('profiledetail');
  pd.textContent = s.lowMemory ? 'Low memory: suspending idle tabs sooner'
                               : s.profileDetail;
  pd.classList.toggle('warn', s.lowMemory);

  const rows = s.tabs.map((t) => {
    const tr = el('tr');
    const name = el('td');
    name.append(el('div', 'title', t.title || t.url), el('div', 'url', t.url));
    const state = el('td');
    const chip = el('span', 'state');
    chip.append(el('span', 'dot ' + (DOT[t.state] || '')), t.state);
    state.append(chip);
    const m = el('td', 'num', mem(t.mem));
    if (t.shared) m.append(el('span', 'shared', 'shared'));
    const action = el('td', 'num');
    if (t.canSuspend) {
      const b = el('button', '', 'Suspend');
      b.type = 'button';
      b.dataset.id = t.id;
      action.append(b);
    }
    tr.append(name, state, m, el('td', 'num', cpu(t.cpu)), action);
    return tr;
  });
  document.getElementById('tabs').replaceChildren(...rows);

  const procs = [...s.processes].sort((a, b) => b.mem - a.mem).map((p) => {
    const tr = el('tr');
    const name = el('td');
    name.append(el('div', 'title', p.kind));
    if (p.label) name.append(el('div', 'url', p.label));
    tr.append(name, el('td', 'num', mem(p.mem)), el('td', 'num', cpu(p.cpu)));
    return tr;
  });
  document.getElementById('procs').replaceChildren(...procs);
}

let timer = 0;
async function refresh() {
  clearTimeout(timer);
  try {
    render(await send('snapshot'));
  } catch {}
  // Only poll while someone is looking.
  if (document.visibilityState === 'visible') timer = setTimeout(refresh, 2000);
}
document.addEventListener('visibilitychange', () => {
  if (document.visibilityState === 'visible') refresh();
  else clearTimeout(timer);
});

document.getElementById('tabs').addEventListener('click', async (e) => {
  const b = e.target.closest('button');
  if (!b) return;
  b.disabled = true;
  const ok = await send('suspend', Number(b.dataset.id));
  if (!ok) say('That tab can’t be suspended right now.');
  refresh();
});
const all = document.getElementById('suspend-all');
all.addEventListener('click', async () => {
  all.disabled = true;
  const n = await send('suspendAll');
  say(n ? `Suspended ${n} tab${n === 1 ? '' : 's'}.` : 'Nothing to suspend.');
  all.disabled = false;
  refresh();
});

refresh();
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_PERFORMANCE_RESOURCES_H_
