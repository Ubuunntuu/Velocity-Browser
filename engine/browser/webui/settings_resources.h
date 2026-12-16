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
<nav id="sidebar" aria-label="Settings sections">
  <h1>Settings</h1>
  <input id="find" type="search" placeholder="Search settings" aria-label="Search settings">
  <a href="#general" data-page="general"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M19.4 13a7.6 7.6 0 0 0 0-2l2.1-1.6-2-3.5-2.5 1a7.5 7.5 0 0 0-1.7-1L15 3.3h-4l-.4 2.6a7.5 7.5 0 0 0-1.7 1l-2.5-1-2 3.5L6.6 11a7.6 7.6 0 0 0 0 2l-2.1 1.6 2 3.5 2.5-1a7.5 7.5 0 0 0 1.7 1l.4 2.6h4l.4-2.6a7.5 7.5 0 0 0 1.7-1l2.5 1 2-3.5zM13 15.5a3.5 3.5 0 1 1 0-7 3.5 3.5 0 0 1 0 7z" transform="translate(-1 0)"/></svg>General</a>
  <a href="#appearance" data-page="appearance"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 3a9 9 0 0 0 0 18c.8 0 1.5-.7 1.5-1.5 0-.4-.2-.7-.4-1-.2-.3-.4-.6-.4-1 0-.8.7-1.5 1.5-1.5H16a5 5 0 0 0 5-5c0-4.4-4-8-9-8zM6.5 12a1.5 1.5 0 1 1 0-3 1.5 1.5 0 0 1 0 3zm3-4a1.5 1.5 0 1 1 0-3 1.5 1.5 0 0 1 0 3zm5 0a1.5 1.5 0 1 1 0-3 1.5 1.5 0 0 1 0 3zm3 4a1.5 1.5 0 1 1 0-3 1.5 1.5 0 0 1 0 3z"/></svg>Appearance</a>
  <a href="#performance" data-page="performance"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M13 2 4 14h6l-1 8 9-12h-6z"/></svg>Performance</a>
  <a href="#privacy" data-page="privacy"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 2 4 5v6c0 5 3.4 9.7 8 11 4.6-1.3 8-6 8-11V5z"/></svg>Privacy &amp; security</a>
  <a href="#about" data-page="about"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20zm1 15h-2v-6h2zm0-8h-2V7h2z"/></svg>About VELOCITY</a>
