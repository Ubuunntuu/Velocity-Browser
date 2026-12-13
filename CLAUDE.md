# VELOCITY — notes for Claude

Chromium **Content API** browser for Linux (Nobara/KDE/Wayland). Full spec: `prompt.md` (read only the section you need). Status: `ROADMAP.md` (source of truth — update it after every milestone).

## Layout
- `engine/` → C++ embedder, symlinked into Chromium as `~/chromium/src/velocity` (GN target `//velocity:velocity`, tests `//velocity:velocity_unittests`)
  - `app/` main + ContentMainDelegate · `common/` ContentClient, security_flags · `browser/` BrowserContext, ContentBrowserClient, MainParts, VelocityWindow (Views)
- `center/` Qt 6 apps (CMake). `fetch-monitor/` = download monitor
- `services/` Rust crates (none yet)
- `scripts/` bootstrap_chromium.sh, build.sh, fetch_progress.sh
- `CHROMIUM_VERSION` pinned stable tag · `engine/args.gn` GN args

## Commands
- Build: `scripts/build.sh` (autoninja in `~/chromium/src/out/Velocity`); run long builds in background, grep logs for `error:` — never dump full logs
- Run: `~/chromium/src/out/Velocity/velocity <url>`
- Tests: `~/chromium/src/out/Velocity/velocity_unittests`
- Qt apps: `cmake -S center/<app> -B center/<app>/build -G Ninja && cmake --build center/<app>/build`

## Decisions (don't re-litigate)
- Main window = Chromium **Views**, not Qt (Qt can't host Chromium surfaces on Wayland without per-frame copies). Dashboards = WebUI. Qt = separate companion app.
- Prefer `//components/*` (history, bookmarks, permissions, safe_browsing) over writing our own.
- Zero patches to Chromium itself; everything under `//velocity`.

## Hard rules
- Never disable sandbox, Site Isolation, cert verification; never add switches blocked by `common/security_flags.cc`.
- Permissions deny-by-default until a real prompt exists.
- Don't mark anything ✅ in ROADMAP until it compiled and was tested. No unbenchmarked perf claims.

## Token hygiene
- Look up Chromium APIs by grepping `content/public/`, `ui/views/`, `components/<x>/` headers for the exact symbol; don't browse whole directories.
- One phase/feature per session.

## Machine
8 threads, 31 GB RAM, ~230 GB free, RTX 3070. GitHub: Ubuunntuu/Velocity-Browser (push to `main`).
