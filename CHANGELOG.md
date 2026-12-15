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