</nav>
<main>
  <h2 id="page-title" class="page-title"></h2>
  <p id="no-results" class="hint" hidden>No settings match your search.</p>
  <section data-page="general">
    <h2>Search engine</h2>
    <p class="hint">Used when you type words in the address bar.</p>
    <div id="engines" class="choices" role="radiogroup" aria-label="Search engine"></div>
    <label class="toggle"><input type="checkbox" id="search_suggestions">
      <span>Search suggestions<small>While you type a search in the address
        bar, what you've typed is sent to your search engine to get
        suggestions (no cookies; never in private windows, never addresses).
        Not available for Bing. Off under Strict and Maximum.</small></span></label>
  </section>

  <section data-page="general">
    <h2>On startup</h2>
    <div class="choices" role="radiogroup" aria-label="On startup">
      <label><input type="radio" name="startup" value="restore">
        Continue where you left off</label>
      <label><input type="radio" name="startup" value="new_tab">
        Open a new tab</label>
    </div>
  </section>

  <section data-page="appearance">
    <h2>New tabs</h2>
    <div class="choices" role="radiogroup" aria-label="New tabs show">
      <label><input type="radio" name="new_tab_page" value="velocity">
        VELOCITY new tab page (clock, search, shortcuts)</label>
      <label><input type="radio" name="new_tab_page" value="blank">
        Blank page</label>
    </div>
    <button id="open-newtab" type="button">Customize new tab page</button>
  </section>

  <section data-page="appearance">
    <h2>Theme and toolbar</h2>
    <p class="hint">Websites that support it follow this theme.</p>
    <div class="choices" role="radiogroup" aria-label="Website appearance">
      <label><input type="radio" name="website_appearance" value="dark"> Dark</label>
      <label><input type="radio" name="website_appearance" value="light"> Light</label>
    </div>
    <label class="toggle"><input type="checkbox" id="show_bookmarks_bar">
      Show bookmarks bar <span class="kbd">Ctrl+Shift+B</span></label>
  </section>

  <section data-page="performance">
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

  <section data-page="privacy">
    <h2>Privacy level</h2>
    <p class="hint">Sets the options below together. Changing any of them
      yourself makes it Custom. No setting makes you anonymous.</p>
    <div class="choices" role="radiogroup" aria-label="Privacy level">
      <label><input type="radio" name="privacy_level" value="standard">
        <span>Standard<small>Blocks trackers, ads, third-party cookies and
          dangerous sites; HTTPS-only; encrypted DNS when possible. Sites work
          normally.</small></span></label>
      <label><input type="radio" name="privacy_level" value="strict">
        <span>Strict<small>Also: DNS is always encrypted, sites can't ask for
          your location, notifications, motion sensors or MIDI, and the cache
          is cleared when VELOCITY closes, and what you type in the address
          bar isn't sent for search suggestions. May break: hotel and airport
          Wi-Fi sign-in pages; sites that need location or notifications
          (allow them per site in Site permissions).</small></span></label>
      <label><input type="radio" name="privacy_level" value="maximum">
        <span>Maximum<small>Also: cookies, site data, history and the
          download list are cleared when VELOCITY closes, and tabs aren't
          restored. You'll be signed out of every site each time you close
          VELOCITY.</small></span></label>
      <label><input type="radio" name="privacy_level" value="custom" disabled>
        <span>Custom<small>Your own mix of the options below.</small></span></label>
    </div>
    <p id="privacy-level-note" class="hint" hidden></p>

    <h2>Clear when VELOCITY closes</h2>
    <p class="hint">If VELOCITY crashes before it finishes, it's done the next
      time it starts, before any page loads.</p>
    <div class="checks">
      <label><input type="checkbox" id="clear_history_on_exit">
        <span>History<small>Also recently closed tabs, and tabs aren't
          restored</small></span></label>
      <label><input type="checkbox" id="clear_cookies_on_exit">
        <span>Cookies and site data<small>Signs you out of sites</small></span></label>
      <label><input type="checkbox" id="clear_cache_on_exit">
        <span>Cached images and files</span></label>
      <label><input type="checkbox" id="clear_downloads_on_exit">
        <span>Download list<small>The files themselves stay</small></span></label>
    </div>
    <div class="sub">Keep history for</div>
    <div class="choices inline" role="radiogroup" aria-label="Keep history for">
      <label><input type="radio" name="history_days" value="1"> 1 day</label>
      <label><input type="radio" name="history_days" value="7"> 1 week</label>
      <label><input type="radio" name="history_days" value="30"> 30 days</label>
      <label><input type="radio" name="history_days" value="0"> 90 days</label>
    </div>

    <h2>Privacy</h2>
    <button id="open-security" type="button">Open the security center</button>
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
    <label class="toggle"><input type="checkbox" id="warn_dangerous_sites">
      <span>Warn about dangerous sites<small>Shows a warning before known
        phishing, malware and scam sites, and holds downloads from them.
        Pages are checked on your computer against public lists; nothing
        about your browsing is sent anywhere</small></span></label>
    <label class="toggle"><input type="checkbox" id="block_ads">
      <span>Block ads<small>Blocks ads, hides leftover ad boxes and stops
        common anti-adblock tricks (EasyList and uBlock Origin's lists).
        Mutes Spotify's web player during audio ads. The shield button
        turns this off for a site too</small></span></label>
    <label class="toggle"><input type="checkbox" id="reduce_fingerprinting">
      <span>Reduce fingerprinting<small>Video calls and other WebRTC pages
        only see the network connection you browse with, not your others
        (like your real address while a VPN is on). This makes you harder
        to recognise, not anonymous</small></span></label>
    <label class="toggle"><input type="checkbox" id="randomize_fingerprints">
      <span>Randomize fingerprints<small>Gives every site slightly different
        canvas, WebGL and audio readings and a common CPU count, so those
        can't be used to recognise you across sites. Pages look and sound the
        same. Rarely, a drawing or audio app may misbehave: turn this off and
        reload it</small></span></label>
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
    <label class="toggle"><input type="checkbox" id="learn_trackers">
      <span>Learn new trackers<small>Blocks other companies' domains that
        try to set identifying cookies on 3 or more sites you visit, even
        if no list knows them yet. A site's own embeds (videos, maps) keep
        working</small></span></label>
    <div id="learned-box" hidden>
      <div class="sub">Learned trackers (<span id="learned-count">0</span>)</div>
      <div id="learned" class="choices"></div>
      <button id="forget-learned" type="button">Forget learned trackers</button>
    </div>
    <div id="tracker-sites-box" hidden>
      <div class="sub">Trackers allowed on</div>
      <div id="tracker-sites" class="choices"></div>
    </div>
  </section>

  <section data-page="privacy">
    <h2>Site permissions</h2>
    <p class="hint">Sites ask before using these; your answers are listed
      below. Private windows ask again and forget their answers.</p>
    <div id="perm-defaults"></div>
    <div class="sub">Sites with your answers</div>
    <div id="perm-sites"></div>
    <p id="perm-none" class="hint" hidden>No site has asked yet.</p>
  </section>

  <section data-page="privacy">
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

  <section data-page="about">
    <h2>VELOCITY</h2>
    <p class="hint">A fast, private browser built on the Chromium engine.</p>
    <div class="facts">
      <span>Engine</span><span id="engine-version">Chromium</span>
      <span>Platform</span><span id="platform">Linux</span>
    </div>
  </section>
</main>
</body>
</html>
)HTML";

