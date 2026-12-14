#ifndef VELOCITY_BROWSER_WEBUI_SETTINGS_RESOURCES_H_
#define VELOCITY_BROWSER_WEBUI_SETTINGS_RESOURCES_H_

// Static files for chrome://settings, compiled into the binary.
namespace velocity {

inline constexpr char kSettingsHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Settings</title>
<link rel="stylesheet" href="settings.css">
<script src="settings.js" defer></script>
</head>
<body>
<header><h1>Settings</h1></header>
<main>
  <section>
    <h2>Search engine</h2>
    <p class="hint">Used when you type words in the address bar.</p>
    <div id="engines" class="choices" role="radiogroup" aria-label="Search engine"></div>
  </section>

  <section>
    <h2>On startup</h2>
    <div class="choices" role="radiogroup" aria-label="On startup">
      <label><input type="radio" name="startup" value="restore">
        Continue where you left off</label>
      <label><input type="radio" name="startup" value="new_tab">
        Open a new tab</label>
    </div>
  </section>

  <section>
    <h2>Appearance</h2>
    <p class="hint">Websites that support it follow this theme.</p>
    <div class="choices" role="radiogroup" aria-label="Website appearance">
      <label><input type="radio" name="website_appearance" value="dark"> Dark</label>
      <label><input type="radio" name="website_appearance" value="light"> Light</label>
    </div>
    <label class="toggle"><input type="checkbox" id="show_bookmarks_bar">
      Show bookmarks bar <span class="kbd">Ctrl+Shift+B</span></label>
  </section>

  <section>
    <h2>Performance</h2>
    <p class="hint">What VELOCITY does with tabs you aren't looking at.
      Frozen tabs pause and resume instantly; suspended tabs free their
      memory and reload when clicked. Tabs playing sound, sharing your
      screen or with unsaved changes are never paused.</p>
    <div class="choices" role="radiogroup" aria-label="Performance profile">
      <label><input type="radio" name="performance_profile" value="auto">
        <span>Automatic<small>Balanced when plugged in, Battery saver on battery</small></span></label>
      <label><input type="radio" name="performance_profile" value="balanced">
        <span>Balanced<small>Freeze after 5 minutes, suspend after 30</small></span></label>
      <label><input type="radio" name="performance_profile" value="maximum">
        <span>Maximum performance<small>Background tabs keep running at full speed</small></span></label>
      <label><input type="radio" name="performance_profile" value="gaming">
        <span>Gaming<small>Leaves CPU and GPU to your game: freeze after 30 seconds, suspend after 10 minutes, energy-saving pages</small></span></label>
      <label><input type="radio" name="performance_profile" value="battery">
        <span>Battery saver<small>Freeze after 1 minute, suspend after 10, energy-saving pages</small></span></label>
      <label><input type="radio" name="performance_profile" value="custom">
        <span>Custom<small>Choose your own times below</small></span></label>
    </div>
    <div id="custom" hidden>
      <div class="sub">Freeze background tabs</div>
      <div class="choices inline" role="radiogroup" aria-label="Freeze background tabs">
        <label><input type="radio" name="freeze_after_minutes" value="1"> 1 min</label>
        <label><input type="radio" name="freeze_after_minutes" value="5"> 5 min</label>
        <label><input type="radio" name="freeze_after_minutes" value="15"> 15 min</label>
        <label><input type="radio" name="freeze_after_minutes" value="0"> Never</label>
      </div>
      <div class="sub">Suspend background tabs</div>
      <div class="choices inline" role="radiogroup" aria-label="Suspend background tabs">
        <label><input type="radio" name="suspend_after_minutes" value="10"> 10 min</label>
        <label><input type="radio" name="suspend_after_minutes" value="30"> 30 min</label>
        <label><input type="radio" name="suspend_after_minutes" value="60"> 1 hour</label>
        <label><input type="radio" name="suspend_after_minutes" value="0"> Never</label>
      </div>
    </div>
    <p class="hint">If your computer runs low on memory, idle tabs are
      suspended sooner whatever the profile.</p>
    <button id="open-performance" type="button">Open performance monitor
      <span class="kbd">Shift+Esc</span></button>
    <button id="open-gpu" type="button">Graphics diagnostics</button>
  </section>

