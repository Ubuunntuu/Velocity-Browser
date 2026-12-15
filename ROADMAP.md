# VELOCITY Roadmap

Legend: ✅ done & verified · 🟡 written, not yet compiled · ⬜ not started

## Phase 0 — Architecture & feasibility ✅
- ✅ Environment inspected (see ARCHITECTURE.md §1)
- ✅ Build cost estimated (§2), UI-toolkit risk analysed (§4)
- ✅ Docs created

## Phase 1 — Chromium foundation (in progress)
- ✅ `scripts/bootstrap_chromium.sh` — fetch, pin stable, deps, gn gen
- ✅ Chromium 159.0.8154.58 fetched (49 GB incl. deps); `gn gen` + `gn check //velocity/*` pass
- ✅ First full build: `velocity` + `velocity_unittests` compile (Chromium 159 API fixes applied)
- ✅ `//velocity` GN target, ContentMainDelegate, ContentClient
- ✅ ContentBrowserClient, BrowserMainParts, BrowserContext (permissions deny-by-default)
- ✅ Views window: back/forward/reload/omnibox + WebContents (BoxLayout; page renders)
- ✅ Own `VelocityViewsDelegate` + LayoutProvider and `velocity.pak` (no test-only deps)
- ✅ Security guard refusing `--no-sandbox` etc. + unit tests
- ✅ Omnibox URL fixup + unit tests (HTTPS-first, no file:/javascript:)
- ✅ Compiled · ✅ 9/9 unit tests pass · ✅ multi-process launch (zygote, GPU, network service, renderers)
- ✅ Renderers verified sandboxed: seccomp-BPF + own PID namespace + isolated net namespace
- ✅ `--no-sandbox` refused at startup (exit 1)
- ✅ Visual confirmation that real sites render (Wikipedia, user-confirmed 2026-12-13)
- ⬜ **Display backend picked automatically** (2026-12-14, not yet user-confirmed): an embedder gets Chromium's default (X11) regardless of session; VELOCITY now picks native Wayland on Wayland desktops, **except KDE + NVIDIA's driver**, where it uses X11/XWayland (`common/display_platform.cc`, unit-tested; `--ozone-platform=` overrides)
  - Why the exception: on this machine (KWin 6.8.3, NVIDIA 620.70, 240 Hz DP-1 with VRR Automatic) KWin answered 372/373 Wayland frame-presentation requests "discarded", 0 "presented" (virtual KWin session: 235 presented). Effects, identical in stock Chrome 159: stuck at ~58 fps on the 240 Hz screen (X11: ~237 fps) and frame-timing callbacks never complete (Event Timing entries: 0 on Wayland vs 13–15 on X11), which trips a Blink DCHECK in developer builds on any page that repaints on hover (the History freeze). Matches KDE bugs 482742/488982/478938
  - Verified on the real desktop with no flags: hover test no crash, rAF ~237 fps
  - Display server lost (KWin killed mid-run): session saved, exits in ~1 s instead of lingering (Ozone shutdown callback, same path as SIGTERM)
  - Wayland connection closed after the main loop (clipboard and screen first): fixes a developer-build dangling-pointer crash at every exit on Wayland
  - Test sessions run without the real DISPLAY and with their own KWin config dir: test windows can't reach the desktop, `~/.config/kwinrc` untouched
  - ⬜ Before this date VELOCITY ran under XWayland by accident; hands-on confirmations so far were all X11, which is still what this machine uses

Known milestone-1 gaps (honest): no downloads (null delegate → downloads rejected);
no cert-error interstitial UI (errors block navigation, never bypassed).

## Phase 2 — Browser functionality (in progress)
- ✅ Tabs: horizontal strip, new/close/switch, middle-click close, user-confirmed 2026-12-13
- ✅ Browser-reserved shortcuts (Ctrl+T/W/Tab/1–9/L/R, F5, F6, Alt+←/→), pages can't override
- ✅ Ctrl/middle-click and target=_blank open tabs next to the opener; window.close() closes its tab
- ✅ Popup blocker: window.open() without a user gesture is refused
- ✅ Tab index logic unit-tested (14/14 tests pass)
- ⬜ Vertical tabs (Phase 7 UI)
- ✅ History: //components/history HistoryService (SQLite, off-UI-thread), per-tab recorder, velocity://history (search, delete, clear all, paging), Ctrl+H — user-confirmed 2026-12-13
  - http(s) only, embedded credentials stripped, strict CSP + Trusted Types on the page, 19/19 tests pass
