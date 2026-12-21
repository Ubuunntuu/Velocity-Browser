#ifndef VELOCITY_BROWSER_WEBUI_SECURITY_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_SECURITY_RESOURCES_H_

namespace velocity {

inline constexpr char kSecurityHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Security</title>
<link rel="stylesheet" href="security.css">
<script src="security.js" defer></script>
</head>
<body>
<main>
  <header>
    <h1>Security</h1>
    <p id="summary" class="summary"></p>
  </header>

  <h2>Protection</h2>
  <ul id="checks" class="checks"></ul>
  <button id="settings" type="button">Change in Settings</button>

  <h2>Recent activity <small>last 30 days</small></h2>
  <p id="empty" class="empty" hidden>Nothing yet. Blocked dangerous sites,
    certificate errors, HTTPS warnings and held downloads show up here.</p>
  <ul id="events" class="events"></ul>
  <button id="clear" type="button" hidden>Clear activity</button>
</main>
</body>
</html>
)HTML";

inline constexpr char kSecurityCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
main { max-width: 760px; margin: 0 auto; padding: 32px 24px 64px; }
h1 { font-size: 26px; font-weight: 600; margin: 0 0 6px; }
h2 { font-size: 16px; font-weight: 600; margin: 32px 0 12px; }
h2 small { font-weight: 400; color: #8a8fa0; font-size: 13px; margin-left: 6px; }
.summary { color: #b8bccb; margin: 0; }
.summary::before { content: "\25CF"; margin-right: 6px; }
.summary.good::before { color: #3dd68c; }
.summary.warn::before { color: #f0b34a; }
ul { list-style: none; padding: 0; margin: 0; }
.checks li { display: grid; grid-template-columns: 22px 1fr; gap: 2px 10px;
             padding: 10px 14px; border-radius: 10px; background: #1b1d24;
             margin-bottom: 6px; }
.checks .dot { grid-row: span 2; width: 10px; height: 10px; border-radius: 50%;
               margin-top: 5px; background: #3dd68c; }
.checks .off .dot { background: #f0b34a; }
.checks .na .dot { background: #5b6070; }
.checks .name { font-weight: 600; }
.checks .detail { color: #8a8fa0; font-size: 13px; }
.events li { display: grid; grid-template-columns: 150px 1fr; gap: 10px;
             padding: 8px 2px; border-bottom: 1px solid #22252f; }
.events time { color: #8a8fa0; font-size: 13px; }
.events .host { font-family: ui-monospace, monospace; font-size: 13px;
                color: #b8bccb; overflow-wrap: anywhere; }
.events .bad { color: #ff8a8e; }
.empty { color: #8a8fa0; }
button { margin-top: 12px; padding: 7px 16px; border-radius: 999px;
         border: 1px solid #2e3240; background: #22252f; color: inherit;
         font: inherit; cursor: pointer; }
button:hover { background: #2a2e3a; }
)CSS";

// textContent only (Trusted Types enforced).
inline constexpr char kSecurityJs[] = R"JS('use strict';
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
const count = (n) => n ? Number(n).toLocaleString() + ' rules' : 'list not loaded yet';

function checks(s) {
  const sb = s.sandbox;
  const sandboxOn = sb.seccomp && (sb.userns || sb.suid);
  const ns = [sb.pidns && 'PID', sb.netns && 'network'].filter(Boolean).join(' + ');
  const dns = {off: 'Off (your system resolver)', automatic: 'Automatic (encrypted when possible)',
               strict: 'Strict (always encrypted)'}[s.dnsMode] || s.dnsMode || 'unknown';
  return [
    ['Page sandbox', sandboxOn,
     sandboxOn ? `Sites run in locked-down processes (seccomp-bpf${ns ? ', own ' + ns + ' namespaces' : ''})`
               : 'The sandbox is not fully active: check your system\'s user namespaces'],
    ['Site isolation', s.siteIsolation,
     s.siteIsolation ? 'Every site gets its own process' : 'Off'],
    ['Certificate checks', true, 'Always on. Sites with invalid certificates never load'],
    ['HTTPS-only', s.httpsOnly, s.httpsOnly ? 'Pages load securely; you\'re warned otherwise' : 'Off'],
    ['Dangerous-site warnings', s.dangerousSites,
     s.dangerousSites ? 'Phishing, malware and scam sites: ' + count(s.threatRules) : 'Off'],
    ['Secure DNS', s.dnsMode && s.dnsMode !== 'off',
     dns + (s.dnsProvider && s.dnsMode !== 'off' ? ' · ' + s.dnsProvider : '')],
    ['Third-party cookies blocked', s.thirdPartyCookies, s.thirdPartyCookies ? 'Sites can\'t follow you with cookies' : 'Off'],
    ['Tracker blocking', s.trackers, s.trackers ? count(s.trackerRules) : 'Off'],
    ['Ad blocking', s.ads, s.ads ? count(s.adRules) : 'Off'],
    ['Fingerprint protection', s.fingerprinting,
     s.fingerprinting ? 'Canvas, WebGL and audio readouts differ per site' : 'Off'],
    ['Certificate Transparency', s.ctEnforced,
     (s.ctEnforced ? 'Certificates must be publicly logged, so a mis-issued one can\'t be used in secret'
                   : 'Paused: the log list is over 10 weeks old and couldn\'t be updated') +
     ' · log list from ' + new Date(s.ctListDate).toLocaleDateString() +
     (s.ctListUpdated ? ' (updated daily)' : ' (built in)')],
  ];
}

const EVENTS = {
  dangerous_blocked: (e) => ['Blocked a ' + (e.detail || 'dangerous') + ' site', true],
  dangerous_bypassed: () => ['You opened a site that was flagged as dangerous', true],
  certificate_error: (e) => ['Refused an invalid certificate' + (e.detail ? ' (' + e.detail + ')' : ''), true],
  https_warning: () => ['Warned about an insecure (http) connection', false],
  https_bypassed: () => ['You continued to an insecure (http) site', false],
  download_held: (e) => ['Held a download (' + (e.detail || 'dangerous') + ')', true],
  download_kept: () => ['You kept a dangerous download', true],
  extension_installed: (e) => ['Extension added' + (e.detail ? ' (' + e.detail + ')' : '') + ': off until you approve it', false],
  extension_install_refused: (e) => ['Refused to install an extension' + (e.detail ? ' (' + e.detail + ')' : ''), true],
  extension_approved: (e) => ['You turned on an extension' + (e.detail ? ' (access: ' + e.detail + ')' : ''), false],
  extension_turned_off: () => ['You turned off an extension', false],
  extension_removed: () => ['Extension removed', false],
  extension_updated: (e) => ['Extension updated' + (e.detail ? ' (' + e.detail + ')' : ''), false],
  extension_needs_approval: (e) => ['An extension asks for more access and was turned off' + (e.detail ? ' (' + e.detail + ')' : ''), true],
};

function render(s) {
  const list = document.getElementById('checks');
  list.textContent = '';
  let off = 0;
  for (const [name, on, detail] of checks(s)) {
    if (on === false) off++;
    const li = el('li', on === null ? 'na' : on ? 'on' : 'off');
    li.append(el('span', 'dot'), el('span', 'name', name), el('span', 'detail', detail));
    list.append(li);
  }
  const summary = document.getElementById('summary');
  summary.className = 'summary ' + (off ? 'warn' : 'good');
  summary.textContent = off ? `${off} protection${off > 1 ? 's are' : ' is'} turned off`
                            : 'All protections are on';
  if (s.private) summary.textContent += ' · Private window: activity here isn\'t saved';

  const events = document.getElementById('events');
  events.textContent = '';
  for (const e of s.events) {
    const fn = EVENTS[e.event];
    if (!fn) continue;
    const [text, bad] = fn(e);
    const li = el('li');
    const t = el('time', '', new Date(e.time).toLocaleString());
    const body = el('div');
    body.append(el('div', bad ? 'bad' : '', text), el('div', 'host', e.host));
    li.append(t, body);
    events.append(li);
  }
  document.getElementById('empty').hidden = s.events.length > 0;
  document.getElementById('clear').hidden = s.events.length === 0;
}

const load = () => send('get').then(render);
document.getElementById('settings').addEventListener('click', () => chrome.send('openSettings', []));
document.getElementById('clear').addEventListener('click', () => {
  chrome.send('clearEvents', []);
  setTimeout(load, 100);
});
load();
document.addEventListener('visibilitychange', () => { if (!document.hidden) load(); });
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_SECURITY_RESOURCES_H_