  <section>
    <h2>Privacy</h2>
    <label class="toggle"><input type="checkbox" id="https_only">
      <span>HTTPS-only mode<small>Load sites securely and warn before
        connecting to one that isn't</small></span></label>
    <label class="toggle"><input type="checkbox" id="block_third_party_cookies">
      <span>Block third-party cookies<small>Stops sites from tracking you
        across other sites. A few embedded logins or widgets may stop working</small></span></label>
    <label class="toggle"><input type="checkbox" id="block_trackers">
      <span>Block trackers<small>Stops known tracking scripts and pixels
        from other companies (EasyPrivacy list). Turn it off for a single
        site with the shield button in the toolbar</small></span></label>
    <button id="open-site-data" type="button">See and remove site data</button>
    <div class="sub">Secure DNS</div>
    <p class="hint">Looks up site addresses over an encrypted connection, so
      your network and internet provider can't see which sites you visit.</p>
    <div class="choices" role="radiogroup" aria-label="Secure DNS">
      <label><input type="radio" name="dns_mode" value="automatic">
        <span>On<small>Falls back to your network's DNS if the secure one fails,
          so names on your home network keep working</small></span></label>
      <label><input type="radio" name="dns_mode" value="strict">
        <span>Strict<small>Never unencrypted. Local names (like nas.lan) and
          some captive Wi-Fi portals won't work</small></span></label>
      <label><input type="radio" name="dns_mode" value="off">
        <span>Off<small>Use your network's DNS</small></span></label>
    </div>
    <div class="row" id="dns-provider-row">
      <label for="dns_provider">Provider</label>
      <select id="dns_provider"></select>
    </div>
    <p class="hint" id="dns-note"></p>
    <div id="tracker-sites-box" hidden>
      <div class="sub">Trackers allowed on</div>
      <div id="tracker-sites" class="choices"></div>
    </div>
  </section>

  <section>
    <h2>Clear browsing data</h2>
    <div class="row">
      <label for="range">Time range</label>
      <select id="range">
        <option value="hour">Last hour</option>
        <option value="day">Last 24 hours</option>
        <option value="week">Last 7 days</option>
        <option value="4weeks">Last 4 weeks</option>
        <option value="all" selected>All time</option>
      </select>
    </div>
    <div class="checks">
      <label><input type="checkbox" name="clear" value="history" checked> Browsing history</label>
      <label><input type="checkbox" name="clear" value="downloads" checked> Download list (files stay on disk)</label>
      <label><input type="checkbox" name="clear" value="cookies" checked> Cookies and site data (signs you out of most sites)</label>
      <label><input type="checkbox" name="clear" value="cache" checked> Cached images and files</label>
    </div>
    <button id="clear" type="button">Clear data</button>
    <span id="clear-status" role="status"></span>
  </section>
</main>
</body>
</html>
)HTML";

