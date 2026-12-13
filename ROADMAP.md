# VELOCITY Roadmap

Legend: ✅ done & verified · 🟡 written, not yet compiled · ⬜ not started

## Phase 0 — Architecture & feasibility ✅
- ✅ Environment inspected (see ARCHITECTURE.md §1)
- ✅ Build cost estimated (§2), UI-toolkit risk analysed (§4)
- ✅ Docs created

## Phase 1 — Chromium foundation (in progress)
- 🟡 `scripts/bootstrap_chromium.sh` — fetch, pin stable, deps, gn gen
- ✅ Chromium 159.0.8154.58 fetched (49 GB incl. deps); `gn gen` + `gn check //velocity/*` pass
- 🟡 First build running
- 🟡 `//velocity` GN target, ContentMainDelegate, ContentClient
- 🟡 ContentBrowserClient, BrowserMainParts, BrowserContext (permissions deny-by-default)
- 🟡 Views window: back/forward/reload/omnibox + WebContents
- 🟡 Own `VelocityViewsDelegate` and `velocity.pak` (no test-only deps)
- 🟡 Security guard refusing `--no-sandbox` etc. + unit tests
- 🟡 Omnibox URL fixup + unit tests (HTTPS-first, no file:/javascript:)
- ⬜ Compiled · ⬜ Renders real sites · ⬜ Tests pass

Known milestone-1 gaps (honest): no downloads (null delegate → downloads rejected);
no cert-error interstitial UI (errors block navigation, never bypassed).

## Phase 2–8
⬜ Not started — see spec §11.
