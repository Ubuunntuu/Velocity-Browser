# VELOCITY threat model

What VELOCITY protects, from whom, where its trust boundaries are, and what
each of VELOCITY's own additions to Chromium is allowed to do. Kept next to
ROADMAP.md; update it whenever an interface, list source or privileged page
is added. Automated checks: `scripts/e2e/run.sh security` and `threats`
(plus the per-feature suites).

## What we protect

- **The user's machine:** no web content runs outside Chromium's sandbox;
  nothing web-supplied runs with browser privileges.
- **The user's accounts and data:** cookies (encrypted on disk with the
  desktop keyring), history, bookmarks, saved site data, permissions;
  private-window data never touches disk.
- **The user's privacy:** what sites can learn about them (trackers,
  fingerprinting, cross-site identifiers).
- **The user's choices:** settings, permissions and "continue anyway"
  decisions can only come from the user, never from a page.

## Who we defend against

| Attacker | Can do | Main defenses |
|---|---|---|
| Malicious web page | Run JS/Wasm, load subresources, open popups, ask for permissions, start downloads | Chromium sandbox + Site Isolation, same-origin policy, permission prompts (deny by default), HTTPS-only, dangerous-site warnings, download holds |
| Compromised renderer (page process after a Blink/V8 bug) | Arbitrary code inside one sandboxed process, send any IPC that process may send | Sandbox (seccomp-bpf, own PID/net namespaces, NoNewPrivs), Site Isolation (one site per process), browser-side validation of every message (below) |
| Network attacker | Read/modify unencrypted traffic, present bad certificates | HTTPS-only by default, certificate validation (never bypassable), Certificate Transparency (mis-issued certificates must be public), DNS-over-HTTPS (Strict mode available), list downloads over HTTPS |
| Compromised filter-list host | Serve a malicious EasyList / uBlock / threat list | Lists are data, never code: see "Filter lists" below |
| Phishing / malware site | Look legitimate, serve malware | Dangerous-site warnings and download holds (public lists, local matching) |
| Malicious or compromised extension (the user installed it, or an update turned bad) | Everything its granted permissions allow: read/change pages it has host access to, see its own storage, use the `//extensions` APIs | Runs nothing until the user approves its access on velocity://extensions (and again if an update asks for more); `.crx` signatures checked; runs in its own sandboxed, site-isolated process; host access only where approved; no file:// access; never on `velocity://` pages, other extensions' pages or in private windows; no camera/mic; loosening switches refused (below) |
| Local user without our privileges | Read files under $HOME | Profile directories are 0700, sensitive files 0600 (checked by the security suite) |

Out of scope: an attacker who already runs code as the user (they can read
the profile and attach to the process), kernel/driver bugs, and physical
access. Encrypted-at-rest data (bookmarks via OSCryptAsync) only helps while
the desktop keyring is locked.

## Hard rules (from CLAUDE.md and spec §4)

- The sandbox, Site Isolation and certificate verification are never
  disabled; `common/security_flags.cc` refuses the switches that would
  (`--no-sandbox`, `--disable-web-security`, `--ignore-certificate-errors*`,
  `--disable-site-isolation-trials`, `--single-process`,
  `--disable-features=IsolateOrigins`, `--disable-gpu-sandbox`,
  `--no-zygote-sandbox`, `--allow-running-insecure-content`,
  `--use-fake-ui-for-media-stream`, `--auto-accept-camera-and-microphone-capture`).
- Permissions are deny-by-default; only a real prompt (or the user in
  Settings) grants them.
- No patches to Chromium: VELOCITY only uses Content API embedder hooks,
  so Chromium's own security fixes apply unchanged on every update.

## Trust boundaries and VELOCITY's own interfaces

### Browser → page process: `velocity.mojom.TrackerFilter`
(`engine/common/tracker_filter.mojom`)

- Implemented in the page process, exposed with
  `ExposeInterfacesToBrowser`; **only the browser can bind it** (pages and
  other processes cannot reach it).
- Direction is browser → renderer only, so it gives a compromised renderer
  nothing to call. What it carries (read-only shared memory with the
  tracker/ad indexes, profile on/off flags, learned tracker domains,
  fingerprint-randomization flag) only ever *restricts* what the page can do.
- A compromised renderer can ignore it (load trackers/ads, skip
  fingerprint noise) — that only affects pages in that process, which the
  attacker already controls. Defense in depth: ad iframes are also blocked
  in the browser (`AdFrameThrottle`), dangerous sites entirely in the browser.

