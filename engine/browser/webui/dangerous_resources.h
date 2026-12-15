#ifndef VELOCITY_BROWSER_WEBUI_DANGEROUS_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_DANGEROUS_RESOURCES_H_

namespace velocity {

inline constexpr char kDangerousHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Dangerous site</title>
<link rel="stylesheet" href="dangerous.css">
<script src="dangerous.js" defer></script>
</head>
<body>
<main>
  <div class="icon" aria-hidden="true">!</div>
  <h1 id="title">Dangerous site ahead</h1>
  <p id="why"></p>
  <p class="url" id="url"></p>
  <div class="buttons">
    <button id="back" class="primary" type="button" autofocus>Go back to safety</button>
    <button id="details" type="button">Details</button>
  </div>
  <section id="more" hidden>
    <p id="source"></p>
    <p>Lists can be wrong. If you're sure this site is safe, you can open it
      anyway; VELOCITY won't warn about it again until you restart.</p>
    <button id="proceed" class="danger" type="button">Open the site anyway (unsafe)</button>
  </section>
  <p class="hint">You can turn these warnings off in Settings › Privacy &amp; security.</p>
</main>
</body>
</html>
)HTML";

inline constexpr char kDangerousCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #2a1215; color: #f2e6e8;
       font: 15px system-ui, sans-serif; }
main { max-width: 600px; margin: 12vh auto 0; padding: 0 24px; }
.icon { width: 48px; height: 48px; border-radius: 50%; background: #e5484d;
        color: #fff; font: 700 26px system-ui; display: flex;
        align-items: center; justify-content: center; }
h1 { font-size: 24px; font-weight: 600; margin: 18px 0 10px; }
p { color: #dcc4c8; line-height: 1.5; margin: 8px 0; }
.url { font-family: ui-monospace, monospace; font-size: 13px; color: #b99aa0;
       overflow-wrap: anywhere; }
.buttons { display: flex; gap: 10px; margin: 22px 0 18px; }
button { padding: 8px 18px; border-radius: 999px; border: 1px solid #5a2b31;
         background: #3a1a1f; color: inherit; font: inherit; cursor: pointer; }
button:hover { background: #4a2229; }
button.primary { background: #f2e6e8; border-color: #f2e6e8; color: #2a1215;
                 font-weight: 600; }
button.primary:hover { background: #fff; }
button.danger { background: transparent; border-color: #e5484d; color: #ff8a8e; }
#more { border-top: 1px solid #5a2b31; margin-top: 8px; padding-top: 10px; }
.hint { font-size: 13px; color: #b99aa0; margin-top: 28px; }
)CSS";

// textContent only (Trusted Types enforced).
inline constexpr char kDangerousJs[] = R"JS('use strict';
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
const TEXT = {
  phishing: {
    title: 'Deceptive site ahead',
    why: (h) => `${h} is listed as a phishing site. It may try to trick you into ` +
        'giving away passwords, card numbers or other personal details, often ' +
        'by pretending to be a site you trust.',
    source: 'Reported by phishing feeds (OpenPhish, PhishTank and others).',
  },
  malware: {
    title: 'This site serves malware',
    why: (h) => `${h} is listed as distributing malicious software. Files from ` +
        'it can infect your computer or steal your data.',
    source: 'Reported by abuse.ch URLhaus.',
  },
  scam: {
    title: 'Dangerous site ahead',
    why: (h) => `${h} is listed as a scam: fake downloads, fake virus alerts, ` +
        'tech-support fraud or similar.',
    source: 'Listed in uBlock Origin\'s badware list.',
  },
};
document.getElementById('back').addEventListener('click', () => chrome.send('back', []));
document.getElementById('details').addEventListener('click', () => {
  document.getElementById('more').hidden = false;
  document.getElementById('details').hidden = true;
});
document.getElementById('proceed').addEventListener('click', () => chrome.send('proceed', []));
send('info').then((info) => {
  const t = TEXT[info.kind] || TEXT.phishing;
  document.getElementById('title').textContent = t.title;
  document.title = t.title;
  document.getElementById('why').textContent = t.why(info.host || 'This site');
  document.getElementById('source').textContent = t.source;
  document.getElementById('url').textContent = info.url;
  if (!info.canProceed) document.getElementById('proceed').hidden = true;
});
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_DANGEROUS_RESOURCES_H_
