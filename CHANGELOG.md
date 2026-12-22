# Changelog

## Unreleased
- Phase 0 architecture and docs.
- First working build of the Content API embedder on Chromium 159.0.8154.58.
- Fixed for current Chromium API: const GetPath, scoped_refptr resource bytes,
  WidgetDelegate (WidgetDelegateView is restricted), LanguageTag locale.
- Own ViewsDelegate/LayoutProvider and velocity.pak (no test-only deps).
- Security guard now scoped to the browser process (child processes legitimately
  receive internal switches such as --no-zygote-sandbox).
- Build/fetch monitor app (Qt).
- Window layout switched to BoxLayout: the toolbar no longer swallows the
  window; pages render (Wikipedia verified).
- build.sh: default targets passed as separate arguments.
- Tabs: tab strip, new/close/switch, keyboard shortcuts reserved from pages,
  links opening in new tabs next to the opener, popup blocker for
  gesture-less window.open().
- History: visits recorded via Chromium's HistoryService (http/https only,
  credentials stripped); chrome://history page with search, delete, clear all
  and paging under a strict CSP; Ctrl+H; chrome:// URLs typable in the omnibox.
- Bookmarks: BookmarkModel per profile, star button and Ctrl+D, bookmarks bar
  (Ctrl+Shift+B), chrome://bookmarks manager (Ctrl+Shift+O). OSCryptAsync
  set up with the desktop keyring (Secret Service) for encrypting profile data.
- velocity.pak now includes component strings; velocity_unittests has its own
  launcher that loads it.
- UI pass: dark window chrome, vector icons with state-driven hover circles,
  rounded in-place-updating tabs with a loading spinner, larger tab close
  button, bookmarks bar hidden when empty. Toolbar buttons no longer take
  focus on click.
- Fixed: address bar stayed empty/stale after navigation; hover circles stuck
  after clicking or when moving the mouse into the page.
- scripts/bench.sh: startup (launch to first paint) and memory (USS/PSS)
  benchmark in a hidden KWin session; results in PERFORMANCE.md.
- `--user-data-dir` selects the profile location.
- Downloads: saved to ~/Downloads (sanitized, never overwritten), executable
  types wait for Keep/Discard and are never opened automatically, downloads
  bubble on the toolbar, chrome://downloads (Ctrl+J).
- Tabs grow in and shrink out (150 ms); tab views are tied to their tab, which
  fixes the close button vanishing from another tab.
- Fixed a crash on every shutdown (download delegate outlived by the
  DownloadManager) that delayed closing by 1–2 s; the window now hides
  instantly. New scripts/check_shutdown.sh regression check.
- Own outline/filled star icon (same size in both states).
- Benchmark memory metric is now private dirty memory (USS/PSS move when
  other programs map the same libraries).
- Session recovery: open tabs and their back/forward history are saved
  continuously and restored after a restart or crash; restored background
  tabs load on first click; Ctrl+Shift+T reopens closed tabs. A URL on the
  command line now opens as an extra tab; without one VELOCITY restores the
  session or opens a new tab.
