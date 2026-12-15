#ifndef VELOCITY_BROWSER_WEBUI_GPU_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_GPU_RESOURCES_H_

// Static files for velocity://gpu (chrome://velocity-gpu), compiled in.
namespace velocity {

inline constexpr char kGpuHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Graphics</title>
<link rel="stylesheet" href="gpu.css">
<script src="gpu.js" defer></script>
</head>
<body>
<header><h1>Graphics</h1>
  <button id="copy" type="button">Copy report</button></header>
<main>
  <div class="hero">
    <div>
      <div class="label">GPU</div>
      <div id="gpu" class="big">Collecting…</div>
      <div id="driver" class="small"></div>
    </div>
    <div id="accel" class="badge"></div>
  </div>

  <section id="problems-section" hidden>
    <h2>Problems</h2>
    <ul id="problems"></ul>
  </section>

  <section>
    <h2>Features</h2>
    <div id="features" class="grid"></div>
  </section>

  <section>
    <h2>Video</h2>
    <p class="hint">Codecs your GPU handles itself, with the largest
      supported size. Anything not listed is done by the CPU.</p>
    <div class="cols">
      <div><h3>Decoding (playback)</h3><table><tbody id="decode"></tbody></table></div>
      <div><h3>Encoding (video calls, recording)</h3><table><tbody id="encode"></tbody></table></div>
    </div>
  </section>

  <section>
    <h2>Details</h2>
    <table><tbody id="details"></tbody></table>
  </section>
</main>
</body>
</html>
)HTML";

inline constexpr char kGpuCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; padding: 10px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; z-index: 1; display: flex;
         align-items: center; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
header button { margin-left: auto; }
main { max-width: 860px; margin: 0 auto; padding: 8px 24px 48px; }
.hero, section { background: #1a1c23; border: 1px solid #262934;
                 border-radius: 12px; padding: 16px 18px; margin-top: 16px; }
