#ifndef VELOCITY_BROWSER_WEBUI_HISTORY_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_HISTORY_RESOURCES_H_

// Static files for chrome://history, compiled into the binary (no disk reads,
// nothing an attacker can swap at runtime).
namespace velocity {

inline constexpr char kHistoryHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>History</title>
<link rel="stylesheet" href="history.css">
<script src="history.js" defer></script>
</head>
<body>
<header>
  <h1>History</h1>
  <input id="search" type="search" placeholder="Search history" autofocus
         aria-label="Search history">
  <button id="clear" type="button">Clear all history</button>
</header>
<main id="list" aria-live="polite"></main>
<button id="more" type="button" hidden>Load older</button>
<p id="empty" hidden>No history.</p>
</body>
</html>
)HTML";

inline constexpr char kHistoryCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; display: flex; gap: 12px;
         align-items: center; padding: 14px 24px; background: #1e2028;
         border-bottom: 1px solid #262934; }
h1 { font-size: 18px; font-weight: 600; margin: 0 12px 0 0; }
#search { flex: 1; max-width: 560px; padding: 8px 12px; border-radius: 8px;
          border: 1px solid #262934; background: #14151a; color: inherit; }
button { padding: 7px 12px; border-radius: 8px; border: 1px solid #262934;
         background: #181a21; color: inherit; cursor: pointer; }
button:hover { background: #22252f; }
#clear.confirm { background: #3b1d22; border-color: #ff6b7d; color: #ff9aa6; }
main { max-width: 900px; margin: 0 auto; padding: 8px 24px 24px; }
h2 { font-size: 12px; text-transform: uppercase; letter-spacing: .08em;
     color: #8a8fa0; margin: 22px 0 6px; }
.row { display: flex; align-items: center; gap: 14px; padding: 6px 8px;
       border-radius: 6px; }
.row:hover { background: #1e2028; }
.time { color: #8a8fa0; width: 64px; flex: none; font-variant-numeric: tabular-nums; }
.link { flex: 1; min-width: 0; display: flex; gap: 10px; text-decoration: none;
        color: #e6e8ef; }
.title { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.host { color: #8a8fa0; flex: none; }
.del { padding: 2px 8px; border: none; background: none; color: #8a8fa0; }
#more, #empty { display: block; margin: 10px auto 30px; }
#empty { color: #8a8fa0; text-align: center; }
)CSS";

// Uses only textContent/createElement (Trusted Types is enforced), so page
// titles from the web cannot inject markup or script.
inline constexpr char kHistoryJs[] = R"JS('use strict';
const pending = new Map();
let nextId = 0;
// The browser answers chrome.send() calls through cr.webUIResponse.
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

const list = document.getElementById('list');
const more = document.getElementById('more');
const empty = document.getElementById('empty');
const search = document.getElementById('search');
const clear = document.getElementById('clear');
const PAGE = 150;
let oldest = 0, lastDay = '', generation = 0;

const dayFmt = new Intl.DateTimeFormat(undefined,
    {weekday: 'long', year: 'numeric', month: 'long', day: 'numeric'});
const timeFmt = new Intl.DateTimeFormat(undefined,
    {hour: '2-digit', minute: '2-digit'});

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

function render(items, append) {
  if (!append) { list.replaceChildren(); lastDay = ''; }
  const frag = document.createDocumentFragment();
  for (const item of items) {
    const when = new Date(item.time);
    const day = dayFmt.format(when);
    if (day !== lastDay) { frag.append(el('h2', '', day)); lastDay = day; }
    let url;
    try { url = new URL(item.url); } catch { continue; }
    if (url.protocol !== 'https:' && url.protocol !== 'http:') continue;
    const row = el('div', 'row');
    row.append(el('span', 'time', timeFmt.format(when)));
    const link = el('a', 'link');
    link.href = url.href;
    link.title = url.href;
    link.append(el('span', 'title', item.title || url.href),
                el('span', 'host', url.hostname));
    const del = el('button', 'del', '×');
    del.type = 'button';
    del.title = 'Remove from history';
    del.setAttribute('aria-label', 'Remove ' + url.href + ' from history');
    del.addEventListener('click', async () => {
      await send('remove', url.href);
      load(false);
    });
    row.append(link, del);
    frag.append(row);
  }
  list.append(frag);
}

async function load(append) {
  const gen = ++generation;
  const items = await send('query', search.value, append ? oldest : 0);
  if (gen !== generation) return;  // a newer query superseded this one
  if (items.length) oldest = items[items.length - 1].time;
  render(items, append);
  more.hidden = items.length < PAGE;
  empty.hidden = append || items.length > 0;
}

let debounce = 0;
search.addEventListener('input', () => {
  clearTimeout(debounce);
  debounce = setTimeout(() => load(false), 120);
});
more.addEventListener('click', () => load(true));

// Two-step confirm (no modal dialogs): first click arms, second clears.
let armed = 0;
clear.addEventListener('click', async () => {
  if (!armed) {
    clear.classList.add('confirm');
    clear.textContent = 'Click again to delete everything';
    armed = setTimeout(() => {
      armed = 0;
      clear.classList.remove('confirm');
      clear.textContent = 'Clear all history';
    }, 4000);
    return;
  }
  clearTimeout(armed);
  armed = 0;
  clear.classList.remove('confirm');
  clear.textContent = 'Clear all history';
  await send('clearAll');
  load(false);
});

load(false);
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_HISTORY_RESOURCES_H_
