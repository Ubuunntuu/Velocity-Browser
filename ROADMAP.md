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

Known milestone-1 gaps (honest): no downloads (null delegate → downloads rejected);
no cert-error interstitial UI (errors block navigation, never bypassed).

## Phase 2 — Browser functionality (in progress)
- ✅ Tabs: horizontal strip, new/close/switch, middle-click close, user-confirmed 2026-12-13
- ✅ Browser-reserved shortcuts (Ctrl+T/W/Tab/1–9/L/R, F5, F6, Alt+←/→), pages can't override
- ✅ Ctrl/middle-click and target=_blank open tabs next to the opener; window.close() closes its tab
- ✅ Popup blocker: window.open() without a user gesture is refused
- ✅ Tab index logic unit-tested (14/14 tests pass)
- ⬜ Reopen closed tab (Ctrl+Shift+T) — with session restore
- ⬜ Tab drag-reorder · vertical tabs (Phase 7 UI)
- ✅ History: //components/history HistoryService (SQLite, off-UI-thread), per-tab recorder, chrome://history (search, delete, clear all, paging), Ctrl+H — user-confirmed 2026-12-13
  - http(s) only, embedded credentials stripped, strict CSP + Trusted Types on the page, 19/19 tests pass
- ⬜ History: visited-link coloring, omnibox suggestions, favicons
- ✅ Bookmarks: //components/bookmarks BookmarkModel, star + Ctrl+D, bookmarks bar (Ctrl+Shift+B), chrome://bookmarks (search, rename, delete; Ctrl+Shift+O) — user-confirmed 2026-12-13
  - http(s) only (no javascript: bookmarklets); OSCryptAsync key from the desktop keyring (Secret Service) encrypts EncryptedBookmarks2 (v11 verified); 24/24 tests pass
  - ⬜ Chromium default still also writes a plaintext `Bookmarks` copy; encrypted-only is a Phase 5 decision (keyring loss = unreadable bookmarks)
  - ⬜ Folders on the bar, drag-reorder, undo delete
- ⬜ Downloads · profiles · settings · workspaces · split screen · session recovery

## UI & performance pass (2026-12-13, user-confirmed)
- ✅ Dark window chrome (dark color pipeline for all views controls), Chromium vector icons, state-driven hover circles (no stuck ink-drop ripples), buttons don't steal focus on click
- ✅ Rounded tabs that update in place, tab loading spinner, larger tab close button; bookmarks bar hides when empty
- ✅ Fixed: omnibox kept stale/empty text after navigation; hover circles stuck after clicks or when the mouse moved into the page
- ✅ `scripts/bench.sh`: hidden-KWin startup + memory benchmark — 1.46 s to first paint, ~200 MB private (developer component build; see PERFORMANCE.md)
- ⬜ Release build (no component build/DCHECKs, ThinLTO/PGO) + before/after numbers
- ⬜ Startup tracing (`--trace-startup` writes no file yet)

## Phase 3–8
⬜ Not started — see spec §11.