.hero { display: flex; align-items: center; gap: 16px; }
.label { color: #8a8fa0; font-size: 12px; }
.big { font-size: 20px; font-weight: 600; margin-top: 4px; }
.small { color: #8a8fa0; font-size: 13px; margin-top: 2px; }
.badge { margin-left: auto; padding: 5px 12px; border-radius: 999px;
         font-size: 13px; white-space: nowrap; }
.badge.ok { background: #16301f; color: #6fd39a; }
.badge.bad { background: #3b1d22; color: #ff9aa6; }
h2 { font-size: 15px; font-weight: 600; margin: 0 0 10px; }
h3 { font-size: 13px; font-weight: 500; color: #8a8fa0; margin: 4px 0 6px; }
#problems { margin: 0; padding-left: 18px; color: #f0b34a; }
#problems li { margin: 4px 0; }
.grid { display: grid; grid-template-columns: repeat(2, 1fr); gap: 2px 16px; }
.feature { display: flex; align-items: center; gap: 8px; padding: 6px 4px;
           border-bottom: 1px solid #20222a; }
.feature .status { margin-left: auto; color: #8a8fa0; font-size: 13px; }
.dot { width: 8px; height: 8px; border-radius: 50%; background: #5a5f70;
       flex: none; }
.dot.ok { background: #4caf7d; }
.hint { color: #8a8fa0; margin: 0 0 10px; font-size: 13px; }
.cols { display: grid; grid-template-columns: 1fr 1fr; gap: 16px; }
table { width: 100%; border-collapse: collapse; }
td { padding: 6px 4px; border-bottom: 1px solid #20222a; vertical-align: top;
     overflow-wrap: anywhere; }
tr:last-child td { border-bottom: 0; }
td:first-child { color: #8a8fa0; width: 40%; }
.cols td:first-child { color: inherit; }
.cols td:last-child { text-align: right; color: #8a8fa0;
                      font-variant-numeric: tabular-nums; }
.none { color: #8a8fa0; padding: 6px 4px; }
button { padding: 6px 14px; border-radius: 999px; border: 1px solid #2e3240;
         background: #22252f; color: inherit; font: inherit; cursor: pointer; }
button:hover { background: #2a2e3a; }
)CSS";

// textContent/createElement only (Trusted Types enforced).
inline constexpr char kGpuJs[] = R"JS('use strict';
const pending = new Map();
const listeners = new Map();
let nextId = 0;
window.cr = {
  webUIResponse(id, ok, value) {
    const p = pending.get(id);
    if (!p) return;
    pending.delete(id);
    ok ? p.resolve(value) : p.reject(value);
  },
  webUIListenerCallback(event, ...args) {
    const f = listeners.get(event);
    if (f) f(...args);
  },
};
function send(message, ...args) {
  const id = 'cb' + nextId++;
  return new Promise((resolve, reject) => {
    pending.set(id, {resolve, reject});
    chrome.send(message, [id, ...args]);
  });
}
function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}
function rows(tbody, items, key, value, empty) {
  const trs = items.map((i) => {
    const tr = el('tr');
    tr.append(el('td', '', i[key]), el('td', '', i[value]));
    return tr;
  });
  if (!trs.length) {
    const tr = el('tr');
    const td = el('td', 'none', empty);
    td.colSpan = 2;
    tr.append(td);
    trs.push(tr);
  }
  tbody.replaceChildren(...trs);
}

let report = null;
function render(r) {
  report = r;
  document.getElementById('gpu').textContent = r.gpu;
  document.getElementById('driver').textContent =
      r.driver ? 'Driver: ' + r.driver : '';
  const accel = document.getElementById('accel');
  accel.textContent = !r.ready ? 'Starting…'
      : r.accelerated ? 'Hardware accelerated' : 'Acceleration off';
  accel.className = 'badge ' + (r.ready ? (r.accelerated ? 'ok' : 'bad') : '');

  const ps = document.getElementById('problems-section');
  ps.hidden = !r.problems.length;
  document.getElementById('problems')
      .replaceChildren(...r.problems.map((p) => el('li', '', p)));

  document.getElementById('features').replaceChildren(...r.features.map((f) => {
    const row = el('div', 'feature');
    row.append(el('span', 'dot' + (f.ok ? ' ok' : '')), f.name,
               el('span', 'status', f.status));
    return row;
  }));
  const later = 'None reported (lists can take a few seconds to appear)';
  rows(document.getElementById('decode'), r.decode, 'codec', 'max', later);
  rows(document.getElementById('encode'), r.encode, 'codec', 'max', later);
  rows(document.getElementById('details'), r.details, 'key', 'value', '');
}

function reportText(r) {
  const lines = ['VELOCITY graphics report', '', 'GPU: ' + r.gpu,
                 'Driver: ' + (r.driver || 'unknown'),
                 'Hardware acceleration: ' + (r.accelerated ? 'on' : 'off'), ''];
  if (r.problems.length) lines.push('Problems:', ...r.problems.map((p) => '- ' + p), '');
  lines.push('Features:', ...r.features.map((f) => `- ${f.name}: ${f.status}`), '');
  lines.push('Video decode: ' + (r.decode.map((c) => `${c.codec} (${c.max})`).join(', ') || 'none'));
  lines.push('Video encode: ' + (r.encode.map((c) => `${c.codec} (${c.max})`).join(', ') || 'none'), '');
  lines.push(...r.details.map((d) => `${d.key}: ${d.value}`));
  return lines.join('\n');
}

// Clipboard via a temporary textarea: works on a click without needing a
// clipboard permission (which VELOCITY denies by default).
const copy = document.getElementById('copy');
copy.addEventListener('click', () => {
  if (!report) return;
  const area = el('textarea');
  area.value = reportText(report);
  area.style.position = 'fixed';
  area.style.opacity = '0';
  document.body.append(area);
  area.select();
  const ok = document.execCommand('copy');
  area.remove();
  copy.textContent = ok ? 'Copied' : 'Copy failed';
  setTimeout(() => copy.textContent = 'Copy report', 2000);
});

async function load() {
  render(await send('get'));
}
listeners.set('gpu-info-changed', load);
load();
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_GPU_RESOURCES_H_
