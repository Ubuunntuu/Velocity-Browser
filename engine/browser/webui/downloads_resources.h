#ifndef VELOCITY_BROWSER_WEBUI_DOWNLOADS_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_DOWNLOADS_RESOURCES_H_

// Static files for chrome://downloads, compiled into the binary.
namespace velocity {

inline constexpr char kDownloadsHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Downloads</title>
<link rel="stylesheet" href="downloads.css">
<script src="downloads.js" defer></script>
</head>
<body>
<header><h1>Downloads</h1><span id="where">Saved to ~/Downloads</span></header>
<main id="list" aria-live="polite"></main>
<p id="empty" hidden>No downloads yet.</p>
</body>
</html>
)HTML";

inline constexpr char kDownloadsCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; display: flex; gap: 14px;
         align-items: baseline; padding: 14px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
#where { color: #8a8fa0; }
main { max-width: 760px; margin: 0 auto; padding: 16px 24px; }
.card { background: #1a1c23; border: 1px solid #262934; border-radius: 10px;
        padding: 12px 14px; margin-bottom: 10px; }
.card.danger { border-color: #8a3a44; background: #241a1d; }
.name { font-weight: 600; overflow: hidden; text-overflow: ellipsis;
        white-space: nowrap; }
.name.dim { color: #8a8fa0; text-decoration: line-through; font-weight: 400; }
.host { color: #8a8fa0; font-size: 12px; margin-top: 2px; overflow: hidden;
        text-overflow: ellipsis; white-space: nowrap; }
.bar { height: 4px; border-radius: 2px; background: #262934; margin: 10px 0 6px;
       overflow: hidden; }
.fill { height: 100%; background: #3d8bff; width: 0; }
.fill.indeterminate { width: 30%; }
.status { color: #b5b9c6; font-size: 12px; font-variant-numeric: tabular-nums; }
.warn { color: #ff9aa6; font-size: 13px; margin: 8px 0 4px; }
.actions { display: flex; gap: 8px; margin-top: 8px; }
button { padding: 5px 12px; border-radius: 7px; border: 1px solid #2e3240;
         background: #22252f; color: inherit; cursor: pointer; font: inherit; }
button:hover { background: #2a2e3a; }
button.primary { background: #2a4d85; border-color: #3d8bff; }
button.bad { border-color: #8a3a44; color: #ff9aa6; }
#empty { color: #8a8fa0; text-align: center; margin-top: 40px; }
)CSS";

// textContent/createElement only (Trusted Types enforced): file names come
// from servers and must never be parsed as markup.
inline constexpr char kDownloadsJs[] = R"JS('use strict';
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

const list = document.getElementById('list');
const empty = document.getElementById('empty');
const ACTIVE = new Set(['in_progress', 'paused', 'dangerous']);

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

function bytes(n) {
  if (!(n > 0)) return '0 B';
  const u = ['B', 'KB', 'MB', 'GB', 'TB'];
  const i = Math.min(u.length - 1, Math.floor(Math.log(n) / Math.log(1024)));
  return (n / 1024 ** i).toFixed(i ? 1 : 0) + ' ' + u[i];
}

function duration(s) {
  if (!isFinite(s) || s < 0) return '';
  if (s < 60) return Math.ceil(s) + ' s left';
  if (s < 3600) return Math.ceil(s / 60) + ' min left';
  return (s / 3600).toFixed(1) + ' h left';
}

function host(url) {
  try { return new URL(url).host || url; } catch { return url; }
}

function button(label, action, guid, cls) {
  const b = el('button', cls, label);
  b.type = 'button';
  b.addEventListener('click', async () => {
    await send(action, guid);
    refresh();
  });
  return b;
}

function card(d) {
  const c = el('div', 'card' + (d.state === 'dangerous' ? ' danger' : ''));
  const gone = d.state === 'cancelled' || d.state === 'interrupted';
  c.append(el('div', 'name' + (gone ? ' dim' : ''), d.name || 'download'));
  c.append(el('div', 'host', host(d.url)));
  const actions = el('div', 'actions');

  if (d.state === 'dangerous') {
    c.append(el('div', 'warn', d.danger === 'url'
        ? host(d.url) + ' is listed as a malware or scam site. This file ' +
          'is very likely to harm your computer.'
        : 'This type of file can run programs on your computer. ' +
          'Only keep it if you trust ' + host(d.url) + '.'));
    actions.append(button('Discard', 'discard', d.guid, 'primary'),
                   button('Keep anyway', 'keep', d.guid, 'bad'));
  } else if (d.state === 'in_progress' || d.state === 'paused') {
    const bar = el('div', 'bar');
    const fill = el('div', 'fill' + (d.total > 0 ? '' : ' indeterminate'));
    if (d.total > 0) fill.style.width = (100 * d.received / d.total) + '%';
    bar.append(fill);
    c.append(bar);
    let status = bytes(d.received) + (d.total > 0 ? ' of ' + bytes(d.total) : '');
    if (d.state === 'paused') status += ' · Paused';
    else if (d.speed > 0) {
      status += ' · ' + bytes(d.speed) + '/s';
      if (d.total > 0) status += ' · ' + duration((d.total - d.received) / d.speed);
    }
    c.append(el('div', 'status', status));
    actions.append(d.state === 'paused'
                       ? button('Resume', 'resume', d.guid, 'primary')
                       : button('Pause', 'pause', d.guid),
                   button('Cancel', 'cancel', d.guid));
  } else if (d.state === 'complete') {
    c.append(el('div', 'status', bytes(d.received)));
    if (d.canOpen) actions.append(button('Open', 'open', d.guid, 'primary'));
    actions.append(button('Show in folder', 'show', d.guid),
                   button('Remove from list', 'remove', d.guid));
  } else {
    c.append(el('div', 'status', d.state === 'cancelled' ? 'Cancelled' : 'Failed'));
    if (d.canResume) actions.append(button('Retry', 'resume', d.guid, 'primary'));
    actions.append(button('Remove from list', 'remove', d.guid));
  }
  c.append(actions);
  return c;
}

let timer = 0;
async function refresh() {
  clearTimeout(timer);
  const items = await send('list');
  const frag = document.createDocumentFragment();
  for (const d of items) frag.append(card(d));
  list.replaceChildren(frag);
  empty.hidden = items.length > 0;
  // Poll only while the tab is visible: fast while something is moving,
  // slowly otherwise so newly started downloads still appear.
  if (!document.hidden)
    timer = setTimeout(refresh, items.some((d) => ACTIVE.has(d.state)) ? 500 : 2000);
}

document.addEventListener('visibilitychange', () => {
  if (!document.hidden) refresh();
});
refresh();
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_DOWNLOADS_RESOURCES_H_