- Settings (velocity://settings, gear button): search engine, startup
  behavior, website appearance, bookmarks bar, clear browsing data. Stored
  with Chromium's prefs system; only whitelisted keys/values can be written.
- Internal pages are now velocity://settings, velocity://history,
  velocity://bookmarks and velocity://downloads.
- Private windows (Ctrl+Shift+N, --private) backed by an in-memory profile
  that is destroyed with the last private window; new normal windows
  (Ctrl+N). Session saving is per profile and resumes when a new normal
  window opens after the last one closed.
- Named profiles: separate folders per profile, avatar button with a profile
  menu, velocity://profiles to add/rename/open/delete, profiles open side by
  side and the last-open ones reopen at startup.
- Fixed: SIGTERM/SIGINT/SIGHUP (logout, system shutdown, kill) killed
  VELOCITY instantly; it now closes its windows normally and saves first.
  Profile list and settings changes are written immediately.
- Split screen (Ctrl+\ or the toolbar button): two tabs side by side with a
  draggable divider; the toolbar follows the clicked half.
- Test scripts run their hidden KWin sessions on a private D-Bus; sharing the
  desktop bus had deactivated the real KWin's global shortcuts (Alt+Tab).
- Tab drag-and-drop: tabs float with the pointer; drop on another tab to
  split, between tabs to reorder, out of the strip to get a new window that
  follows the pointer, or onto another window's tab strip to combine windows.
  Split pairs are drawn as one tab-sized unit.
- Workspaces: named, colored groups of tabs per window, switched from a
  toolbar icon or Ctrl+Alt+Left/Right (Ctrl+Alt+N for a new one), saved with
  the session (session file format v2; older files load as one workspace).
- Toolbar menus (workspaces, profiles, downloads) close when their button is
  clicked again instead of reopening.
- Tab suspension: tabs left unseen for a while (Settings > Performance:
  10/30/60 minutes or never; default 30) are unloaded to free memory and
  reload when clicked. Tabs playing sound, capturing, or with unsaved changes
  are never suspended. Suspended tabs are dimmed in the tab strip.
- Release build config (engine/args.release.gn) and scripts/build_release.sh
  (official build, ThinLTO, CFI, run under a memory cap).
- Tab freezing: hidden tabs pause (no scripts or timers) after a few minutes
  and resume instantly when clicked, before being fully suspended later.
  Tabs using devices, location or picture-in-picture are left running.
- Fixed: tabs were suspended seconds after leaving them if you had been on
  them a while (idle time now counts from when the tab was hidden).
- Fixed: creating a workspace left its tab stretched across the strip and
  hid the + button until the window was resized.
- velocity://performance (Shift+Esc): live memory and CPU per tab and per
  browser process, tab states, and buttons to suspend tabs.
- Performance profiles: Automatic, Balanced, Maximum performance, Gaming,
  Battery saver and Custom decide when background tabs freeze or suspend and
  whether pages run in energy-saving mode. Low system memory makes every
  profile suspend idle tabs sooner.
- velocity://gpu: graphics diagnostics (GPU, driver, accelerated features,
  video codecs, problems explained in plain words, copyable report).
- Restarts now bring back window size and maximized state, split-screen
  pairs and divider position, and recently closed tabs (session format v3;
  older session files still load).
- Clearing browsing history now also forgets recently closed tabs from that
  time range, so Ctrl+Shift+T can't bring them back.
- HTTPS-only mode (on by default): http sites load securely, with a warning
  page before any connection that can't be secured. Local and home-network
  addresses are left alone.
- Third-party cookies are blocked by default (Settings › Privacy).
- Tracker blocking (on by default): known tracking domains from the
  EasyPrivacy list are blocked when loaded by other sites. A shield button in
  the toolbar turns it off for one site; Settings › Privacy lists those sites.
- scripts/check_shutdown.sh reports "inconclusive" instead of exiting
  silently when the page closes before its first paint.
- Secure DNS (on by default): site lookups go over HTTPS to Quad9 (or
  Cloudflare, Mullvad, Google), with a strict mode and an off switch in
  Settings › Privacy.
- velocity://site-data: see what each site stores (cookies, storage) and
  remove it per site or all at once (Settings › Privacy).
- HTTPS-only: "Continue to site" now covers the whole site, so http-only
  sites that hop between their own subdomains aren't stopped again.
- End-to-end test suite (scripts/e2e) for the privacy features, using a
  test hook that only exists in developer builds.
- Fingerprinting: client hints sent like stock Chromium minus the kernel
  version; "Reduce fingerprinting" setting (on) keeps WebRTC to the default
  network route. Two new e2e checks (13 total).
- Display backend picked automatically (was always X11 by accident):
  native Wayland on Wayland desktops, X11/XWayland on KDE + NVIDIA, where
  KWin discards Wayland frame feedback (60 fps cap on 240 Hz, frame-timing
  callbacks never complete; stock Chrome is affected too). Saves and quits
  if the display server goes away; closes the Wayland connection before the
  message loop ends (dev-build exit crash).