- ⬜ History: visited-link coloring, omnibox suggestions, favicons
- ✅ Bookmarks: //components/bookmarks BookmarkModel, star + Ctrl+D, bookmarks bar (Ctrl+Shift+B), velocity://bookmarks (search, rename, delete; Ctrl+Shift+O) — user-confirmed 2026-12-13
  - http(s) only (no javascript: bookmarklets); OSCryptAsync key from the desktop keyring (Secret Service) encrypts EncryptedBookmarks2 (v11 verified); 24/24 tests pass
  - ⬜ Chromium default still also writes a plaintext `Bookmarks` copy; encrypted-only is a Phase 5 decision (keyring loss = unreadable bookmarks)
  - ⬜ Folders on the bar, drag-reorder, undo delete
- ✅ Downloads: ~/Downloads with sanitized unique names (never overwrite), background file work, Keep/Discard for executable types (.sh/.desktop/.AppImage/...), never auto-open; downloads bubble from the toolbar + velocity://downloads (Ctrl+J) — user-confirmed 2026-12-13
  - Verified end-to-end in a hidden session (zip saved byte-identical; .sh held as .crdownload until Keep); 25/25 tests pass
  - ⬜ Download list not persisted across restarts · no multiple-automatic-download limiter · blank tab left open after a download-only navigation · undecided dangerous .crdownload left on quit
- ✅ Session recovery: tabs + back/forward history (components/sessions) saved continuously (≤1 write/s, atomic, background) to `<profile>/Session` (0600); restored after restart or crash; only the active tab loads, others on first show; Ctrl+Shift+T reopens closed tabs (25 per window) — user-confirmed 2026-12-13
  - Verified with kill -9 in a hidden session (history restored, background tab not fetched); parser rejects truncated/garbage files; 29/29 tests pass
  - ✅ Session format v3: window size + maximized state, split pairs and divider position, last 25 closed tabs per window (Ctrl+Shift+T after restart); v1/v2 files still load; bad values fall back to defaults — user-confirmed 2026-12-14 (position not saved: Wayland compositors place windows)
  - ✅ Clearing history also forgets closed tabs with pages in the cleared range (unknown timestamps always cleared) and rewrites the session file at once — user-confirmed 2026-12-14
- ✅ Settings: //components/prefs per profile (`<profile>/Preferences`), velocity://settings (gear button): search engine, startup, website appearance (prefers-color-scheme), bookmarks bar, clear browsing data; writes only through a key/value whitelist — user-confirmed 2026-12-13
- ✅ `velocity://` URLs for internal pages (BrowserURLHandler rewrite to WebUI; web pages verified unable to open them); 35/35 tests pass
- ✅ **New tab page** velocity://newtab — e2e-tested 2026-12-14, not yet user-confirmed (Ctrl+T path not reachable from the test hook): clock + date, search box (address-bar rules), shortcut tiles; **Customize** panel: background (default, 8 colors, 6 gradients, own PNG/JPEG/WebP/GIF image ≤ 8 MB with darkening slider), shortcuts (most visited from history / my shortcuts with add-edit-remove / hidden), 4/8/12 tiles, remove a most-visited site + restore, show/hide clock and search, reset; Settings › New tabs: VELOCITY page or blank + "Customize new tab page"
  - Fast: no network requests (letter tiles, image served from the profile), history read on its own thread, image written/read off the UI thread, clock ticks once a minute
  - Secure: strict CSP (no inline script, img-src self, connect-src none); every value re-validated in the browser (allow-listed ids, http(s)-only shortcuts, image type sniffed from bytes, SVG refused); image file 0600
  - Tests: unit (URLs, background ids, image sniffing incl. SVG refused, shortcut validation incl. host:port, most-visited filtering) + `scripts/e2e/run.sh newtab` 10/10: most-visited from history, hide/restore, colour+gradient persist, invalid values refused, PNG+WebP upload (file 0600, removed cleanly), my shortcuts add/edit/reject, clock/search toggles + search, blank-page setting, reset