inline constexpr char kSettingsCss[] = R"CSS(
:root { color-scheme: dark; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
header { position: sticky; top: 0; padding: 14px 24px; background: #1f2129;
         border-bottom: 1px solid #262934; z-index: 1; }
h1 { font-size: 18px; font-weight: 600; margin: 0; }
main { max-width: 680px; margin: 0 auto; padding: 8px 24px 48px; }
section { background: #1a1c23; border: 1px solid #262934; border-radius: 12px;
          padding: 16px 18px; margin-top: 16px; }
h2 { font-size: 15px; font-weight: 600; margin: 0 0 4px; }
.hint { color: #8a8fa0; margin: 0 0 10px; font-size: 13px; }
.choices, .checks { display: flex; flex-direction: column; gap: 2px;
                    margin: 8px 0; }
label { display: flex; align-items: center; gap: 10px; padding: 7px 8px;
        border-radius: 8px; cursor: pointer; }
label:hover { background: #22252f; }
input[type=radio], input[type=checkbox] { accent-color: #3d8bff;
  width: 16px; height: 16px; margin: 0; }
.toggle { margin-top: 6px; }
label small { display: block; color: #8a8fa0; font-size: 12px; margin-top: 1px; }
.choices.inline { flex-direction: row; flex-wrap: wrap; gap: 4px; margin: 4px 0 8px; }
.sub { color: #8a8fa0; font-size: 12px; margin: 10px 8px 0; }
#custom { margin: 0 0 0 26px; }
.site { display: flex; align-items: center; padding: 4px 8px; }
.site span { flex: 1; }
.site button { margin: 0; padding: 3px 12px; font-size: 12px; }
.kbd { margin-left: auto; color: #8a8fa0; font-size: 12px; }
button .kbd { margin-left: 8px; }
.row { display: flex; align-items: center; gap: 12px; margin: 8px 8px 4px; }
select { background: #14151a; color: inherit; border: 1px solid #2e3240;
         border-radius: 8px; padding: 6px 10px; font: inherit; }
button { margin: 10px 8px 0; padding: 7px 16px; border-radius: 999px;
         border: 1px solid #2e3240; background: #22252f; color: inherit;
         font: inherit; cursor: pointer; }
button:hover { background: #2a2e3a; }
button.confirm { background: #3b1d22; border-color: #ff6b7d; color: #ff9aa6; }
#clear-status { color: #8a8fa0; margin-left: 6px; }
)CSS";

// textContent/createElement only (Trusted Types enforced).
inline constexpr char kSettingsJs[] = R"JS('use strict';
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

// `numeric`: the setting is a number (radio values are strings in HTML).
function radioGroup(name, value, numeric = false, onChange = null) {
  for (const input of document.querySelectorAll(`input[name="${name}"]`)) {
    input.checked = input.value === String(value);
    input.addEventListener('change', () => {
      if (!input.checked) return;
      send('set', name, numeric ? Number(input.value) : input.value);
      if (onChange) onChange(input.value);
    });
  }
}

function setupDns(s) {
  const select = document.getElementById('dns_provider');
  const note = document.getElementById('dns-note');
  const row = document.getElementById('dns-provider-row');
  for (const p of s.dns_providers) {
    const o = document.createElement('option');
    o.value = p.id;
    o.textContent = p.name;
    select.append(o);
  }
  select.value = s.dns_provider;
  const modes = [...document.querySelectorAll('input[name="dns_mode"]')];
  const refresh = () => {
    const mode = modes.find((m) => m.checked)?.value;
    row.hidden = note.hidden = mode === 'off';
    note.textContent = s.dns_providers.find((p) => p.id === select.value)?.note || '';
  };
  const save = () => {
    const mode = modes.find((m) => m.checked)?.value || 'automatic';
    send('setDns', mode, select.value);
    refresh();
  };
  for (const m of modes) {
    m.checked = m.value === s.dns_mode;
    m.addEventListener('change', save);
  }
  select.addEventListener('change', save);
  refresh();
}

function renderTrackerSites(sites) {
  const box = document.getElementById('tracker-sites-box');
  box.hidden = !sites.length;
  document.getElementById('tracker-sites').replaceChildren(...sites.map((site) => {
    const row = document.createElement('div');
    row.className = 'site';
    const name = document.createElement('span');
    name.textContent = site;
    const remove = document.createElement('button');
    remove.type = 'button';
    remove.textContent = 'Block again';
    remove.addEventListener('click', async () =>
        renderTrackerSites(await send('blockTrackersOn', site)));
    row.append(name, remove);
    return row;
  }));
}

async function init() {
  const s = await send('get');

  // Search engines come from the browser (single source of truth).
  const engines = document.getElementById('engines');
  for (const e of s.engines) {
    const label = document.createElement('label');
    const input = document.createElement('input');
    input.type = 'radio';
    input.name = 'search_engine';
    input.value = e.id;
    label.append(input, document.createTextNode(' ' + e.name));
    engines.append(label);
  }
  radioGroup('search_engine', s.search_engine);
  radioGroup('startup', s.startup);
  radioGroup('website_appearance', s.website_appearance);
  const custom = document.getElementById('custom');
  const showCustom = (v) => custom.hidden = v !== 'custom';
  radioGroup('performance_profile', s.performance_profile, false, showCustom);
  showCustom(s.performance_profile);
  radioGroup('freeze_after_minutes', s.freeze_after_minutes, true);
  radioGroup('suspend_after_minutes', s.suspend_after_minutes, true);

  renderTrackerSites(s.tracker_allowed_sites);
  setupDns(s);
  for (const key of ['https_only', 'block_third_party_cookies', 'block_trackers']) {
    const box = document.getElementById(key);
    box.checked = s[key];
    box.addEventListener('change', () => send('set', key, box.checked));
  }

  const bar = document.getElementById('show_bookmarks_bar');
  bar.checked = s.show_bookmarks_bar;
  bar.addEventListener('change', () => send('set', 'show_bookmarks_bar', bar.checked));
}

// Clearing is destructive: first click arms, second click (within 4 s) clears.
const clear = document.getElementById('clear');
const status = document.getElementById('clear-status');
let armed = 0;
function disarm() {
  clearTimeout(armed);
  armed = 0;
  clear.classList.remove('confirm');
  clear.textContent = 'Clear data';
}
clear.addEventListener('click', async () => {
  const types = [...document.querySelectorAll('input[name="clear"]:checked')]
                    .map((i) => i.value);
  if (!types.length) {
    status.textContent = 'Nothing selected.';
    return;
  }
  if (!armed) {
    clear.classList.add('confirm');
    clear.textContent = 'Click again to clear';
    status.textContent = '';
    armed = setTimeout(disarm, 4000);
    return;
  }
  disarm();
  clear.disabled = true;
  status.textContent = 'Clearing…';
  try {
    const ok = await send('clearData', types, document.getElementById('range').value);
    status.textContent = ok ? 'Cleared.' : 'Some data could not be cleared.';
  } catch {
    status.textContent = 'Could not clear data.';
  }
  clear.disabled = false;
});

document.getElementById('open-performance')
    .addEventListener('click', () => send('openPage', 'performance'));
document.getElementById('open-site-data')
    .addEventListener('click', () => send('openPage', 'site-data'));
document.getElementById('open-gpu')
    .addEventListener('click', () => send('openPage', 'gpu'));

init();
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_SETTINGS_RESOURCES_H_
