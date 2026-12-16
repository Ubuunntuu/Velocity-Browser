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
- No extension system yet, so no extension permission auditing.
- Certificate errors are always refused; they're logged (host and error
  name only) in the security center along with the other events.
- Certificate Transparency: the log list is refreshed daily from Google;
  if that stops working, enforcement pauses (as in Chrome) once the list
  in use is over 10 weeks old.
