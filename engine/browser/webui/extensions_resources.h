#ifndef VELOCITY_BROWSER_WEBUI_EXTENSIONS_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_EXTENSIONS_RESOURCES_H_

namespace velocity {

inline constexpr char kExtensionsHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Extensions</title>
<link rel="stylesheet" href="extensions.css">
<script src="extensions.js" defer></script>
</head>
<body>
<header>
  <h1>Extensions</h1>
  <div class="actions">
    <button id="load-unpacked" type="button">Load from folder…</button>
    <button id="install-crx" type="button">Install .crx file…</button>
  </div>
</header>
<main>
  <p id="private" class="note" hidden>Extensions never run in private
    windows. Changes here apply to your regular windows.</p>
  <p id="status" class="status" role="status" hidden></p>
  <p class="hint">New extensions stay off until you read what they can do
    and turn them on. If an update asks for more, it's turned off until you
    approve the new access. VELOCITY's own ad and tracker blocking keeps
    working whatever extensions do.</p>
  <div id="list"></div>
  <p id="empty" class="hint" hidden>No extensions yet. Load one from a
    folder (an unpacked extension) or install a signed .crx file.</p>
</main>
</body>
</html>
)HTML";

inline constexpr char kExtensionsCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; padding: 10px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; z-index: 1; display: flex;
         align-items: center; gap: 16px; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
