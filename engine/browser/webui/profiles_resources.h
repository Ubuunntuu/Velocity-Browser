#ifndef VELOCITY_BROWSER_WEBUI_PROFILES_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_PROFILES_RESOURCES_H_

// Static files for velocity://profiles, compiled into the binary.
namespace velocity {

inline constexpr char kProfilesHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Profiles</title>
<link rel="stylesheet" href="profiles.css">
<script src="profiles.js" defer></script>
</head>
<body>
<header><h1>Profiles</h1></header>
<main>
  <p class="hint">Each profile has its own history, bookmarks, settings,
    logins and open tabs. Profiles can be open side by side.</p>
  <div id="list"></div>
  <form id="add">
    <input id="name" maxlength="40" placeholder="New profile name"
           aria-label="New profile name" autocomplete="off">
    <button type="submit">Add profile</button>
  </form>
</main>
</body>
</html>
)HTML";

inline constexpr char kProfilesCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; padding: 14px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
main { max-width: 640px; margin: 0 auto; padding: 8px 24px 48px; }
.hint { color: #8a8fa0; }
.card { display: flex; align-items: center; gap: 12px; background: #1a1c23;
        border: 1px solid #262934; border-radius: 12px; padding: 10px 14px;
        margin-bottom: 10px; }
.avatar { width: 32px; height: 32px; border-radius: 50%; flex: none;
          display: grid; place-items: center; color: #fff; font-weight: 600; }
.name { flex: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis;
        white-space: nowrap; font-weight: 500; }
.tag { color: #8a8fa0; font-size: 12px; }
.edit { flex: 1; padding: 6px 8px; border-radius: 8px; font: inherit;
        color: inherit; background: #14151a; border: 1px solid #3d8bff; }
button { padding: 5px 12px; border-radius: 999px; border: 1px solid #2e3240;
         background: #22252f; color: inherit; font: inherit; cursor: pointer; }
button:hover { background: #2a2e3a; }
button:disabled { opacity: .4; cursor: default; }
button.confirm { background: #3b1d22; border-color: #ff6b7d; color: #ff9aa6; }
form { display: flex; gap: 10px; margin-top: 18px; }
#name { flex: 1; padding: 8px 12px; border-radius: 8px; font: inherit;
        color: inherit; background: #14151a; border: 1px solid #2e3240; }
)CSS";

// textContent/createElement only (Trusted Types enforced).
inline constexpr char kProfilesJs[] = R"JS('use strict';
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

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

function button(label, onClick) {
  const b = el('button', '', label);
  b.type = 'button';
  b.addEventListener('click', onClick);
  return b;
}

function rename(card, p) {
  const input = el('input', 'edit');
  input.value = p.name;
  input.maxLength = 40;
  input.setAttribute('aria-label', 'Profile name');
  card.replaceChildren(card.firstChild, input);
  input.focus();
  input.select();
  let done = false;
  const finish = async (save) => {
    if (done) return;
    done = true;
    render(save && input.value.trim() && input.value !== p.name
               ? await send('rename', p.dir, input.value.trim())
               : await send('list'));
  };
  input.addEventListener('keydown', (e) => {
    if (e.key === 'Enter') finish(true);
    if (e.key === 'Escape') finish(false);
  });
  input.addEventListener('blur', () => finish(true));
}

function render(profiles) {
  const frag = document.createDocumentFragment();
  for (const p of profiles) {
    const card = el('div', 'card');
    const avatar = el('div', 'avatar', (p.name[0] || '?').toUpperCase());
    avatar.style.background = p.color;  // "#rrggbb" from the browser
    card.append(avatar, el('div', 'name', p.name));
    if (p.current) card.append(el('span', 'tag', 'This window'));
    else card.append(button('Open', () => send('open', p.dir)));
    card.append(button('Rename', () => rename(card, p)));

    // Deleting is permanent: first click arms, second click (4 s) deletes.
    let armed = 0;
    const del = button('Delete', async () => {
      if (!armed) {
        del.classList.add('confirm');
        del.textContent = 'Delete all its data?';
        armed = setTimeout(() => {
          armed = 0;
          del.classList.remove('confirm');
          del.textContent = 'Delete';
        }, 4000);
        return;
      }
      clearTimeout(armed);
      await send('delete', p.dir);
      setTimeout(async () => render(await send('list')), 200);
    });
    del.disabled = profiles.length < 2;
    del.title = del.disabled ? 'You need at least one profile' : '';
    card.append(del);
    frag.append(card);
  }
  list.replaceChildren(frag);
}

document.getElementById('add').addEventListener('submit', async (e) => {
  e.preventDefault();
  const name = document.getElementById('name');
  render(await send('create', name.value.trim()));
  name.value = '';
});

(async () => render(await send('list')))();
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_PROFILES_RESOURCES_H_