- ✅ Crashed tabs show "This page crashed" (reason: crash / low memory / killed) + Reload instead of a frozen last frame (views::WebView crashed overlay, installed only after a crash, removed when the page runs again) — built 2026-12-14, not yet seen live
- ✅ Settings redesigned: sidebar (General, Appearance, Performance, Privacy & security, About), one group at a time with `#section` links, search across all settings — built 2026-12-14, not yet user-confirmed
- ✅ Internal pages: `[hidden]` always hides (History showed "Load older" and "No history." under a full list)
- ⬜ More settings (see list in the Phase 3–8 sections as features land)
- ✅ Private windows (Ctrl+Shift+N, `--private`) and new windows (Ctrl+N): in-memory off-the-record profile destroyed with its last window; no history/session/cookies/cache/storage on disk (leak test: zero files contain a private page's cookie, storage, title or URL); shares bookmarks and settings; purple palette + "Private" label — user-confirmed 2026-12-13
- ✅ Named profiles: per-profile folders (history, bookmarks, settings, cookies, session), list in `Local State`, avatar button + profiles bubble, velocity://profiles (add/rename/open/delete), side-by-side windows, reopen last-open profiles; runtime loading is fully async — user-confirmed 2026-12-13
  - Isolation test: a page in profile B saw none of profile A's cookie/localStorage, and no file in B's folder held A's data; 38/38 tests pass
- ✅ Graceful shutdown on SIGTERM/SIGINT/SIGHUP (content has no handler: logout/kill killed VELOCITY instantly and could lose ~10 s of settings/history); windows close normally, then everything saves · workspaces · split screen
- ✅ Split screen: Ctrl+\ / toolbar button pairs the active tab with its neighbour; draggable divider (20–80%, double-click resets); clicking a half makes it active (outline + toolbar follow); paired tabs tinted; pair kept while visiting other tabs — user-confirmed 2026-12-13
  - Tab drag-and-drop (Chrome-style): dragged tab floats with the pointer (+ slides ahead); drop on a tab's middle = split (pair drawn as one tab-sized unit), on an edge = reorder; pull out of the strip = new window that follows the pointer (Wayland xdg_toplevel_drag via Widget::RunMoveLoop); dragging a window's only tab moves the window; dropping onto another window's strip combines them (same profile only) — user-confirmed 2026-12-13
  - ✅ Split pair restored after restart (session v3)
- ✅ Workspaces: named, colored groups of tabs per window (own tabs, active tab and split); toolbar icon tinted with the current workspace's color opens a menu (switch, rename, delete with confirm, new); Ctrl+Alt+←/→ and Ctrl+Alt+N; saved in the session (format v2, v1 files load as one workspace) — user-confirmed 2026-12-13
  - ✅ Inactive workspaces' tabs are suspended like other idle tabs (Phase 3)

**Phase 2 complete** (remaining ⬜ items above are follow-ups, not blockers).

## UI & performance pass (2026-12-13, user-confirmed)
- ✅ Dark window chrome (dark color pipeline for all views controls), Chromium vector icons, state-driven hover circles (no stuck ink-drop ripples), buttons don't steal focus on click
- ✅ Rounded tabs that update in place, tab loading spinner, larger tab close button; bookmarks bar hides when empty
- ✅ Fixed: omnibox kept stale/empty text after navigation; hover circles stuck after clicks or when the mouse moved into the page
- ✅ `scripts/bench.sh`: hidden-KWin startup + memory benchmark — 1.46 s to first paint, ~200 MB private (developer component build; see PERFORMANCE.md)
- ✅ Tab open/close animations (150 ms ease-out), tabs keep their own views (fixed × vanishing on another tab), own star icon, bubble/row hover rules
- ✅ Fixed: shutdown crash (download delegate destroyed before DownloadManager shutdown) caused a 1–2 s close delay; window now hides instantly; `scripts/check_shutdown.sh` guards it (~8 ms close-to-exit)
- ✅ Release build + before/after numbers — see Phase 3
- ⬜ Startup tracing (`--trace-startup` writes no file yet)

## Phase 3 — performance (in progress)
- ✅ Tab suspension: tabs not shown for 10/30/60 min (setting, default 30; Never) are replaced by a lazily restored copy that keeps title, place in the strip and back/forward history, and reloads on click; dimmed in the strip with a tooltip. Never suspended: visible (incl. split halves), playing audio, capturing screen/camera/mic, loading, beforeunload warning, internal pages. Parked workspaces included — user-confirmed 2026-12-13
  - Pure decision function `ShouldSuspend` unit-tested; 47/47 tests pass
  - ✅ Idle time counts from when the tab left the screen (Chromium's last-active time is stamped on show, which suspended tabs ~2 s after leaving them) — user-confirmed 2026-12-13
- ✅ Tab freezing (stage 1): after a third of the suspend setting (max 5 min) hidden tabs are frozen (no scripts/timers, still in memory) and resume instantly without reloading; same exemptions as suspension plus USB/Bluetooth/HID/serial/location and picture-in-picture; background tabs now start hidden (lower priority); `scripts/bench/freeze.html` manual check — user-confirmed 2026-12-13
  - 49/49 tests pass
  - ⬜ Memory saved not yet benchmarked
- ✅ Release build (`scripts/build_release.sh`: official, ThinLTO, CFI, memory-capped): first paint 274 ms vs 1551 ms developer build (5.5×), private memory 84 vs 132 MB (−37%); unit tests pass on it — see PERFORMANCE.md (2026-12-14)
- ✅ velocity://performance resource monitor (Shift+Esc, Settings › Performance): total memory/CPU, per-tab state (on screen/running/frozen/suspended/audio), memory (private dirty, shared-process marked) and CPU, browser/GPU/service/renderer processes; Suspend per tab and "Suspend background tabs" (same protections as auto-suspend); /proc read off the UI thread, polls every 2 s only while visible; tabs named by serial numbers (no pointers to the page); other profiles'/private windows' processes never named — user-confirmed 2026-12-13
  - 53/53 tests pass (smaps parser incl. malformed input, CPU %, URL mapping)
- ✅ Adaptive performance profiles (Settings › Performance): Automatic (Balanced; Battery saver on battery), Balanced (freeze 5 min / suspend 30), Maximum performance (never), Gaming (30 s / 10 min + energy-saving pages), Battery saver (1 min / 10 min + energy-saving pages), Custom (own freeze/suspend times); low memory (<10% or <512 MB available) tightens every profile to 30 s / 1 min; battery read from /sys/class/power_supply (peripheral batteries ignored) and memory sampled off the UI thread every 30 s; energy-saving = Chromium's renderer battery-saver signal; active profile shown on velocity://performance; no profile touches security — user-confirmed 2026-12-13
  - 60/60 tests pass · ⬜ CPU/energy effect of the battery-saver signal not benchmarked
- ✅ GPU diagnostics: velocity://gpu (internally chrome://velocity-gpu; Chromium's own chrome://gpu untouched): GPU + driver, acceleration badge, per-feature status (GL, raster, canvas, WebGL/2, WebGPU, video decode/encode, Vulkan, Graphite), GPU-decoded/encoded codecs with max size, plain-language problems, details, Copy report; updates when GPU info arrives; waits for the GPU process before asking feature status (asking early is a fatal CHECK — fixed crash when opening it at startup) — user-confirmed 2026-12-14
  - 69/69 tests pass (codec grouping, ANGLE name cleanup, problem detection, URL mapping)
  - Security note: on NVIDIA/Linux the GPU process runs without seccomp-BPF (driver threads start before the sandbox; `--gpu-sandbox-start-early` makes the driver crash on `alarm`). Same as stock Chromium; renderers verified `Seccomp: 2`. A fix needs a Chromium sandbox-policy patch (not allowed); the page explains it
- ✅ Web benchmarks vs stock Chromium 159 (Chrome for Testing): JetStream 3 tie (159 vs 155), Speedometer 3.1 −32% (12.9 vs 19.0) — gap traced to missing PGO (see PERFORMANCE.md) (2026-12-14)
- ✅ PGO release build (official Linux profile for branch 8154 + V8 builtins profiles) + re-run on native Wayland: Speedometer 3.1 −17% vs stock (17.2 vs 20.8, was −32%), JetStream 3 tie (182.1 vs 183.2); PGO and Wayland changed together, so PGO alone is unmeasured; remaining gap unexplained (see PERFORMANCE.md)
- ⬜ Startup optimization

## Phase 4 — privacy (in progress)
- ✅ HTTPS-only mode (Settings › Privacy, default on): top-level http navigations load as https; if that fails (no https, cert error, https→http redirect), or the URL can't be upgraded (custom port, form POST), velocity://not-secure warns first (Go back / Continue to site — allowed per site until restart). Exempt: localhost/*.localhost, loopback/private IPs, single-label hosts, .local/.lan/.home.arpa/.internal/.test. Verified in a hidden session: example.com upgraded, neverssl.com warned, localhost untouched — user-confirmed 2026-12-14
  - 79/79 tests pass · ⬜ no 3 s fallback timer for slow https (Chrome has one)
- ✅ Third-party cookies blocked by default (network context CookieManagerParams; live toggle for the profile and its private windows) — user-confirmed 2026-12-14
  - ⬜ Not verified end to end with a cross-site test page
- ✅ Tracker blocking (Settings › Privacy, default on): EasyPrivacy domain rules (~47.6k) downloaded without cookies, refreshed every 4 days, kept in `<user data>/Tracker Lists` (0600, broken downloads rejected); indexed once into read-only shared memory sent to every renderer over a `velocity.mojom.TrackerFilter` interface; matched in-renderer by a URLLoaderThrottle (no extra IPC hop; no throttle at all when off); only third-party requests blocked; list exceptions honoured; toolbar shield toggles per site (page reloads), Settings lists allowed sites — user-confirmed 2026-12-14
  - Hidden-session test: Google Analytics blocked, unrelated CDN script loaded; tests pass
  - Fixed during testing: base::FastHash is salted per process in DCHECK builds → stable two-part PersistentHash
  - Fixed 2026-12-14 (found by the user on YouTube): synchronous loads (service worker importScripts(), sync XHR) crashed the page process — the throttle lacked DetachFromCurrentSequence (base impl is NOTREACHED, fatal in release too); e2e check added
  - ⬜ First pages of a brand-new profile load before the list arrives · ⬜ no per-page blocked count · ⬜ path/$domain= rules not supported
- ✅ Secure DNS / DNS-over-HTTPS (Settings › Privacy, browser-wide in Local State): On (default: provider over HTTPS first, system DNS fallback so .lan names and captive portals work), Strict (HTTPS only), Off; providers Quad9 (default), Cloudflare, Mullvad, Google; applied at startup and live. Net-log check: lookups to dns.quad9.net in On/Strict, none in Off; page loads in all three — user-confirmed 2026-12-14
  - Named provider because Nobara's systemd-resolved stub (127.0.0.53) can't be auto-upgraded · ⬜ .lan fallback not tested with a real device
- ✅ Site data page velocity://site-data (Settings › Privacy): every site's cookies and storage via //components/browsing_data BrowsingDataModel, grouped by site (private registries like github.io kept apart), search, per-site Remove and Remove all (click twice to confirm) — e2e-tested 2026-12-14
- ✅ End-to-end tests: `scripts/e2e/run.sh phase4` (hidden KWin, throwaway profile) drives VELOCITY over the DevTools protocol via a **developer-build-only** hook (`--velocity-test-automation-port`, 127.0.0.1, refused for the real profile, not compiled into official builds). 13/13 pass: HTTPS upgrade, warning, Continue remembered, localhost exempt; 3P cookies blocked + live toggle; tracker list download, GA blocked, toggle off; Strict DoH saved + pages load; client hints + WebRTC; site data listed and removed
  - Found by e2e: "Continue to site" now allows the whole site, not one host (http-only sites hop between subdomains)
  - ⬜ Shield button and toolbar UI not covered (native views, not reachable over DevTools)
- ✅ Fingerprinting defenses, partial (no Chromium patches) — e2e-tested 2026-12-14, not yet user-confirmed
  - User-agent client hints now sent like stock Chromium (before: none at all, which made VELOCITY stand out), with the OS-version hint left empty (on Linux it is the exact kernel build)
  - "Reduce fingerprinting" (Settings › Privacy, default on): WebRTC limited to the default network route, so pages can't read other interfaces' addresses (e.g. the real IP while a VPN is up); applies live to every tab, private windows included
  - e2e: client hints platformVersion "" with Chromium brands; WebRTC host candidates 0 with the setting on, 1 with it off
  - ⬜ Canvas, WebGL, audio, font and screen readouts not covered (need Blink changes) · ⬜ not tested in a real video call (Meet/Discord) with the setting on
- ✅ **Learned tracker blocking** (Settings › Privacy & security › "Learn new trackers", default on) — e2e-tested 2026-12-14, not yet user-confirmed: a third-party site that tries to set or read an identifying cookie (≥10 chars, ≥8 distinct, digits or mixed case — not "1"/"true"/"accepted_all") on 3 different sites is blocked from then on, including attempts the third-party cookie setting already stopped (WebContentsObserver::OnCookiesAccessed). Blocked unless the request comes from a frame of its own site, so embeds keep working. Sites stored only as truncated SHA-256 hashes, cleared with history; nothing learned in private windows; list + Unblock (never re-learned) + Forget in Settings; caps 2000 watched / 1000 learned
  - e2e `scripts/e2e/run.sh learned` 5/5: not learned after 2 sites, learned on the 3rd and listed, blocked on a 4th while its own embed loads, Unblock works and sticks, clearing history forgets sightings
  - ⬜ Doesn't learn cookieless trackers (fingerprinting-only scripts, IP-based)
- ✅ **Randomize fingerprints** (Settings › Privacy & security, default on) — e2e-tested 2026-12-14, not yet user-confirmed: a script run by VELOCITY in every page (main world) and worker before site code (renderer/fingerprint_agent + fingerprint_shim_js.h; no Chromium patches) adds per-site, per-session noise to canvas readouts (getImageData/toDataURL/toBlob/convertToBlob), WebGL readPixels, rendered audio and analyser data; generic WebGL GPU strings; hardwareConcurrency 4 or 8. Same site = same values within a session; different sites / restarts = different. Wrapped functions keep native toString. Session key random per launch, never stored
  - e2e `scripts/e2e/run.sh fingerprint` 4/4: canvas (toDataURL, getImageData), worker OffscreenCanvas and audio differ between two sites and are stable across reloads; generic WebGL renderer, 4/8 cores, native-looking toString, drawing unchanged; setting off gives both sites the real identical values, back on restores the same noise
  - Fixed during testing: reading a worker's location when its context is created fails a Blink CHECK (URL not set yet) and killed the page; workers now read their origin on first use
  - ⬜ Not covered: fonts / text metrics, screen size, audio worklets; workers are keyed on their own host (a third-party iframe's worker isn't split by the embedding site); a determined script can still detect that values were altered
- ✅ **Permission prompts** (e2e-tested; camera prompt + fake camera user-confirmed 2026-12-14): Chromium's own //components/permissions + content_settings (PermissionManager, embargo after repeated dismissals, per-site storage; private windows layered in memory over the profile's answers). Handlers: camera, microphone, location (Linux portal provider), clipboard, motion sensors, MIDI; everything else denied (notifications next). Prompt bubble under the address bar names the origin (not the page title): Allow this time / Allow / Block; closing it = dismiss. Camera/mic via //components/webrtc with VELOCITY's device picker (requested device or the default; never swapped) and a red recording dot on the tab while in use; screen capture refused for now. Settings › Privacy & security › Site permissions: per-type default (Ask / Don't allow any site) and per-site Allow/Block/Reset, every value allow-listed in the browser. `--use-fake-ui-for-media-stream` (auto-grants camera/mic) is now refused at startup
  - e2e `scripts/e2e/run.sh permissions` 7/7: sites get "prompt" (notifications still denied), a pending camera request doesn't stall the page, allowed → real getUserMedia with the fake camera, listed in Settings, block → NotAllowedError at once, reset → prompt, "don't allow any site" for location, made-up types/values refused
  - Fixed while building: SitePermissions recursed forever while constructing (the manager asks the profile for services mid-construction) → two-phase init; a late caller could rebuild it during profile destruction (dangling PrefService pointer at exit) → no lazy creation once destroying; Chromium's generic device enumerator never picks a device (NOTIMPLEMENTED) → own picker; FedCm callback must be non-null
  - ⬜ location not tried with a real GeoClue/portal setup · ⬜ screen sharing
- ✅ **Web notifications** (e2e-tested; shown in KDE Plasma, user-confirmed 2026-12-15): sites can ask (same bubble; Settings › Site permissions); allowed notifications go to the desktop's notification service (org.freedesktop.Notifications over the shared session D-Bus, all calls async) as "VELOCITY" with the site's host on the last line and page text markup-escaped; clicks and closes reach the page (also for service-worker notifications); a profile's notifications are closed when it shuts down. Private windows: no notification permission at all
  - e2e `scripts/e2e/run.sh notifications` 5/5 against a fake notification service (scripts/e2e/fake_notifyd.py): prompt state, shown with site + escaping, desktop click → page click event, page close() → removed, blocked → nothing sent
  - ⬜ No icons/images yet · ⬜ no background push (needs a push service)
- ⬜ Ad blocking, privacy levels (Standard/Strict/Maximum/Custom), automatic data cleanup

## Phase 5–8
⬜ Not started — see spec §11.
