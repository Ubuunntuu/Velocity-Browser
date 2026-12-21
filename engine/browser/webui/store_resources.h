#ifndef VELOCITY_BROWSER_WEBUI_STORE_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_STORE_RESOURCES_H_

namespace velocity {

inline constexpr char kStoreHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Get extensions</title>
<link rel="stylesheet" href="store.css">
<script src="store.js" defer></script>
</head>
<body>
<header>
  <h1>Get extensions</h1>
  <a class="manage" href="chrome://extensions/">Manage extensions</a>
</header>
<main>
  <p id="private" class="note" hidden>Extensions never run in private
    windows. What you add here is for your regular windows.</p>
  <p id="test-store" class="note" hidden>Test run: a local stand-in for the
    Chrome Web Store is in use.</p>

  <section class="card hero">
    <h2>Find extensions in the Chrome Web Store</h2>
    <form id="search" class="row">
      <input id="query" type="search" placeholder="Search the Chrome Web Store"
             autocomplete="off" aria-label="Search the Chrome Web Store">
      <button class="primary" type="submit">Search the store</button>
    </form>
    <p class="hint">Opens the store's own search. On an extension's page,
      click <b>Add to VELOCITY</b> in the toolbar (next to the puzzle
      piece).</p>
  </section>

  <section class="card">
    <h2>Add from a store link</h2>
    <form id="add" class="row">
      <input id="link" type="text" autocomplete="off" spellcheck="false"
             placeholder="https://chromewebstore.google.com/detail/…"
             aria-label="Chrome Web Store link">
      <button type="submit">Add</button>
    </form>
    <p id="status" class="status" role="status" hidden></p>
    <div id="jobs"></div>
  </section>

  <section class="card">
    <div class="row between">
      <h2>Added from the store</h2>
      <button id="check" type="button">Check for updates</button>
    </div>
    <p id="last-check" class="hint"></p>
    <div id="installed"></div>
    <p id="none" class="hint" hidden>Nothing yet.</p>
    <p class="hint">VELOCITY checks these for updates every few hours. An
      update that asks for more access is turned off until you approve it
      on Manage extensions.</p>
  </section>

  <section class="card">
    <h2>How VELOCITY keeps this safe</h2>
    <ul>
      <li>Extensions are downloaded only from Google's servers, without
        your cookies or browsing data.</li>
      <li>Each one must carry the Chrome Web Store's signature and its
        developer's, and must be exactly the extension you asked for.
        Anything else is refused and noted in the security center.</li>
      <li>It's unpacked in an isolated process, then stays off until you've
        read what it can do and turned it on.</li>
    </ul>
  </section>
</main>
</body>
</html>
)HTML";

inline constexpr char kStoreCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; padding: 10px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; z-index: 1; display: flex;
         align-items: center; gap: 16px; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