.actions { margin-left: auto; display: flex; gap: 8px; }
main { max-width: 760px; margin: 0 auto; padding: 8px 24px 48px; }
.hint { color: #8a8fa0; margin: 12px 0 0; font-size: 13px; }
.note { background: #1f2129; border: 1px solid #2e3240; border-radius: 8px;
        padding: 8px 12px; margin: 16px 0 0; }
.status { border-radius: 8px; padding: 8px 12px; margin: 16px 0 0;
          background: #1b2a22; border: 1px solid #2f6b4a; }
.status.error { background: #3b1d22; border-color: #ff6b7d; color: #ffb3bc; }
.card { background: #1a1c23; border: 1px solid #262934; border-radius: 12px;
        padding: 16px 18px; margin-top: 16px; }
.card.attention { border-color: #c9a227; }
.card.focus { border-color: #5b8def; box-shadow: 0 0 0 1px #5b8def; }
.top { display: flex; align-items: flex-start; gap: 12px; }
.badge { width: 36px; height: 36px; border-radius: 8px; background: #2a2e3a;
         display: grid; place-items: center; font-weight: 600;
         flex: none; }
.title { flex: 1; min-width: 0; }
.name { font-weight: 600; font-size: 15px; }
.version, .source { color: #8a8fa0; font-size: 12px; }
.source { overflow-wrap: anywhere; }
.desc { margin: 6px 0 0; color: #c3c6d1; }
.pill { font-size: 12px; padding: 2px 10px; border-radius: 999px;
        white-space: nowrap; border: 1px solid #2e3240; }
.pill.on { background: #1b2a22; border-color: #2f6b4a; color: #8fe3b0; }
.pill.waiting, .pill.more { background: #2d2714; border-color: #c9a227;
                            color: #f0d57a; }
.pill.off { color: #8a8fa0; }
h2 { font-size: 13px; font-weight: 600; margin: 14px 0 4px; color: #c3c6d1; }
ul { margin: 0; padding-left: 20px; }
li { margin: 2px 0; }
.warn { color: #f0d57a; }
.muted { color: #8a8fa0; }
.new { border-left: 3px solid #c9a227; padding-left: 10px; margin-top: 12px; }
.buttons { display: flex; gap: 8px; margin-top: 14px; flex-wrap: wrap; }
button { padding: 5px 14px; border-radius: 999px; border: 1px solid #2e3240;
         background: #22252f; color: inherit; font: inherit; cursor: pointer;
         white-space: nowrap; }
button:hover { background: #2a2e3a; }
button.primary { background: #23365a; border-color: #4f7bd9; }
button.primary:hover { background: #2a4170; }
button.confirm { background: #3b1d22; border-color: #ff6b7d; color: #ff9aa6; }
button:disabled { opacity: .5; cursor: default; }
)CSS";

// textContent/createElement only (Trusted Types enforced). Extension names,
// descriptions and permission names come from the extension's manifest:
// never inserted as HTML.
inline constexpr char kExtensionsJs[] = R"JS('use strict';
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
function list(items) {
  const ul = el('ul');
  for (const i of items) ul.append(el('li', '', i));
  return ul;
}
function status(text, error) {
  const s = document.getElementById('status');
  s.hidden = !text;
  s.textContent = text || '';
  s.classList.toggle('error', !!error);
}

const STATES = {
  on: 'On',
  waiting: 'Waiting for your approval',
  more: 'Asks for more access',
  off: 'Off',
};

// What it can read and change, in plain language.
function accessBlock(access, heading) {
  const box = el('div');
  box.append(el('h2', '', heading));
  if (access.allSites) {
    box.append(el('p', 'warn',
        'Read and change everything on every website you visit, ' +
        'including what you type into pages.'));
  } else if (access.sites.length) {
    box.append(el('p', '', 'Read and change what you see and type on:'));
    box.append(list(access.sites));
  }
  if (access.abilities.length) {
    if (access.allSites || access.sites.length)
      box.append(el('p', '', 'Also:'));
    box.append(list(access.abilities));
  }
  if (!access.allSites && !access.sites.length && !access.abilities.length)
    box.append(el('p', 'muted', 'Nothing beyond running its own pages.'));
  return box;
}

// Destructive: the first click arms, a second one within 4 s acts.
function confirming(button, label, action) {
  let armed = 0;
  button.addEventListener('click', () => {
    if (!armed) {
      button.classList.add('confirm');
      button.textContent = 'Click again to remove';
      armed = setTimeout(() => {
        armed = 0;
        button.classList.remove('confirm');
        button.textContent = label;
      }, 4000);
      return;
    }
    clearTimeout(armed);
    armed = 0;
    button.disabled = true;
    action();
  });
}

async function act(message, id) {
  render(await send(message, id));
}

function card(x) {
  const c = el('section', 'card');
  c.dataset.id = x.id;
  c.dataset.state = x.state;
  if (x.state === 'waiting' || x.state === 'more') c.classList.add('attention');
  const top = el('div', 'top');
  top.append(el('div', 'badge', (x.name || '?').trim().charAt(0).toUpperCase()));
  const title = el('div', 'title');
  title.append(el('div', 'name', x.name));
  title.append(el('div', 'version', 'Version ' + x.version));
  title.append(el('div', 'source', x.source === 'folder'
      ? 'From folder: ' + x.path
      : x.source === 'store' ? 'From ' + (x.storeName || 'the Chrome Web Store')
      : 'Signed package'));
  top.append(title);
  top.append(el('span', 'pill ' + x.state, STATES[x.state] || x.state));
  c.append(top);
  if (x.description) c.append(el('p', 'desc', x.description));

  if (x.state === 'more' && x.more) {
    const n = accessBlock(x.more, 'New: it now also asks to');
    n.classList.add('new');
    c.append(n);
  }
  c.append(accessBlock(x.access,
      x.state === 'on' ? 'It can' : 'If you turn it on, it can'));
  if (x.access.unsupported.length) {
    c.append(el('h2', '', 'Not available in VELOCITY'));
    c.append(el('p', 'muted',
        'It asks for features VELOCITY doesn\'t have yet, so parts of it ' +
        'may not work: ' + x.access.unsupported.join(', ')));
  }
  // A Firefox add-on adapted to run here: what VELOCITY noticed doing so.
  if (x.notes && x.notes.length) {
    c.append(el('h2', '', 'Notes from adding it'));
    const ul = el('ul', 'notes');
    for (const n of x.notes) ul.append(el('li', 'muted', n));
    c.append(ul);
  }

  const b = el('div', 'buttons');
  const add = (label, message, cls) => {
    const btn = el('button', cls || '', label);
    btn.type = 'button';
    btn.dataset.action = message;
    btn.addEventListener('click', () => { btn.disabled = true; act(message, x.id); });
    b.append(btn);
  };
  if (x.state === 'waiting') add('Approve and turn on', 'approve', 'primary');
  if (x.state === 'more') add('Approve new access and turn on', 'approve', 'primary');
  if (x.state === 'off') add('Turn on', 'approve', 'primary');
  if (x.state === 'on') add('Turn off', 'turnOff');
  if (x.source === 'folder') add('Reload', 'reload');
  const remove = el('button', '', 'Remove');
  remove.type = 'button';
  remove.dataset.action = 'remove';
  confirming(remove, 'Remove', () => act('remove', x.id));
  b.append(remove);
  c.append(b);
  return c;
}

function render(state) {
  document.getElementById('private').hidden = !state.private;
  const exts = state.extensions;
  document.getElementById('empty').hidden = exts.length > 0;
  document.getElementById('list').replaceChildren(...exts.map(card));
  // ?id=<extension>: "Manage extension" from its toolbar icon.
  const focus = new URLSearchParams(location.search).get('id');
  const c = focus && [...document.querySelectorAll('.card')]
      .find((x) => x.dataset.id === focus);
  if (c) {
    c.classList.add('focus');
    if (!scrolled) c.scrollIntoView({block: 'center'});
    scrolled = true;
  }
}
let scrolled = false;

async function pick(message, button) {
  button.disabled = true;
  status('');
  try {
    const r = await send(message);
    if (r.cancelled) return;
    if (r.ok) {
      status(`Added "${r.name}". It's off until you approve it below.`);
    } else {
      status('Couldn\'t add the extension: ' + r.error, true);
    }
    render(await send('list'));
  } finally {
    button.disabled = false;
  }
}

listeners.set('changed', render);
const lu = document.getElementById('load-unpacked');
lu.addEventListener('click', () => pick('loadUnpacked', lu));
const ic = document.getElementById('install-crx');
ic.addEventListener('click', () => pick('installCrx', ic));
send('list').then(render);
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_EXTENSIONS_RESOURCES_H_