- New tab page (velocity://newtab) with a Customize panel: backgrounds
  (colours, gradients, own image), shortcuts (most visited / my own /
  hidden, 4–12), clock and search box toggles, reset. Settings › New tabs.
- Crashed tabs show a message and Reload instead of a frozen page.
- Internal pages: elements marked hidden stay hidden (History).
- Test sessions can't reach the desktop (no DISPLAY, own KWin config).
- Fixed: tracker blocking crashed pages that load scripts synchronously
  (YouTube's service worker, sync XHR); the tab died with it.
- Settings: sidebar sections and settings search.
- New tab: removing a tile with the mouse no longer highlights another one.
- Randomize fingerprints (on by default): per-site, per-session noise for
  canvas, WebGL and audio readouts in pages and workers, generic GPU name,
  common CPU count; no Chromium patches.
- Learned tracker blocking (on by default): third parties trying to set
  identifying cookies on 3+ sites are blocked; embeds keep working;
  learned list with Unblock in Settings; sightings stored as hashes and
  cleared with history.
- Permission prompts: sites can ask for camera, microphone, location,
  clipboard, motion sensors and MIDI (bubble: Allow this time / Allow /
  Block); red dot on tabs using the camera or mic; Settings › Site
  permissions. Built on Chromium's permission components. Screen sharing
  stays off for now.
- Web notifications as desktop notifications (D-Bus), naming the site;
  clicks reach the page. Not in private windows; no push yet.
- Test scripts stop the keyring/portal helpers each hidden session left
  behind (~200 MB per run; 297 had piled up, ~11 GB).
- PERFORMANCE: earlier VELOCITY numbers were measured under XWayland on the
  real desktop; noted, and the stock-Chromium comparison re-run.
- Ad blocking with EasyList (on by default; Settings › Privacy › Block
  ads), using Chromium's own filter-list parser and subresource-filter
  matcher, so full Adblock syntax works (paths, wildcards, $third-party,
  $image/$script/..., $domain=, @@ exceptions). Ad requests are stopped
  inside the page process; ad iframes are blocked in the browser and
  collapsed. The index is cached next to the list, so launches don't
  re-parse it. The toolbar shield now turns trackers and ads off together
  for a site. Element-hiding (##) rules aren't applied yet.
- Tracker and ad lists share one updater (download every 4 days without
  cookies, reject broken lists, index off the UI thread).
- Element hiding: EasyList/uBlock Origin "##" rules hide ad boxes and
  leftovers (site rules at once; generic rules only for names the page
  uses, uBlock-style, scanned in short slices). Pages can't see or undo it.
- uBlock Origin's filter lists (filters, privacy, badware, quick fixes,
  unbreak) alongside EasyList, combined into one cached index.
- Scriptlets: VELOCITY's own versions of uBlock Origin's common data-only
  scriptlets (abort-on-property-read, set-constant, json-prune, ...), run
  before page scripts. "trusted-*" scriptlets are never run.
- Spotify web player is muted during audio ads.
- Dangerous-site warnings: known phishing, malware and scam sites get a
  full-page warning instead of loading (public lists, checked locally,
  refreshed every 12 hours); downloads from them wait for Keep/Discard.
  Settings › Privacy & security › Warn about dangerous sites.
- Privacy levels (Standard / Strict / Maximum / Custom), each explaining
  what it changes and what may break.
- Automatic cleanup: clear history, cookies, cache and/or the download
  list when VELOCITY closes (finished at next start after a crash), and
  keep history for 1 day to 90 days.
- Fixed: cookies and the cache were never saved, so every restart signed
  you out of all sites. Cookies are now kept on disk, encrypted with the
  desktop keyring, like Chrome.
- Fixed: clearing cookies or cache from Settings could crash developer
  builds.
- Security center (velocity://security): what protects you right now and
  what VELOCITY blocked recently (dangerous sites, certificate errors,
  HTTPS warnings, held downloads). Hosts only, cleared with history.
- Certificate Transparency enforced like in Chrome (certificates must be
  publicly logged), using the log list shipped with Chromium.
- Security test suite (sandbox, site isolation, file:// and chrome:// out
  of reach, no privileged APIs in pages, certificate errors, refused
  switches, profile file permissions) and THREAT_MODEL.md.
- Ad blocking: uBlock Origin's `$redirect` / `$redirect-rule` rules. A
  blocked ad script, pixel or ad-config request gets a harmless built-in
  stand-in instead of an error (Google Publisher Tag, AdSense, Analytics,
  Tag Manager, Amazon ads, anti-adblock checkers, blank images/text/XML),
  so sites that wait for their ad code keep working and can't tell it was
  blocked. Nothing is fetched from the ad server.
- Ad blocking: uBlock Origin's procedural cosmetic filters for specific
  sites (`:has-text()`, `:upward()`, `:has()` with procedural parts,
  `:not()`, `:matches-css()`, `:matches-attr()`, `:matches-path()`,
  `:min-text-length()`, `:xpath()`, `:remove()`, `:remove-attr()`,
  `:remove-class()`, `:style()` without url()). Hides e.g. "Sponsored"
  posts that have no ad class.
- Fixed: some uBlock Origin rules VELOCITY can't apply (`$replace=`,
  `$urlskip=`, `$csp=`, ...) were indexed as plain block rules when their
  value contained a "/", which could block normal requests (e.g. YouTube
  playlist data, links in Reddit emails). They're now skipped.
- Certificate Transparency log list updated daily from Google's public,
  signed list (the one Chrome uses), checked against a pinned key, never
  rolled back. CT keeps being enforced between VELOCITY updates.
- Address-bar suggestions: history and bookmark matches under the address
  bar as you type, with inline completion of sites you use; keyboard and
  mouse; never history in private windows.
- Tab icons: each tab shows the site's favicon (fetched and decoded by the
  page's sandboxed renderer, size-capped, memory only).
- The download list is kept across restarts (profile History database);
  "clear download list on close" still empties it.
- Fixed: "Suspend background tabs" on velocity://performance crashed the
  browser (the tab list kept checked pointers to the tabs being destroyed)
  and could suspend the performance page itself. Found by the new
  background-tab benchmark (suspending: 795 → 219 MB for 8 heavy tabs).
- Visited links: purple only on the site you visited them from
  (Chromium's partitioned visited links), so sites can't sniff history.
- Downloads: a page may start one download on its own, more need a click
  or the "download multiple files" prompt; download links no longer leave a
  blank tab; quitting discards undecided dangerous downloads and their
  partial files.
- Notifications show the site's icon.
- e2e: suites use a throwaway home folder (test downloads no longer land in
  ~/Downloads); `E2E_PROGRESS=<file>` mirrors a suite's output while it runs.
- Search suggestions from your search engine in the address-bar list while
  typing a search (setting; off under Strict/Maximum; never in private
  windows; never addresses; no cookies).
- Sites see VELOCITY as a normal Chromium browser: User-Agent client hints
  (`Sec-CH-UA*`) are now sent (none were), `Accept-Language` and
  `Accept-Encoding` (zstd) match Chrome's, and `window.chrome`
  (`loadTimes()`, `csi()`, `app`) exists. Google's sign-in refused VELOCITY
  without these. Found by comparing against stock Chromium 159
  (`scripts/e2e/compare_browsers.mjs`).
- Fixed: visiting a page that answers 404 crashed the browser (history
  visits to error pages must be recorded hidden).
- Fixed: closing the window after typing in the address bar crashed
  (the suggestion popup outlived the window it pointed at).
- Websites' console messages no longer flood the terminal log (VELOCITY's
  own pages still log; DevTools still shows everything).
- Removed the Qt fetch/build monitor app (`center/fetch-monitor`) and
  `scripts/fetch_progress.sh`: only needed during the first Chromium download.
- Extensions, stage 1: Chromium's `//extensions` layer embedded (see
  `docs/EXTENSIONS.md`). Unpacked MV3 extensions with content scripts,
  background service workers, `chrome.storage` and `chrome.runtime`
  messaging; never on `velocity://` pages or in private windows; native
  messaging, camera/mic and the Web Store's private API refused; switches
  that loosen extension rules refused. Developer-build test switch
  `--velocity-test-load-extension` (throwaway profiles only), e2e suite
  `extensions`, demo extension in `scripts/manual/demo_extension`.
- e2e helper `cdp.mjs`: pending calls fail when the browser exits, instead
  of hanging the suite.
- Extensions, stage 2: velocity://extensions lists extensions with what
  each can do in plain language; approve and turn on, turn off, reload,
  remove; add from a folder (no developer mode) or a signed `.crx`
  (verified with `//components/crx_file`, unpacked in a sandboxed utility
  process). Deny-by-default: new extensions, and updates asking for more,
  stay off until approved. Installs, refusals, approvals, turn-offs and
  removals in the security log. Fixed: unpacked extensions no longer get
  `file://` access; `chrome.permissions.request()` can no longer grant
  permissions without a prompt. `scripts/manual/pack_crx.mjs` makes signed
  test packages.
- Fixed: new tabs flashed before the new tab page drew (the previous page now stays on screen until the new one has drawn).
- Extensions, stage 3: the APIs most extensions need. Toolbar
  extensions button (puzzle piece, right of the shield) listing every
  extension with on/off and "Manage extensions"; each extension's action
  icon with its badge, title and popup (`chrome.action`); `chrome.tabs`
  and `chrome.windows` for VELOCITY's tabs and windows (events included,
  `tabs.sendMessage` / `tabs.connect`); `chrome.contextMenus` in a new
  page right-click menu (link, image, editing, back/forward/reload items
  plus extensions'); `chrome.notifications` through the desktop
  notification service; `activeTab` granted by clicking an extension's
  icon or menu item; the `scripting` permission (its API was there but the
  permission wasn't). Plain-language approval text for `tabs`,
  `contextMenus`, `notifications`, `activeTab`. Never in private windows
  or on `velocity://` pages. e2e suite `extension_apis`.
- Extensions, stage 4: velocity://store ("Get extensions" in the puzzle
  menu) and installs from the Chrome Web Store. Search opens the store's
  own search; "Add to VELOCITY" in the toolbar on an extension's store
  page, or a pasted store link, downloads it from Google (no cookies),
  checks Google's checksum, the developer's and the Chrome Web Store's
  signatures and that it's the extension asked for, unpacks it in the
  sandboxed process and leaves it off until approved. Extensions from the
  store update every 5 hours or on "Check for updates"; one asking for
  more access is turned off until re-approved. Added, updated and refused
  packages are in velocity://security. e2e suites `store` and (opt-in,
  live) `store_live`.
