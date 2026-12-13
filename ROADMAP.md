# VELOCITY Roadmap

Legend: ✅ done & verified · 🟡 written, not yet compiled · ⬜ not started

## Phase 0 — Architecture & feasibility ✅
- ✅ Environment inspected (see ARCHITECTURE.md §1)
- ✅ Build cost estimated (§2), UI-toolkit risk analysed (§4)
- ✅ Docs created

## Phase 1 — Chromium foundation (in progress)
- 🟡 `scripts/bootstrap_chromium.sh` — fetch, pin stable, deps, gn gen
- ✅ Chromium 159.0.8154.58 fetched (49 GB incl. deps); `gn gen` + `gn check //velocity/*` pass
- ✅ First full build: `velocity` + `velocity_unittests` compile (Chromium 159 API fixes applied)
- ✅ `//velocity` GN target, ContentMainDelegate, ContentClient
- ✅ ContentBrowserClient, BrowserMainParts, BrowserContext (permissions deny-by-default)
- 🟡 Views window (launches; visual check pending): back/forward/reload/omnibox + WebContents
- ✅ Own `VelocityViewsDelegate` + LayoutProvider and `velocity.pak` (no test-only deps)
- ✅ Security guard refusing `--no-sandbox` etc. + unit tests
- ✅ Omnibox URL fixup + unit tests (HTTPS-first, no file:/javascript:)
- ✅ Compiled · ✅ 9/9 unit tests pass · ✅ multi-process launch (zygote, GPU, network service, renderers)
- ✅ Renderers verified sandboxed: seccomp-BPF + own PID namespace + isolated net namespace
- ✅ `--no-sandbox` refused at startup (exit 1)
- ⬜ Visual confirmation that real sites render (Wikipedia launched; awaiting user check)

Known milestone-1 gaps (honest): no downloads (null delegate → downloads rejected);
no cert-error interstitial UI (errors block navigation, never bypassed).

## Phase 2–8
⬜ Not started — see spec §11.
