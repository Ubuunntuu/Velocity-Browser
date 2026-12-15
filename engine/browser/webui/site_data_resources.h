#ifndef VELOCITY_BROWSER_WEBUI_SITE_DATA_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_SITE_DATA_RESOURCES_H_

namespace velocity {

inline constexpr char kSiteDataHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Site data</title>
<link rel="stylesheet" href="site_data.css">
<script src="site_data.js" defer></script>
</head>
<body>
<header>
  <h1>Site data</h1>
  <input id="search" type="search" placeholder="Search sites" aria-label="Search sites">
</header>
<main>
  <section>
    <div class="head">
      <div><span id="summary">Loading…</span>
        <p class="hint">Cookies, local storage and databases sites keep on
          this computer. Removing a site's data signs you out of it.</p></div>
      <button id="remove-all" type="button">Remove all</button>
    </div>
    <div id="list" role="list"></div>
    <p id="empty" class="hint" hidden>No site data.</p>
  </section>
</main>
</body>
</html>
)HTML";

inline constexpr char kSiteDataCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; padding: 10px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; z-index: 1; display: flex;
         align-items: center; gap: 16px; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
#search { margin-left: auto; width: 260px; background: #14151a;
          color: inherit; border: 1px solid #2e3240; border-radius: 999px;
          padding: 6px 14px; font: inherit; }
main { max-width: 760px; margin: 0 auto; padding: 8px 24px 48px; }
section { background: #1a1c23; border: 1px solid #262934; border-radius: 12px;
          padding: 16px 18px; margin-top: 16px; }
.head { display: flex; align-items: flex-start; gap: 16px;
        margin-bottom: 8px; }
.head > div { flex: 1; }
#summary { font-weight: 600; }
.hint { color: #8a8fa0; margin: 4px 0 0; font-size: 13px; }
.row { display: flex; align-items: center; gap: 12px; padding: 8px 6px;
       border-top: 1px solid #20222a; border-radius: 6px; }
.row:hover { background: #1f2129; }
.name { flex: 1; min-width: 0; }
.site { font-weight: 500; }
.hosts { color: #8a8fa0; font-size: 12px; white-space: nowrap;
         overflow: hidden; text-overflow: ellipsis; }
.size { color: #8a8fa0; font-size: 13px; white-space: nowrap;
        font-variant-numeric: tabular-nums; }
button { padding: 5px 14px; border-radius: 999px; border: 1px solid #2e3240;
         background: #22252f; color: inherit; font: inherit; cursor: pointer;
         white-space: nowrap; }
button:hover { background: #2a2e3a; }
button.confirm { background: #3b1d22; border-color: #ff6b7d; color: #ff9aa6; }
button:disabled { opacity: .5; cursor: default; }
.row button { font-size: 12px; padding: 3px 12px; }
)CSS";

// textContent/createElement only (Trusted Types enforced).
inline constexpr char kSiteDataJs[] = R"JS('use strict';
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
function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}
function size(bytes) {
  if (bytes < 1024) return bytes ? bytes + ' B' : '';
  if (bytes < 1048576) return (bytes / 1024).toFixed(0) + ' KB';
  return (bytes / 1048576).toFixed(1) + ' MB';
}
function describe(bytes, cookies) {
  const parts = [];
  if (cookies) parts.push(cookies + (cookies === 1 ? ' cookie' : ' cookies'));
  if (bytes) parts.push(size(bytes));
  return parts.join(' · ');
}

// Destructive: the first click arms, a second one within 4 s acts.
function confirming(button, label, action) {
  let armed = 0;
  button.addEventListener('click', async () => {
    if (!armed) {
      button.classList.add('confirm');
      button.textContent = 'Click again';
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
    button.textContent = 'Removing…';
    render(await action());
  });
}

let data = {sites: []};
function render(d) {
  data = d;
  const q = document.getElementById('search').value.trim().toLowerCase();
  const sites = d.sites.filter((s) =>
      !q || s.site.includes(q) || s.hosts.some((h) => h.includes(q)));
  document.getElementById('summary').textContent = d.sites.length
      ? `${d.sites.length} site${d.sites.length === 1 ? '' : 's'} · ` +
        describe(d.bytes, d.cookies)
      : 'No site data';
  document.getElementById('empty').hidden = sites.length > 0;
  const all = document.getElementById('remove-all');
  all.hidden = !d.sites.length;
  document.getElementById('list').replaceChildren(...sites.map((s) => {
    const row = el('div', 'row');
    row.setAttribute('role', 'listitem');
    const name = el('div', 'name');
    name.append(el('div', 'site', s.site));
    const others = s.hosts.filter((h) => h !== s.site);
    if (others.length) name.append(el('div', 'hosts', others.join(', ')));
    const remove = el('button', '', 'Remove');
    remove.type = 'button';
    remove.setAttribute('aria-label', 'Remove data for ' + s.site);
    confirming(remove, 'Remove', () => send('remove', s.site));
    row.append(name, el('span', 'size', describe(s.bytes, s.cookies)), remove);
    return row;
  }));
}

const all = document.getElementById('remove-all');
confirming(all, 'Remove all', async () => {
  const d = await send('remove', '');
  all.disabled = false;
  all.classList.remove('confirm');
  all.textContent = 'Remove all';
  return d;
});
document.getElementById('search').addEventListener('input', () => render(data));
send('list').then(render);
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_SITE_DATA_RESOURCES_H_