- Extensions, stage 5: Firefox add-ons. velocity://store searches
  addons.mozilla.org (results shown in VELOCITY's page, each saying before
  download whether it should work, which parts won't, or that it can't);
  an AMO link or "Add to VELOCITY" on an add-on's page shows its card
  first. Packages come only from Mozilla's servers over https and must
  match the sha256 AMO publishes; they're unzipped in the sandboxed
  process and adapted (Firefox's promise-based `browser.*` API added to
  every script and page, Firefox-only manifest keys dropped with a note,
  versions, icons and shortcuts Chromium refuses fixed) under a stable
  id, then stay off until approved ("From Firefox Add-ons", with notes).
  Manifest V2 add-ons are allowed with a plain note. Updated every 5 hours
  with the Chrome Web Store ones. e2e suite `firefox`.
- Extensions, real-world testing (`compat_live`, both stores; table in
  docs/EXTENSIONS.md): uBlock Origin Lite, Dark Reader, Bitwarden, Proton
  Pass, 1Password, Privacy Badger, SponsorBlock, Google Translate, OneTab
  from the Chrome Web Store and uBlock Origin, Dark Reader, Bitwarden,
  Proton Pass, Privacy Badger, SponsorBlock, Simple Translate, OneTab from
  Firefox Add-ons now install, start and open their popups; add-ons that
  need Firefox containers are refused up front. New APIs:
  `chrome.webNavigation`, `chrome.commands` (no shortcuts bound yet),
  `chrome.extension`, every tab event (some don't fire yet),
  `storage.sync` (kept on this computer only).
- Fixed (extensions): crash when an extension asked for `clipboardRead`
  (Bitwarden); crash in `i18n.getAcceptLanguages` (Google Translate);
  crash on exit after an extension's background failed to start.
- Extensions toolbar works like Chrome's: extension icons are no longer on
  the toolbar by default. The puzzle menu lists each extension with its
  icon (click = what its toolbar icon does), an on/off switch and a pin
  button; pinned extensions show their icon (with badge) next to it. Pins
  are saved per profile, start off for new extensions and go away with the
  extension. An unpinned extension's popup opens under the puzzle button.
  Right-click on an icon or menu row: name, the extension's
  `contextMenus` items for `action`, Pin/Unpin, Turn off, Manage extension
  (velocity://extensions at its card), Remove… (asks first; logged).
- Fixed (extensions): extension notifications are escaped and name the
  extension like site notifications; an extension popup no longer crashes
  the browser (missing web-contents observer on extension hosts).
