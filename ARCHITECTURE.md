# VELOCITY — Architecture

Status: Phase 0 complete (design). Nothing below is built yet unless ROADMAP.md says so.

## 1. Environment (measured 2026-12-12)

| Item | Value |
|---|---|
| OS | Nobara (Fedora 44 base), kernel 7.3.4, KDE Plasma on Wayland |
| CPU / RAM | 8 threads / 31 GB RAM (+8 GB zram, +34 GB swap) |
| Free disk | 232 GB on /home (single NVMe) |
| GPU | NVIDIA RTX 3070, proprietary driver 620.70.06 |
| Compilers | GCC 16.2.1, Clang 22.1.8 (system; Chromium uses its own bundled clang) |
| Rust | rustc / cargo 1.99.1 |
| Build | CMake 4.3.0, Ninja 1.13.2, **gn missing** (comes with depot_tools) |
| Qt | 6.11.2 (Core, Quick present) |
| depot_tools / Chromium src | **not present** |
| Chromium system deps | at least 2 of the sampled -devel packages missing; `install-build-deps.sh` will resolve |

## 2. Build cost estimate

| Item | Estimate |
|---|---|
| `fetch --nohooks --no-history chromium` | ~35–45 GB |
| `out/Release` (is_debug=false, symbol_level=0, component build off) | ~30–50 GB |
| `out/Debug` (component, symbol_level=1) | ~60–90 GB |
| Total realistic footprint | 80–140 GB → fits in 232 GB, but leaves little room for a second build dir |
| First full build on 8 threads | ~6–12 h (content_shell-sized target). RAM: ~2 GB per link job; limit `-j` for links via `concurrent_links=2` |
| Incremental rebuild of velocity/ only | minutes |

Recommendation: one Release-ish dev build (`is_component_build=true`, `symbol_level=1`) for iteration. Do not keep Debug and Release side by side on this disk.

## 3. Engine integration

VELOCITY is a Content API embedder living **inside the Chromium tree** at `src/velocity/` (symlinked from this repo's `engine/` directory) and built by GN/Ninja. Out-of-tree embedding is not supported by Chromium; every serious embedder (content_shell, Chrome, Edge, Brave) builds in-tree.

```
velocity (executable, GN)
 └─ VelocityMainDelegate : content::ContentMainDelegate
     ├─ VelocityContentClient : content::ContentClient            (resources, schemes, UA)
     ├─ VelocityContentBrowserClient : content::ContentBrowserClient
     │    ├─ CreateBrowserMainParts → VelocityBrowserMainParts
     │    ├─ policy hooks: navigation throttles, permissions, downloads, certs
     │    └─ later: URLLoaderThrottles (tracker blocking), CT policy
     ├─ VelocityBrowserMainParts : content::BrowserMainParts
     │    ├─ creates VelocityBrowserContext (profile, on-disk; OTR variant for private)
     │    └─ opens first VelocityWindow
     └─ Renderer side: VelocityContentRendererClient (minimal; no custom JS bindings)

VelocityWindow  (views::Widget + views::WebView + toolbar)
 └─ Tab  (owns content::WebContents, is a WebContentsDelegate + WebContentsObserver)
```

Security defaults are Chromium's own: sandbox on, full Site Isolation (`--site-per-process` is the Linux desktop default), network service out-of-process, certificate verification via the platform verifier. VELOCITY code never passes `--no-sandbox`, `--disable-web-security`, `--ignore-certificate-errors`, or `--disable-site-isolation-trials`; a unit test asserts that the launcher's command line contains none of them.

## 4. UI toolkit decision (key risk)

The spec asks for Qt 6/QML UI. Chromium on Linux renders through **Aura + Ozone (Wayland/X11)** with its own event loop and compositor. Putting a Chromium-composited surface inside a Qt window would require either:

- (a) reparenting Ozone surfaces into Qt windows — not supported on Wayland (no cross-client reparenting), fragile on X11; or
- (b) offscreen rendering + copying frames into Qt — the CEF OSR approach; costs a GPU→CPU→GPU copy per frame and breaks input/IME/accessibility fidelity. Rejected on performance grounds.

**Decision:**
- Browser window, tab strip, toolbar, omnibox: **Chromium Views** (same toolkit Chrome uses; native Wayland, GPU-composited, accessible). Styled to the VELOCITY dark theme.
- Settings / Performance / Privacy / Security dashboards: **WebUI pages** (`velocity://settings`, etc.) served from bundled resources with strict CSP and Mojo interfaces that are audited (see SECURITY.md). These render at full Chromium speed.
- **Qt 6/QML** is used for a separate companion process, `velocity-center` (system monitor/gaming overlay and out-of-browser control panel), talking to the browser over a local, authenticated Unix socket. This keeps Qt's event loop out of the browser process.

If the user strongly prefers Qt for the main window, the only viable route is (b), and we will document the measured cost before adopting it.

## 5. Language split

- **C++** (`engine/`): everything inside the browser process and renderer.
- **Rust** (`services/`): filter-list compiler/validator (adblock rules → compact binary set), config validation, resource-sampling daemon. Linked into C++ via Chromium's in-tree Rust support (`rust_static_library` + cxx) or run as a separate process.
- **Qt/QML** (`center/`): companion app, CMake build.
- **SQLite**: Chromium's `//sql` wrapper for bookmarks/history/settings, inside the profile dir.

## 6. Chrome-layer features NOT provided by //content

These live in `//chrome` and must be reimplemented or carefully reused from `//components`:

| Feature | Strategy |
|---|---|
| Tab strip, omnibox, menus | Own Views code |
| History / bookmarks | `//components/history`, `//components/bookmarks` (reusable, depend on //sql) |
| Downloads UI & safety | Own `DownloadManagerDelegate`; `//components/safe_browsing` for reputation |
| Safe Browsing | `//components/safe_browsing` + Google SB v4/v5 API key, or local hash lists |
| Permissions prompts | `//components/permissions` |
| PDF viewer | `//pdf` + `//components/pdf` — requires extensions-style MimeHandlerView; high effort, Phase 7+ |
| Extensions | `//extensions` is embeddable (app_shell proves it) but large; investigation only, no compatibility claims |
| DevTools | `content::DevToolsAgentHost` + bundled frontend (`//third_party/devtools-frontend`) |
| Content blocking | `//components/subresource_filter` or custom URLLoaderThrottle fed by Rust filter engine |
| Sync, password manager, autofill | Out of scope initially |

## 7. Repository layout

```
engine/        GN sources, symlinked to chromium/src/velocity
services/      Rust crates
center/        Qt 6 companion app (CMake)
scripts/       bootstrap, fetch, build, update helpers
docs/ + *.md   documentation
```