inline constexpr char kSettingsCss[] = R"CSS(
:root { color-scheme: dark; }
[hidden] { display: none !important; }
body { margin: 0; background: #14151a; color: #e6e8ef;
       font: 14px system-ui, sans-serif; }
#sidebar { position: fixed; top: 0; left: 0; bottom: 0; width: 240px;
           box-sizing: border-box; padding: 18px 12px; background: #1a1c23;
           border-right: 1px solid #262934; display: flex;
           flex-direction: column; gap: 2px; overflow-y: auto; }
#sidebar h1 { font-size: 18px; font-weight: 600; margin: 0 10px 12px; }
#find { margin: 0 4px 12px; padding: 8px 12px; border-radius: 8px;
        border: 1px solid #2e3240; background: #14151a; color: inherit;
        font: inherit; }
#find:focus { outline: none; border-color: #3d8bff; }
#sidebar a { display: flex; align-items: center; gap: 12px; padding: 9px 12px;
             border-radius: 8px; color: #c8cbd6; text-decoration: none; }
#sidebar a svg { width: 18px; height: 18px; fill: currentColor; flex: none; }
#sidebar a:hover { background: #22252f; color: #e6e8ef; }
#sidebar a[aria-current="page"] { background: #24304a; color: #fff; }
#sidebar a[aria-current="page"] svg { color: #7aa2ff; }
#sidebar a:focus-visible, #find:focus-visible { outline: 2px solid #3d8bff;
                                                outline-offset: 1px; }
main { margin-left: 240px; max-width: 720px; padding: 22px 36px 48px; }
.page-title { font-size: 22px; font-weight: 600; margin: 4px 0 4px; }
.facts { display: grid; grid-template-columns: 110px 1fr; gap: 6px 12px;
         margin: 6px 8px; }