### Internal pages (WebUI, `chrome://…` / `velocity://…`)

Settings, history, bookmarks, downloads, profiles, performance, GPU,
site data, new tab, security center, HTTPS-only warning, dangerous-site
warning.

- Not reachable from web content: web pages can't navigate to, embed or
  open them (checked by the security suite). Each has a strict CSP
  (`script-src 'self'`, no remote connections, `frame-ancestors 'none'`)
  and Trusted Types; page text is set with `textContent` only.
- Every message handler validates its arguments in the browser:
  settings go through `prefs::ValidateSetting` (allow-listed keys and
  values), site permissions through `site_permission_types` (allow-listed
  types and values), URLs are parsed and scheme-checked, list/tracker
  edits are length-checked.
- **"Continue anyway" buttons** (HTTPS-only, dangerous sites) never trust
  the page's own query string alone: the dangerous-site page only bypasses
  the exact URL the browser blocked in that tab; a forged
  `chrome://velocity-dangerous/?url=…` link shows no button and its
  `proceed` message is ignored (checked by the threats suite).

### Page world injections (main world, before page scripts)

- **Fingerprint shim** (`renderer/fingerprint_shim_js.h`) and **scriptlets**
  (`renderer/scriptlets_js.h`) are VELOCITY's own code; they receive only
  data (a seed; scriptlet names and string arguments as JSON) and never
  evaluate list- or page-supplied strings as code.
- The page can see and tamper with them (same world) — that can only undo
  protection on that page, not gain anything.

### Element hiding (user stylesheet)

