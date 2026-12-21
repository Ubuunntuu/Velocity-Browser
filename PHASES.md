# VELOCITY: phase checklist

Every phase from the spec (`prompt.md` §11), with what's done and what each
piece does. The detailed engineering record is `ROADMAP.md`; this file is
the readable overview. Status as of 2026-12-15 (your hands-on results included).

**Legend**
- ✅ Done: built and verified (by you by hand, or by the automated tests
  where there's nothing to see)
- 🟡 Built and passing the automated tests; waiting for you to try it by hand
- ⬜ Not done yet

| Phase | What it's about | Status |
|---|---|---|
| 0 | Architecture & feasibility | ✅ Complete |
| 1 | Chromium foundation | ✅ Complete |
| 2 | Browser functionality | ✅ Complete: built, tested and confirmed by hand |
| 3 | Performance | ✅ Complete: built, tested and confirmed by hand |
| 4 | Privacy | ✅ Complete: built, tested and confirmed by hand |
| 5 | Security | 🟡 Mostly built (extensions stages 1–3 done; store built, waiting for your check) |
| 5.5 | Right-click menus | ⬜ Not started (a basic page menu exists since extensions stage 3) |
| 6 | Gaming | ⬜ Not started |
| 7 | Polish | ⬜ Not started |
| 8 | Release preparation | ⬜ Not started |

---

## Phase 0: Architecture & feasibility ✅

| Spec item | Status | What it does |
|---|---|---|
| Inspect the environment | ✅ | Checked compilers, Rust, GN/Ninja, Qt, disk, RAM, GPU (RTX 3070) and display (KDE Wayland). See `ARCHITECTURE.md` §1 |
| Evaluate Content API embedding | ✅ | Decided to embed Chromium's Content API, with a Chromium Views window (Qt can't host Chromium pages on Wayland without copying every frame) |
| Estimate build complexity | ✅ | Measured disk and time cost before fetching Chromium |
| Architecture & roadmap | ✅ | `ARCHITECTURE.md`, `ROADMAP.md`, `CLAUDE.md` |

## Phase 1: Chromium foundation ✅

| Spec item | Status | What it does |
|---|---|---|
| Obtain & configure Chromium | ✅ | `scripts/bootstrap_chromium.sh` fetches the pinned stable Chromium 159 and sets up the build |
| Configure GN / build targets | ✅ | `//velocity:velocity` (the browser) and `//velocity:velocity_unittests` build |
| Content API embedder | ✅ | VELOCITY's own startup, browser and page process code; **no patches to Chromium**, so Chromium security fixes apply as-is |
| Browser process init | ✅ | Starts the browser, GPU, network and sandboxed page processes |
| ContentBrowserClient | ✅ | Where VELOCITY hooks into Chromium: permissions, downloads, certificate errors, request filtering |
| Browser window | ✅ | Dark window with back/forward/reload, address bar, tabs and toolbar |
| WebContents & navigation | ✅ | Pages load and navigate; the address bar fixes typed URLs and prefers https |
| Render real websites | ✅ | Confirmed by you on Wikipedia and more |
| Security guard | ✅ | Refuses to start with switches that weaken security (`--no-sandbox`, `--ignore-certificate-errors`, …) |
| Automatic display backend | ✅ | Uses native Wayland, except KDE + NVIDIA, where X11 avoids a compositor bug (frames stuck at ~58 fps on your 240 Hz screen) |

## Phase 2: Browser functionality ✅