h2 { font-size: 15px; font-weight: 600; margin: 0 0 10px; }
a { color: #8fb3ff; }
.manage { margin-left: auto; }
main { max-width: 760px; margin: 0 auto; padding: 8px 24px 48px; }
.card { background: #1a1c23; border: 1px solid #262934; border-radius: 12px;
        padding: 16px 18px; margin-top: 16px; }
.hero { background: linear-gradient(135deg, #1d2333, #1a1c23 60%);
        border-color: #2e3a5a; }
.row { display: flex; gap: 8px; align-items: center; }
.row.between { justify-content: space-between; }
.row.between h2 { margin: 0; }
input { flex: 1; min-width: 0; padding: 7px 12px; border-radius: 999px;
        border: 1px solid #2e3240; background: #14151a; color: inherit;
        font: inherit; }
input:focus { outline: none; border-color: #4f7bd9; }
.hint { color: #8a8fa0; margin: 10px 0 0; font-size: 13px; }
.note { background: #1f2129; border: 1px solid #2e3240; border-radius: 8px;
        padding: 8px 12px; margin: 16px 0 0; }
.status { border-radius: 8px; padding: 8px 12px; margin: 12px 0 0;
          background: #1b2a22; border: 1px solid #2f6b4a; }
.status.error { background: #3b1d22; border-color: #ff6b7d; color: #ffb3bc; }
.item { display: flex; align-items: center; gap: 12px; padding: 10px 0;
        border-top: 1px solid #262934; }
.item:first-child { border-top: 0; }
.item.focus .name { color: #8fb3ff; }
.badge { width: 32px; height: 32px; border-radius: 8px; background: #2a2e3a;
         display: grid; place-items: center; font-weight: 600; flex: none; }
.grow { flex: 1; min-width: 0; }
.name { font-weight: 600; overflow-wrap: anywhere; }
.sub { color: #8a8fa0; font-size: 12px; overflow-wrap: anywhere; }
.sub.error { color: #ff9aa6; }
.pill { font-size: 12px; padding: 2px 10px; border-radius: 999px;
        white-space: nowrap; border: 1px solid #2e3240; }
.pill.on { background: #1b2a22; border-color: #2f6b4a; color: #8fe3b0; }
.pill.waiting, .pill.more { background: #2d2714; border-color: #c9a227;
                            color: #f0d57a; }
.pill.off { color: #8a8fa0; }
ul { margin: 0; padding-left: 20px; color: #c3c6d1; }
li { margin: 4px 0; }
button, .button { padding: 5px 14px; border-radius: 999px;
         border: 1px solid #2e3240; background: #22252f; color: inherit;
         font: inherit; cursor: pointer; white-space: nowrap;
         text-decoration: none; }
button:hover, .button:hover { background: #2a2e3a; }
button.primary, .button.primary { background: #23365a; border-color: #4f7bd9; }
button.primary:hover, .button.primary:hover { background: #2a4170; }
button:disabled { opacity: .5; cursor: default; }
)CSS";

// textContent/createElement only (Trusted Types enforced). Names come from
// extensions' manifests and are never inserted as HTML.
inline constexpr char kStoreJs[] = R"JS('use strict';
const pending = new Map();
let nextId = 0;
const listeners = new Map();
window.cr = {
  webUIResponse(id, ok, value) {
    const p = pending.get(id);
    if (!p) return;
    pending.delete(id);
    ok ? p.resolve(value) : p.reject(value);
  },
  webUIListenerCallback(name, ...args) {
    const f = listeners.get(name);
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
function status(text, error) {
  const s = document.getElementById('status');
  s.hidden = !text;
  s.textContent = text || '';
  s.classList.toggle('error', !!error);
}

const STORE = 'https://chromewebstore.google.com/';
const PHASES = {
  checking: 'Asking the Chrome Web Store…',
  downloading: 'Downloading…',
  verifying: 'Checking its signatures…',
  installing: 'Adding…',
};
const STATES = {on: 'On', off: 'Off', waiting: 'Waiting for your approval',
                more: 'Asks for more access'};
// ?id=<extension>: opened by "Add to VELOCITY" for that extension.
const focusId = new URLSearchParams(location.search).get('id');
let moved = false;

function badge(name) {
  return el('div', 'badge', (name || '?').trim().charAt(0).toUpperCase());
}
function manageLink(id, label, primary) {
  const a = el('a', 'button' + (primary ? ' primary' : ''), label);
  a.href = 'chrome://extensions/?id=' + encodeURIComponent(id);
  return a;
}

function job(j) {
  const row = el('div', 'item');
  row.dataset.id = j.id;
  row.dataset.phase = j.phase;
  if (j.id === focusId) row.classList.add('focus');
  row.append(badge(j.name));
  const text = el('div', 'grow');
  text.append(el('div', 'name', j.name || 'Extension ' + j.id));
  let sub;
  if (!j.done) sub = el('div', 'sub', PHASES[j.phase] || j.phase);
  else if (j.error) sub = el('div', 'sub error', 'Not added: ' + j.error + '.');
  else if (j.upToDate) sub = el('div', 'sub', 'Already in VELOCITY and up to date.');
  else if (j.update) sub = el('div', 'sub', 'Updated.');
  else sub = el('div', 'sub', 'Added. It stays off until you approve it.');
  text.append(sub);
  row.append(text);
  if (j.done && !j.error) row.append(manageLink(j.id,
      j.update ? 'Manage' : 'Review and turn on', !j.update));
  return row;
}

function installedRow(x) {
  const row = el('div', 'item');
  row.dataset.id = x.id;
  row.append(badge(x.name));
  const text = el('div', 'grow');
  text.append(el('div', 'name', x.name));
  text.append(el('div', 'sub', 'Version ' + x.version));
  row.append(text);
  row.append(el('span', 'pill ' + x.state, STATES[x.state] || x.state));
  row.append(manageLink(x.id, 'Manage'));
  return row;
}

function render(s) {
  document.getElementById('private').hidden = !s.private;
  document.getElementById('test-store').hidden = !s.testStore;
  const jobs = (s.jobs || []).filter((j) => !j.update || j.done || j.id === focusId);
  document.getElementById('jobs').replaceChildren(...jobs.map(job));
  const installed = s.installed || [];
  document.getElementById('installed').replaceChildren(...installed.map(installedRow));
  document.getElementById('none').hidden = installed.length > 0;
  const check = document.getElementById('check');
  check.disabled = !!s.checking || !s.available;
  check.textContent = s.checking ? 'Checking…' : 'Check for updates';
  const last = document.getElementById('last-check');
  last.textContent = s.lastCheck
      ? 'Last checked ' + new Date(s.lastCheck).toLocaleString() +
        (s.lastResult ? ': ' + s.lastResult : '')
      : '';
  // Added from its store page: go straight to the approval screen.
  const mine = (s.jobs || []).find((j) => j.id === focusId);
  if (mine && mine.done && !mine.error && !mine.update && !moved) {
    moved = true;
    location.replace('chrome://extensions/?id=' + encodeURIComponent(focusId));
  }
}

document.getElementById('search').addEventListener('submit', (e) => {
  e.preventDefault();
  const q = document.getElementById('query').value.trim();
  location.href = q ? STORE + 'search/' + encodeURIComponent(q) : STORE;
});
document.getElementById('add').addEventListener('submit', async (e) => {
  e.preventDefault();
  const input = document.getElementById('link');
  status('');
  const r = await send('add', input.value);
  if (r.ok) {
    input.value = '';
  } else {
    status(r.error, true);
  }
});
document.getElementById('check').addEventListener('click', async () => {
  render(await send('checkUpdates'));
});
listeners.set('changed', render);
send('state').then(render);
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_STORE_RESOURCES_H_