- Selectors from filter lists are inserted as a *user-origin* stylesheet
  (pages can't read or remove it). Each selector is its own rule, and
  selectors containing `{`, `}`, `/*`, line breaks or starting with `@` are
  refused, so a list can't inject other CSS (e.g. `body{display:none}`).

### Test automation hook

- `--velocity-test-automation-port` (DevTools for the e2e suites) exists
  only in developer builds: it's compiled out of official/release builds
  (`VELOCITY_TEST_AUTOMATION`).

### Extensions (stages 1–3: unpacked and signed extensions, approval, browser APIs)

Design and file map: `docs/EXTENSIONS.md`. New attack surface and how it's
bounded:

- **Extension code** runs in its own renderer process per extension
  (process-per-site for `chrome-extension://` origins), under the same
  sandbox and Site Isolation as web pages. A process only gets extension
  APIs if the browser's ProcessMap says it hosts that extension
  (`SiteInstanceGotProcessAndSite`; sandboxed extension pages and guests
  are excluded), and every API call is checked against that map browser-side
  by `//extensions`.
- **Content scripts** run in isolated worlds (ids above content's own; our
  page-world agents use world 0), so page scripts can't see their
  variables or their `chrome.*` APIs. They inject only where the extension
  has host access.
- **Internal pages:** `velocity://` URLs are never scriptable
  (`VelocityExtensionsClient::IsScriptableURL`, plus the scheme isn't one
  extension match patterns accept); no extension gets `chrome://` access
  or the scripting allowlist. Switches that would loosen this are refused:
  `--extensions-on-chrome-urls`, `--extensions-on-extension-urls`,
  `--allowlisted-extension-id`, `--disable-extensions-file-access-check`.
- **Pages reaching extensions:** a web page can load an extension's file
  only if the extension lists it in `web_accessible_resources` (enforced in
  the browser's `chrome-extension://` loader and the renderer).
- **Private profiles:** extensions are disabled for them and the two are
  never treated as the same context, so no event, content script or
  storage crosses into a private window.
- **Devices and the computer:** camera/microphone requests from extension
  pages are refused; native messaging (extensions talking to programs on
  the computer) is refused.
- **Chrome Web Store:** `chromewebstore.google.com` pages get the store's
  private API from `//extensions`; every `webstorePrivate.*` function is
  replaced with one that answers "not supported", so the store can't start
  installs (stage 4 decides how store installs work). The list must be
  re-checked against `webstore_private_api.h` on Chromium updates.
- **Adding:** only on velocity://extensions (a folder picker or a `.crx`
  file picker; the page is a `velocity://` page, so no extension can script
  it or click its buttons) or, in developer builds,
  `--velocity-test-load-extension` / `--velocity-test-pick-file`, which
  (like the automation port) only work for throwaway test profiles and
  aren't compiled into release builds. There is no `--load-extension`.
- **Deny-by-default:** an added extension runs nothing (no worker, no
  content scripts, no pages) until the user approves it on
  velocity://extensions, after reading its access in plain language. The
  approval (API permissions + site patterns) is stored per extension; any
  later version, reload or startup that asks for more than was approved is
  turned off again until the user approves the new access (also for
  unpacked folders edited on disk). `chrome.permissions.request()` is
  always answered "no" until an in-page prompt exists: every permission
  produces a message, so `//extensions` can't skip the prompt, and the
  prompt VELOCITY supplies declines.
- **Signed packages:** `.crx` files must be valid CRX3 with a signature
  matching their contents (`//components/crx_file`, checked before
  anything else, then again by `CrxInstaller`); they're unzipped in a
  sandboxed utility process (unzip service). The extension id is derived
  from the signing key, so nobody else can ship an "update" to it. Refusals
  are logged with the reason. Not checked: who signed it (any key is
  accepted; there's no store or developer identity), and installed files
  aren't re-verified later (no Web Store content hashes).
- **Local files:** no extension gets `file://` access (Chromium gives it
  to unpacked extensions by default; VELOCITY turns it off and has no
  switch to turn it on).
- **Browser APIs (stage 3):** `tabs`, `windows`, `action`,
  `contextMenus`, `notifications` are VELOCITY's own code under
  `engine/extensions/` (schemas copied from Chrome, functions written
  against `VelocityWindow`). What they could leak or do, and the limits:
  - *Tab addresses and titles* only with the `tabs` permission or access
    to that site (otherwise stripped from tab objects and events, and
    `tabs.query` can't filter on them), as in Chrome. Private windows and
    their tabs are never visible: they don't exist for any extension API.
  - *Opening things:* `tabs.create` / `tabs.update` / `windows.create` /
    opener tabs from extension pages accept only http(s), `about:blank` and
    the extension's own pages: no `velocity://`, `chrome://`, `file://`,
    `javascript:`, `data:` or other extensions' pages. `windows.create`
    can't open a private window. `action.setPopup` takes only the
    extension's own pages.
  - *activeTab:* clicking an extension's icon or one of its menu items
    grants it the current page until that tab navigates (Chromium's
    `ActiveTabPermissionGranter`); `velocity://` pages stay unscriptable
    even then.
  - *Right-click menu:* extension items appear only on http(s) pages in
    regular windows; titles are shown as plain text (no markup), capped,
    1000 items per extension. Clicking one tells only that extension.
  - *Notifications:* shown through the same desktop service as sites',
    text escaped (KDE renders some HTML) and capped, the extension's name
    always on the last line (an extension can't pose as another app or a
    site); icons only from the extension's own files or `data:` URLs (no
    network fetch), at most 1 MB, decoded in a sandboxed utility process;
    at most 100 at once per extension.
  - *Toolbar:* an extension shows an icon only once it's on and the user
    pinned it (nothing an extension can do pins itself); its popup is its
    own page in its own (extension) process, at most 800×600, anchored to
    VELOCITY's own button. Its `action` right-click items sit below its
    name, apart from VELOCITY's own entries (Turn off, Remove…), and are
    escaped (no keyboard-shortcut markers). Remove… from the icon menu
    asks first and is logged like removal on velocity://extensions.
  - *Messaging into tabs* (`tabs.sendMessage` / `connect`) reaches only
    content scripts of that extension (Chromium's messaging checks).
  - *Chrome Web Store installs and updates (stage 4):* only on the user's
    click ("Add to VELOCITY" is browser UI the store page can't reach; no
    `webstorePrivate`) or a pasted link. The update server's XML answer is
    parsed in the sandboxed data decoder; packages only from Google's
    hosts over https (final URL checked), ≤256 MB, sha256 as announced,
    CRX3 with the developer's signature *and* the Web Store's publisher
    signature, id exactly the one asked for, then the sandboxed unpacker.
    Requests carry no cookies (id, version and Chromium version only).
    Installed off; updates asking for more access turned off until
    re-approved. Only extensions VELOCITY itself added from the store are
    updated from it (not any extension whose manifest names Google's
    update URL). The local stand-in store for tests is honoured only in
    developer builds, for throwaway test profiles and loopback addresses.
  - *Firefox add-ons (stage 5):* same triggers (a click on an add-on's
    card on velocity://store; the toolbar button and pasted AMO links only
    open that card). AMO's JSON (search, details) is parsed off the UI
    thread with Chromium's memory-safe JSON reader, ≤1 MB; the store page
    shows it with `textContent` only and links only to https
    addons.mozilla.org pages. Packages only from Mozilla's hosts over
    https (final URL checked), ≤256 MB, sha256 exactly as AMO's API
    publishes (none → refused), unzipped in the sandboxed utility
    process, manifest's own Firefox id must match. **Weaker than the
    Chrome Web Store path:** Mozilla's signature inside the `.xpi` isn't
    verified, so the guarantee is "what addons.mozilla.org serves for that
    add-on" (AMO's TLS + API), not an independent signature. The id is
    derived from the Firefox id (a key VELOCITY computes; no developer
    key), so an update is accepted for the same Firefox id from AMO only.
    Conversion never widens access: the `browser.*` shim content script is
    added only on hosts the add-on already has, and MV2 `scripting` (for
    `tabs.executeScript`) is listed before approval like any permission.
    Code strings in `tabs.executeScript` are refused. Add-ons needing
    Firefox containers, MV3 background pages or Chromium-invalid
    translations are refused before (or instead of) installing; MV2 is
    allowed with a note (Chromium 159's `//extensions` still runs it).
  - *`storage.sync` (stage 5)* is stored on this computer only (no account
    sync exists), with Chrome's sync quotas.
  - *`webNavigation` (stage 5)* reports every page address in regular
    windows to extensions holding the permission (as in Chrome); its
    approval text says so. Private windows never report.
- **Audit:** installs (folder / signed package), refusals, approvals (with
  the access approved), turn-offs, removals and "asks for more access"
  are in the security log (velocity://security), name + short detail only.
- **Removal** deletes what the extension stored (`chrome.storage` and its
  origin's web storage).
- **Not yet:** per-site access controls ("only on click"), an "allow in
  private windows" switch, extension keyboard shortcuts.

### Data from the network service and pages that the browser acts on

- **Learned trackers** (`TrackerLearnerTabHelper`): cookie-access reports
  could be forged by a compromised renderer to get a domain "learned" in
  that profile. Impact: that third party is blocked on other sites until the
  user unblocks it in Settings (no data exposure). Accepted.
- **Notifications:** page-supplied title/body are markup-escaped and
  labelled with the site's host before going to the desktop.
- **Downloads:** file names are sanitized by Chromium; executable types and
  files from listed malware/scam addresses wait for an explicit Keep.

## Filter and threat lists (supply chain)

Sources: EasyList/EasyPrivacy (easylist.to), uBlock Origin's lists
(ublockorigin.github.io), malware-filter phishing and URLhaus lists
(malware-filter.gitlab.io). Downloaded over HTTPS, without cookies or any
browsing data; pages are matched locally.

A compromised list can at worst:
- block or hide content / show warnings on sites it shouldn't (denial of
  service, false positives) — the shield and Settings switches turn each
  protection off per site or globally;
- not block what it should.

It can **not** run code or load anything new: `$redirect` rules only
choose among VELOCITY's built-in stand-ins (fixed at build time; unknown
names are dropped), procedural filters are data for VELOCITY's own matcher
(regexes are matched, never evaluated as code; `:style()` values that load
resources are refused), `trusted-*` scriptlets (arbitrary JS in lists) are
never run, only VELOCITY's own data-only scriptlets; CSS is sanitized (above);
threat rules must be anchored (`||host` / `|https://`) so a stray word can't
flag every site. Size limits (5 MB), minimum rule counts (a broken download
is rejected and the previous copy kept) and format checks apply to every
list.

### Certificate Transparency log list
Downloaded daily from www.gstatic.com without cookies. Only used if its
RSA-SHA256 signature checks out against Google's key pinned in VELOCITY
and it's newer than the list in use, so a network attacker or compromised
mirror can't add, remove or roll back logs; the worst they can do is
block the download (then the previous list stays, and enforcement pauses
after 10 weeks, as in Chrome). Google learns the IP address once a day,
as with Chrome's own component updates.

## Known gaps (tracked in ROADMAP.md)

- No Google Safe Browsing (needs an API key and sends URL hashes to Google);
  public lists cover less and lag new phishing pages by hours.
- URLhaus is used at host level only (the URL-level list is too large).
- Extensions: any `.crx` signing key is accepted (there's no store or
  publisher identity yet, stage 4), and installed files aren't re-checked
  later. Optional permissions can't be granted (no in-page prompt). Most
  Chrome-layer APIs (tabs, windows, toolbar button) don't exist yet.
- Certificate errors are always refused; they're logged (host and error
  name only) in the security center along with the other events.
- Certificate Transparency: the log list is refreshed daily from Google;
  if that stops working, enforcement pauses (as in Chrome) once the list
  in use is over 10 weeks old.
