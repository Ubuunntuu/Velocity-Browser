#ifndef VELOCITY_BROWSER_WEBUI_BOOKMARKS_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_BOOKMARKS_RESOURCES_H_

// Static files for chrome://bookmarks, compiled into the binary.
namespace velocity {

inline constexpr char kBookmarksHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Bookmarks</title>
<link rel="stylesheet" href="bookmarks.css">
<script src="bookmarks.js" defer></script>
</head>
<body>
<header>
  <h1>Bookmarks</h1>
  <input id="search" type="search" placeholder="Search bookmarks" autofocus
         aria-label="Search bookmarks">
  <span id="count"></span>
</header>
<main id="list" aria-live="polite"></main>
<p id="empty" hidden>No bookmarks yet. Press Ctrl+D on any page to add one.</p>
</body>
</html>
)HTML";

inline constexpr char kBookmarksCss[] = R"CSS(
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
#count { color: #8a8fa0; }
main { max-width: 900px; margin: 0 auto; padding: 8px 24px 24px; }
h2 { font-size: 12px; text-transform: uppercase; letter-spacing: .08em;
     color: #8a8fa0; margin: 22px 0 6px; }
.row { display: flex; align-items: center; gap: 10px; padding: 6px 8px;
       border-radius: 6px; }
.row:hover { background: #1e2028; }
.link { flex: 1; min-width: 0; display: flex; gap: 10px; text-decoration: none;
        color: #e6e8ef; }
.title { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.host { color: #8a8fa0; flex: none; }
.edit { flex: 1; padding: 5px 8px; border-radius: 6px; color: inherit;
        border: 1px solid #3d8bff; background: #14151a; font: inherit; }
button { padding: 2px 8px; border: none; border-radius: 6px; background: none;
         color: #8a8fa0; cursor: pointer; font: inherit; }
button:hover { background: #262934; color: #e6e8ef; }
#empty { color: #8a8fa0; text-align: center; margin-top: 40px; }
)CSS";

// textContent/createElement only (Trusted Types enforced): bookmark titles
// come from web pages and must never be parsed as markup.
inline constexpr char kBookmarksJs[] = R"JS('use strict';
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
const search = document.getElementById('search');
const count = document.getElementById('count');
let all = [];

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

function startRename(row, item) {
  const input = el('input', 'edit');
  input.value = item.title;
  input.setAttribute('aria-label', 'Bookmark name');
  row.replaceChildren(input);
  input.focus();
  input.select();
  let done = false;
  const finish = async (save) => {
    if (done) return;
    done = true;
    if (save && input.value.trim() && input.value !== item.title)
      await send('rename', item.id, input.value.trim());
    load();
  };
  input.addEventListener('keydown', (e) => {
    if (e.key === 'Enter') finish(true);
    if (e.key === 'Escape') finish(false);
  });
  input.addEventListener('blur', () => finish(true));
}

function render() {
  const q = search.value.trim().toLowerCase();
  const items = q ? all.filter((b) => b.title.toLowerCase().includes(q) ||
                                      b.url.toLowerCase().includes(q))
                  : all;
  const frag = document.createDocumentFragment();
  let folder = null;
  for (const item of items) {
    let url;
    try { url = new URL(item.url); } catch { continue; }
    if (url.protocol !== 'https:' && url.protocol !== 'http:') continue;
    if (item.folder !== folder) {
      folder = item.folder;
      frag.append(el('h2', '', folder));
    }
    const row = el('div', 'row');
    const link = el('a', 'link');
    link.href = url.href;
    link.title = url.href;
    link.append(el('span', 'title', item.title || url.href),
                el('span', 'host', url.hostname));
    const rename = el('button', '', 'Rename');
    rename.type = 'button';
    rename.addEventListener('click', () => startRename(row, item));
    const del = el('button', '', '×');
    del.type = 'button';
    del.title = 'Delete bookmark';
    del.setAttribute('aria-label', 'Delete bookmark ' + (item.title || url.href));
    del.addEventListener('click', async () => {
      await send('remove', item.id);
      load();
    });
    row.append(link, rename, del);
    frag.append(row);
  }
  list.replaceChildren(frag);
  count.textContent = items.length + ' of ' + all.length;
  empty.hidden = all.length > 0;
}

async function load() {
  const result = await send('list');
  if (!result.loaded) {  // model still loading from disk
    setTimeout(load, 100);
    return;
  }
  all = result.items;
  render();
}

search.addEventListener('input', render);  // client-side filter: instant
load();
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_BOOKMARKS_RESOURCES_H_