.facts span:nth-child(odd) { color: #8a8fa0; }
@media (max-width: 720px) {
  #sidebar { position: static; width: auto; border-right: 0;
             border-bottom: 1px solid #262934; }
  main { margin-left: 0; padding: 16px; }
}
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
.perm-row { display: flex; align-items: center; gap: 12px; padding: 5px 8px; }
.perm-row span { flex: 1; }
.perm-site { border-top: 1px solid #262934; padding: 8px 0 4px; }
.perm-site:first-child { border-top: 0; }
.perm-origin { font-weight: 600; padding: 2px 8px 4px; word-break: break-all; }
.perm-row button { margin: 0; padding: 3px 12px; font-size: 12px; }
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
// The level is worked out from the settings, so after any change here
// (a level or a single option) the page reloads its state.
function setupPrivacyLevel(s) {
  for (const input of document.querySelectorAll('input[name="privacy_level"]')) {
    input.checked = input.value === s.privacy_level;
    input.addEventListener('change', async () => {
      if (!input.checked || input.value === 'custom') return;
      await send('setPrivacyLevel', input.value);
      location.reload();
    });
  }
  const note = document.getElementById('privacy-level-note');
  note.hidden = s.privacy_level !== 'custom';
  note.textContent = 'Custom: your options differ from every level. Pick a level to reset them.';
}

async function refreshPrivacyLevel() {
  const s = await send('get');
  for (const input of document.querySelectorAll('input[name="privacy_level"]'))
    input.checked = input.value === s.privacy_level;
  document.getElementById('privacy-level-note').hidden = s.privacy_level !== 'custom';
}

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

// Site permissions ---------------------------------------------------------
const PERMS = {camera: 'Camera', microphone: 'Microphone', location: 'Location',
               clipboard: 'Read your clipboard', sensors: 'Motion sensors',
               midi: 'MIDI devices', notifications: 'Notifications'};
function permSelect(value, options, onChange, label) {
  const sel = document.createElement('select');
  sel.setAttribute('aria-label', label);
  for (const [v, text] of options) {
    const o = document.createElement('option');
    o.value = v; o.textContent = text; o.selected = v === value;
    sel.append(o);
  }
  sel.addEventListener('change', () => onChange(sel.value));
  return sel;
}
function renderPermissions(state) {
  const defaults = document.getElementById('perm-defaults');
  defaults.replaceChildren(...Object.entries(PERMS).map(([type, name]) => {
    const row = document.createElement('div');
    row.className = 'perm-row';
    const label = document.createElement('span');
    label.textContent = name;
    row.append(label, permSelect(state.defaults[type],
        [['ask', 'Ask first'], ['block', "Don't allow any site"]],
        async (v) => renderPermissions(await send('setDefaultPermission', type, v)),
        name + ' default'));
    return row;
  }));
  const sites = document.getElementById('perm-sites');
  document.getElementById('perm-none').hidden = state.sites.length > 0;
  sites.replaceChildren(...state.sites.map((site) => {
    const box = document.createElement('div');
    box.className = 'perm-site';
    const origin = document.createElement('div');
    origin.className = 'perm-origin';
    origin.textContent = site.origin;
    box.append(origin);
    for (const [type, value] of Object.entries(site.settings)) {
      const row = document.createElement('div');
      row.className = 'perm-row';
      const label = document.createElement('span');
      label.textContent = PERMS[type] ?? type;
      const reset = document.createElement('button');
      reset.type = 'button';
      reset.textContent = 'Reset';
      reset.setAttribute('aria-label', 'Reset ' + (PERMS[type] ?? type) + ' for ' + site.origin);
      reset.addEventListener('click', async () =>
          renderPermissions(await send('setSitePermission', site.origin, type, 'default')));
      row.append(label, permSelect(value, [['allow', 'Allow'], ['block', 'Block']],
          async (v) => renderPermissions(await send('setSitePermission', site.origin, type, v)),
          (PERMS[type] ?? type) + ' for ' + site.origin), reset);
      box.append(row);
    }
    return box;
  }));
}

function renderLearned(list) {
  document.getElementById('learned-box').hidden = !list.length;
  document.getElementById('learned-count').textContent = list.length;
  document.getElementById('learned').replaceChildren(...list.map((site) => {
    const row = document.createElement('div');
    row.className = 'site';
    const name = document.createElement('span');
    name.textContent = site;
    const unblock = document.createElement('button');
    unblock.type = 'button';
    unblock.textContent = 'Unblock';
    unblock.setAttribute('aria-label', 'Unblock ' + site);
    unblock.addEventListener('click', async () =>
        renderLearned(await send('unlearnTracker', site)));
    row.append(name, unblock);
    return row;
  }));
}
document.getElementById('forget-learned').addEventListener('click', async () =>
    renderLearned(await send('unlearnTracker', '')));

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
  radioGroup('new_tab_page', s.new_tab_page);
  radioGroup('website_appearance', s.website_appearance);
  const custom = document.getElementById('custom');
  const showCustom = (v) => custom.hidden = v !== 'custom';
  radioGroup('performance_profile', s.performance_profile, false, showCustom);
  showCustom(s.performance_profile);
  radioGroup('freeze_after_minutes', s.freeze_after_minutes, true);
  radioGroup('suspend_after_minutes', s.suspend_after_minutes, true);

  renderTrackerSites(s.tracker_allowed_sites);
  renderLearned(s.learned_trackers);
  send('sitePermissions').then(renderPermissions);
  setupDns(s);
  setupPrivacyLevel(s);
  radioGroup('history_days', s.history_days, true);
  for (const key of ['https_only', 'block_third_party_cookies', 'block_trackers',
                   'block_ads', 'warn_dangerous_sites', 'clear_history_on_exit',
                   'clear_cookies_on_exit', 'clear_cache_on_exit',
                   'clear_downloads_on_exit',
                   'reduce_fingerprinting', 'randomize_fingerprints',
                   'learn_trackers', 'search_suggestions']) {
    const box = document.getElementById(key);
    box.checked = s[key];
    box.addEventListener('change', () =>
        send('set', key, box.checked).then(refreshPrivacyLevel));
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
document.getElementById('open-newtab')
    .addEventListener('click', () => send('openPage', 'newtab'));
document.getElementById('open-site-data')
    .addEventListener('click', () => send('openPage', 'site-data'));
document.getElementById('open-security')
    .addEventListener('click', () => send('openPage', 'security'));
document.getElementById('open-gpu')
    .addEventListener('click', () => send('openPage', 'gpu'));


// Sidebar: one group of settings at a time (velocity://settings/#privacy),
// or every match while searching.
const PAGES = {general: 'General', appearance: 'Appearance',
               performance: 'Performance', privacy: 'Privacy & security',
               about: 'About VELOCITY'};
const sections = [...document.querySelectorAll('main > section[data-page]')];
const links = [...document.querySelectorAll('#sidebar a[data-page]')];
function currentPage() {
  const p = location.hash.slice(1);
  return p in PAGES ? p : 'general';
}
function showPage() {
  const query = document.getElementById('find').value.trim().toLowerCase();
  const page = currentPage();
  let shown = 0;
  for (const s of sections) {
    const match = query ? s.textContent.toLowerCase().includes(query)
                        : s.dataset.page === page;
    s.hidden = !match;
    if (match) shown++;
  }
  for (const a of links) {
    if (!query && a.dataset.page === page) a.setAttribute('aria-current', 'page');
    else a.removeAttribute('aria-current');
  }
  document.getElementById('page-title').textContent =
      query ? 'Search results' : PAGES[page];
  document.getElementById('no-results').hidden = !query || shown > 0;
}
addEventListener('hashchange', () => {
  document.getElementById('find').value = '';
  showPage();
  window.scrollTo(0, 0);
});
document.getElementById('find').addEventListener('input', showPage);
showPage();
// About: from the engine itself (no network).
navigator.userAgentData?.getHighEntropyValues(['fullVersionList', 'platform'])
    .then((v) => {
      const c = v.fullVersionList?.find((b) => b.brand === 'Chromium');
      if (c) document.getElementById('engine-version').textContent = 'Chromium ' + c.version;
      if (v.platform) document.getElementById('platform').textContent = v.platform;
    });
init();
)JS";

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_SETTINGS_RESOURCES_H_