| Spec item | Status | What it does |
|---|---|---|
| Tabs | ✅ | Tab strip, open/close/switch, middle-click, drag to reorder, drag out into a new window, animations, loading spinner. Pages can't steal browser shortcuts. A popup blocker stops `window.open()` without a click |
| Bookmarks | ✅ | Star / Ctrl+D, bookmarks bar (Ctrl+Shift+B), manager at velocity://bookmarks. Encrypted on disk with your desktop keyring |
| History | ✅ | velocity://history (Ctrl+H): search, delete, clear all |
| Visited links | ✅ | Links you've visited turn purple, but only on the site you visited them from, so other sites can't read your history |
| Address-bar suggestions | ✅ | As you type: search/go row, then matching history and bookmarks; completes sites you use ("gith" → github.com). Arrow keys + Enter, Esc. Private windows don't suggest history |
| Search suggestions | ✅ | Your search engine's suggestions in the same list as you type a search (never filled into the box). On/off in Settings › General; off under Strict and Maximum, never in private windows |
| Site compatibility | ✅ | Sites see VELOCITY as a normal Chromium browser (client-hint headers, `window.chrome`). Google sign-in works (confirmed by you) |
| Tab icons | ✅ | Each tab shows the site's icon, fetched by the page's own sandboxed process, kept in memory only |
| Downloads | ✅ | Saved to ~/Downloads with safe names, never overwrites; downloads bubble + velocity://downloads (Ctrl+J). Programs and scripts wait for **Keep** and are never auto-opened. The list survives restarts |
| Download safety extras | ✅ | A page can start one download by itself; more need a click or your OK ("download multiple files?"). No blank tab left behind by download links. Quitting discards files still waiting for Keep/Discard |
| Profiles | ✅ | Named profiles with separate cookies, history and settings (velocity://profiles). Private windows (Ctrl+Shift+N) never touch the disk |
| Settings | ✅ | velocity://settings with sidebar sections and search. Only allow-listed values can be saved |
| Workspaces | ✅ | Named, colored groups of tabs per window (Ctrl+Alt+←/→, Ctrl+Alt+N) |
| Split screen | ✅ | Two tabs side by side (Ctrl+\ or drop one tab onto another), draggable divider |
| Session recovery | ✅ | Tabs, back/forward history, window size, splits and recently closed tabs come back after a restart or a crash. Ctrl+Shift+T reopens closed tabs |
| New tab page | ✅ | Clock, search, shortcut tiles, custom backgrounds (colors, gradients, your own image). Makes no network requests |
| Crashed-tab page | ✅ | "This page crashed" + Reload instead of a frozen picture |

## Phase 3: Performance ✅

| Spec item | Status | What it does |
|---|---|---|
| Resource monitoring | ✅ | velocity://performance (Shift+Esc): memory and CPU per tab and per process, suspend buttons |
| Background tab management | ✅ | Hidden tabs are **frozen** (no scripts, instant resume) and later **suspended** (memory freed, reloads on click). Never touches tabs that are visible, playing audio, using camera/mic or loading. Measured with 8 heavy background tabs: suspending cuts memory 795 → 219 MB (−72%); freezing saves 35–60 MB (`PERFORMANCE.md`) |
| Fix: "Suspend background tabs" | ✅ | Crashed the browser (found by the benchmark) and could suspend the performance page itself. Fixed; the benchmark now passes |
| Adaptive performance profiles | ✅ | Automatic, Balanced, Maximum performance, Gaming, Battery saver, Custom. Switches to battery saver on battery; tightens when memory runs low. No profile touches security |
| GPU diagnostics | ✅ | velocity://gpu: your GPU, driver, what's hardware-accelerated, video codecs, problems in plain language |
| Benchmarking | ✅ | `scripts/bench.sh`, release vs developer builds, JetStream and Speedometer against stock Chromium (`PERFORMANCE.md`). Release build: first paint 274 ms, 84 MB |
| Startup tracing | ✅ | `--trace-startup` writes a trace you can open in Perfetto (how-to in `PERFORMANCE.md`) |
| Startup optimization | ✅ | Profiled: release start is ~560 ms, almost all of it Chromium's GPU process and first frame; VELOCITY's own work isn't on the critical path. Fixed: the first page waited on the desktop keyring (now fetched in parallel at start) |

## Phase 4: Privacy ✅

| Spec item | Status | What it does |
|---|---|---|
| Tracker blocking | ✅ | EasyPrivacy list (~48k trackers) blocks third-party trackers inside the page process (no slowdown). The shield button turns it off per site |
| Learned tracker blocking | ✅ | A third party that sets ID-like cookies on 3 different sites gets blocked from then on. Settings lists them, with Unblock |
| Ad blocking | ✅ | EasyList + uBlock Origin's lists (~58k rules) with Chromium's own filter engine; ad iframes collapsed |
| Element hiding & scriptlets | ✅ | Hides leftover ad boxes (26k rules, pages can't see or undo it); runs VELOCITY's own versions of uBlock Origin's anti-ad scripts. List-supplied code (`trusted-*`) is never run |
| Spotify ad mute | ✅ | Mutes the Spotify web player during audio ads |
| Ad stand-ins (`$redirect`) | ✅ | Blocked ad scripts and pixels are swapped for harmless fakes, so sites that wait for their ad code don't break or detect the blocker. The ad server is never contacted |
| Procedural ad hiding | ✅ | Hides ads that are only recognizable by their text, e.g. posts labelled "Sponsored" (`:has-text`, `:upward`, `:remove`, …) |
| Cookie management | ✅ | Third-party cookies blocked by default; velocity://site-data lists and removes each site's data. Cookies are saved **encrypted** (keyring) so you stay logged in |
| Automatic data cleanup | ✅ | Clear history, cookies, cache or downloads when VELOCITY closes (finished at the next start after a crash); keep history 1 day to 90 days |
| Privacy levels | ✅ | Standard / Strict / Maximum / Custom, each stating what it changes and what may break. No "total anonymity" claims |
| DNS-over-HTTPS | ✅ | Encrypted DNS: On (falls back for local names and Wi-Fi login pages), Strict, Off. Choice of Quad9, Cloudflare, Mullvad, Google |
| HTTPS-only mode | ✅ | Upgrades http to https; warns before an insecure site (localhost and home-network names exempt). A site whose https port never answers now shows the warning after 3 s instead of hanging (automated test) |
| Fingerprinting defenses | ✅ | Per-site random noise on canvas, WebGL and audio readouts; generic GPU name; WebRTC can't reveal your other IPs (e.g. behind a VPN); client hints like stock Chrome without your kernel version. Fonts and screen size aren't covered yet |
| Private profiles | ✅ | Private windows: in memory only; a leak test found nothing on disk |
| Permission management | ✅ | Real prompts for camera, mic, location, clipboard, sensors, MIDI and notifications (everything else denied). Per-site settings; recording dot on the tab |
| Web notifications | ✅ | Allowed sites' notifications show in KDE, labelled with the site. Now with the site's icon |

## Phase 5: Security 🟡 (mostly built)

| Spec item | Status | What it does |
|---|---|---|
| Security center | ✅ | velocity://security: is each protection on (sandbox, site isolation, certificates, HTTPS-only, dangerous sites, DNS, cookies, trackers, ads, fingerprinting, Certificate Transparency), plus 30 days of what was blocked. Hosts only, never full URLs |
| Phishing protection | ✅ | Full-page red warning before known phishing, malware and scam sites (~46k rules, refreshed every 12 h, checked locally, nothing sent anywhere). You saw it block the gravatar test address |
| Download protection | ✅ | Programs/scripts wait for Keep (confirmed by you in Phase 2); downloads from listed malware addresses are held as dangerous (automated test) |
| Certificate errors | ✅ | Invalid certificates are always refused, with no way around them; logged in the security center (your test showed `-200`/`-202` refusals) |
| Certificate Transparency | 🟡 | Certificates must be publicly logged, like in Chrome, so a mis-issued certificate can't be used in secret |
| CT list updates | 🟡 | The list of logs is updated daily from Google's **signed** list (the same one Chrome uses); signature checked against a key built into VELOCITY; never rolled back |
| Security tests | ✅ | `scripts/e2e/run.sh security`: sandbox, site isolation, no file:// or chrome:// access from pages, no privileged APIs, certificate refusal, private profile files, refused switches |
| Threat model documentation | ✅ | `THREAT_MODEL.md`: who we defend against, trust boundaries, every VELOCITY interface audited, filter-list supply chain |
| Extension support (foundation) | ✅ | Extensions you load from a folder run: their scripts on web pages, their background worker, their storage and messaging. Never on VELOCITY's own pages or in private windows. Managed on velocity://extensions since stage 2 |
| Extension auditing | ✅ | velocity://extensions: see what each extension can read and change, in plain words, before it runs. New extensions stay off until you approve them, and an update that wants more is turned off until you approve again. Add one from a folder or a signed .crx file (tampered files are refused). Every install, approval, removal and refusal is in the security center. Try it: steps in ROADMAP.md, Phase 5 |
| Extension features (toolbar, tabs, right-click, notifications) | ✅ | A puzzle-piece button lists your extensions with on/off. Each extension can have its own toolbar icon with a badge and a popup, see and open tabs and windows, add items to a new right-click menu on pages, and show desktop notifications that name it. It can read the current page only after you click it (or ask for that site up front). Still never on VELOCITY's own pages or in private windows. Try it: steps in ROADMAP.md, Phase 5 |
| Extension store (Chrome Web Store) | 🟡 | velocity://store (from "Get extensions" in the puzzle menu): search opens the Chrome Web Store; on an extension's store page, **Add to VELOCITY** in the toolbar adds it, or paste its store link. Only packages signed by the Chrome Web Store and its developer, downloaded from Google without your cookies, are accepted; they stay off until you approve them. Extensions from the store update themselves; one that wants more access is turned off until you approve again. Everything is in the security center. Try it: steps in ROADMAP.md, Phase 5 |

## Phase 5.5: Right-click menus ⬜

Added on request (2026-12-20); not in the spec's phase list. Every place you
can right-click should have a useful menu, like Chrome's. A basic page menu
already exists (added for extensions in stage 3); this phase completes it
and adds the rest.

| Item | Status | What it would do |
|---|---|---|
| Page menu | ⬜ (basic one exists) | Back, Forward, Reload (exist), plus Save page as…, Print…, View page source, Inspect |
| Link menu | ⬜ (basic one exists) | Open link in new tab (exists), Open in new window, Open in private window, Copy link address (exists), Save link as… |
| Image & video menu | ⬜ (basic one exists) | Open/copy image address (exist), Copy image, Save image as…; for videos: Loop, Show controls, Picture-in-picture, Save video as… |
| Selected text & text boxes | ⬜ (basic one exists) | Copy/Cut/Paste/Select all (exist), Undo/Redo, Search your search engine for "…", spelling suggestions and Add to dictionary |
| Tab menu | ⬜ | New tab to the right, Reload, Duplicate, Pin, Mute site, Move to new window, Close, Close other tabs, Close tabs to the right, Reopen closed tab |
| Tab strip (empty space) | ⬜ | New tab, Reopen closed tab |
| Address bar menu | ⬜ | Undo, Cut, Copy, Paste, Paste and go, Select all, Copy link without trackers |
| Bookmarks menu | ⬜ | Open in new tab / new window / private window, Edit, Delete, Add bookmark, Add folder, Show bookmarks bar |
| Back / Forward buttons | ⬜ | Right-click (or hold) shows the tab's history to jump back several pages |
| Extension icons | ✅ | Pin/Unpin, Turn off, Manage, Remove… (built with extension pinning; confirmed by you) |
| Keyboard & accessibility | ⬜ | Menu key and Shift+F10 open the menu; screen readers can use every menu |

Rules: no extension items on VELOCITY's own pages or in private windows;
"Open in private window" never carries the page's cookies; "Save … as"
goes through the existing download safety checks.

## Phase 6: Gaming ⬜

| Spec item | Status | What it would do |
|---|---|---|
| Gaming mode | ⬜ | One switch that frees resources for a game (a "Gaming" performance profile already exists in Phase 3) |
| Game detection | ⬜ | Notice when a game (browser or native) is running |
| Resource management | ⬜ | Throttle background tabs and the browser while gaming |
| Gaming workspaces | ⬜ | Workspaces set up for gaming sites and tools |
| Performance overlay | ⬜ | FPS / frame-time / CPU / GPU overlay |

## Phase 7: Polish ⬜

| Spec item | Status | What it would do |
|---|---|---|
| UI refinement | ⬜ | Vertical tabs and further UI work (a first dark UI pass is done) |
| Accessibility | ⬜ | Screen reader, keyboard-only use, contrast |
| Performance tuning | ⬜ | |
| Error handling | ⬜ | |
| Stability testing | ⬜ | |

## Phase 8: Release preparation ⬜

| Spec item | Status | What it would do |
|---|---|---|
| Security audit | ⬜ | Independent review of everything above |
| Chromium update workflow | ⬜ | Moving to new Chromium versions safely |
| Linux packaging | ⬜ | Installable packages |
| Windows 10/11 | ⬜ | Planned. New code is kept portable; Linux-only parts (keyring, /proc, KDE notifications) are isolated |
| Documentation | ⬜ | User-facing docs |
| Automated testing | ⬜ | Running the 10 e2e suites and unit tests automatically (they exist; there's no CI yet) |
| Release builds | ⬜ | Official signed builds (a release build script already exists) |

---

## Are phases 0–4 complete?

**Every spec item in phases 0–4 is built and passes the automated tests**
(2026-12-15: all 10 end-to-end suites, 104 checks, plus the shutdown check
and all unit tests). What keeps them from being fully ✅:

1. **Your hands-on test.** The project rule is that nothing is ✅ until it's
   been tried for real, and the automated tests can't drive the toolbar or
   look at KDE. The list is below.
2. **Things that can't be done under the project's own rules**, written down
   as known limits instead of open boxes:
   - Font and screen-size fingerprint noise: needs changes inside Blink, and
     VELOCITY never patches Chromium.
   - Background push messages (Push API): needs a push service (Google's FCM
     or a self-hosted one).
   - Learning trackers that use no cookies (pure fingerprinting, IP-based):
     no reliable signal to learn from.
3. **Optional extras beyond the spec** (not needed for "complete"):
   bookmark folders on the bar, drag-reorder and undo; a per-page blocked
   counter on the shield; a built-in starter tracker list for the first
   seconds of a brand-new profile (needs a decision: the list's license is
   GPL/CC-BY-SA); more ad stand-ins (audio/video, Google IMA); three rare
   uBlock Origin filter types (`:others`, `:matches-prop`, `:shadow`);
   encrypted-only bookmarks (a Phase 5 decision); vertical tabs (Phase 7).
4. **Real-hardware checks** only you can do: a video call (Meet/Discord)
   with the WebRTC protection on, location through KDE's location service,
   a `.lan` device with encrypted DNS, screen sharing.

## Waiting for your hands-on test (🟡)

Confirmed by you on 2026-12-15: address-bar suggestions, tab icons and the
saved download list, notification icons, "Suspend background tabs", the
display backend, the security center, ad stand-ins and "Sponsored" hiding,
the new tab page, learned trackers, fingerprint randomization, and Google
sign-in.

Phases 2, 3 and 4 confirmed complete by you on 2026-12-15 (visited links,
search suggestions, download prompt, crashed-tab page, startup keyring fix,
privacy levels and clean-up on close included).

Still to try (Phase 5): Certificate Transparency and its daily list
updates. Open velocity://security: "Certificate Transparency" should say
enforced, with a log list dated within the last day. (A refused,
unlogged certificate can't be shown by hand: no public test site with one
exists any more.)
