#ifndef VELOCITY_BROWSER_WEBUI_NOT_SECURE_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_NOT_SECURE_RESOURCES_H_

namespace velocity {

inline constexpr char kNotSecureHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Not secure</title>
<link rel="stylesheet" href="not_secure.css">
<script src="not_secure.js" defer></script>
</head>
<body>
<main>
  <div class="icon" aria-hidden="true">!</div>
  <h1 id="title">This site doesn't support a secure connection</h1>
  <p id="why"></p>
  <p>Anyone on your network could see or change what you send and receive
    on it, including passwords and card numbers.</p>
  <p class="url" id="url"></p>
  <div class="buttons">
    <button id="back" class="primary" type="button">Go back</button>
    <button id="proceed" type="button">Continue to site</button>
  </div>
  <p class="hint">VELOCITY's HTTPS-only mode is on. You can turn it off in
    Settings › Privacy.</p>
</main>
</body>
</html>
)HTML";

inline constexpr char kNotSecureCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 15px system-ui, sans-serif; }
main { max-width: 560px; margin: 12vh auto 0; padding: 0 24px; }
.icon { width: 44px; height: 44px; border-radius: 50%; background: #3b2a12;
        color: #f0b34a; font: 700 24px system-ui; display: flex;
        align-items: center; justify-content: center; }
h1 { font-size: 22px; font-weight: 600; margin: 18px 0 10px; }
p { color: #b8bccb; line-height: 1.5; margin: 8px 0; }
.url { font-family: ui-monospace, monospace; font-size: 13px; color: #8a8fa0;
       overflow-wrap: anywhere; }
.buttons { display: flex; gap: 10px; margin: 22px 0 18px; }
button { padding: 8px 18px; border-radius: 999px; border: 1px solid #2e3240;
         background: #22252f; color: inherit; font: inherit; cursor: pointer; }
button:hover { background: #2a2e3a; }
button.primary { background: #3d8bff; border-color: #3d8bff; color: #fff; }
button.primary:hover { background: #5a9dff; }
.hint { font-size: 13px; color: #8a8fa0; }
)CSS";

// textContent only (Trusted Types enforced).
inline constexpr char kNotSecureJs[] = R"JS('use strict';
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
const WHY = {
  failed: (h) => `VELOCITY tried the secure (HTTPS) version of ${h}, but it didn't work.`,
  port: (h) => `${h} uses a non-standard port without a secure version VELOCITY can try.`,
  post: (h) => `A form is about to be sent to ${h} without encryption.`,
};
document.getElementById('back').addEventListener('click', () => chrome.send('back', []));
document.getElementById('proceed').addEventListener('click', () => chrome.send('proceed', []));
send('info').then((info) => {
  const why = WHY[info.reason] || WHY.failed;
  document.getElementById('why').textContent = why(info.host || 'this site');
  document.getElementById('url').textContent = info.url;
  if (!info.url) document.getElementById('proceed').hidden = true;
  if (info.reason === 'post')
    document.getElementById('title').textContent = 'This form isn\'t secure';
});
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_NOT_SECURE_RESOURCES_H_
