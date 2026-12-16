# Performance

Every performance claim here cites a benchmark run: method, hardware, build,
raw numbers. No numbers, no claim.

## Harness: `scripts/bench.sh`

```bash
scripts/bench.sh [runs] [url]          # default: 7 runs, local test page
BENCH_DETAIL=1 scripts/bench.sh 1      # per-process memory breakdown
```

- Each run starts VELOCITY in a hidden `kwin_wayland --virtual` session
  (real Wayland, nothing appears on screen) with a throwaway
  `--user-data-dir`, so runs never touch your profile.
  - **Correction (2026-12-14):** until the native-Wayland fix that day,
    VELOCITY ignored `WAYLAND_DISPLAY` and opened through XWayland on the
    *real* desktop (`DISPLAY=:0`), so "hidden" runs weren't hidden and every
    VELOCITY number below that date was measured under XWayland, on a
    visible screen. Stock Chromium (Chrome for Testing) picks Wayland itself
    and did run hidden. See "Native Wayland" below.
- **Startup** = wall-clock time from launching the binary to the first tab's
  first visually non-empty paint. VELOCITY logs the paint time
  (`startup_metrics.cc`); the script subtracts its own launch time.
  (`Process::CreationTime()` on Linux was too coarse; it reported times
  earlier than the launch.)
- **Memory** is sampled 3 s after first paint, summed over the whole
  process tree:
  - **Private dirty** (memory the browser wrote itself: heaps, buffers) is
    the primary number. It is the only one that doesn't move when other
    programs run.
  - **PSS** is also reported, but it splits library pages with any other
    process mapping the same `.so` files: with a second VELOCITY open, PSS
    dropped from 436 MB to 317 MB without any code change.
  - **USS** (all private pages) was used briefly and dropped for the same
    reason: library file pages count as "private" only while no other
    process maps them (200 MB vs 115 MB for the same build).
- The first run is a discarded warm-up; the median of the rest is reported.

## Results

Hardware: Intel Core i3-10100 (4 cores / 8 threads, 3.6 GHz), 31 GB RAM, RTX 3070 (NVIDIA 620.70.06), Nobara/KDE
Wayland. Build: `out/Velocity` = component build, `is_debug=false`,
`dcheck_always_on=true` (a **developer** build, not a release build).

| Date | Build | First paint (median) | Private dirty | Processes |
|---|---|---|---|---|
| 2026-12-13 | UI pass (8c6728e) | 1508 ms | 112 MB | 8 |
| 2026-12-13 | + downloads, downloads bubble, tab close animation | 1461 ms | 112 MB | 8 |

Both rows measured back to back under identical conditions (a VELOCITY
window open on the desktop). Run-to-run spread is about ±60 ms.

Profiles check (machine under external load: a Java process at ~100% CPU,
load average ~4.8, so absolute times are higher; both builds measured back to
back):

| Build | First paint (median) | Private dirty |
|---|---|---|
| Private windows (0256c51) | 2140 ms | 113 MB |
| Named profiles + graceful shutdown (3c33f36) | 2151 ms | 110 MB |

No measurable change; the higher absolute numbers come from the load.

Earlier USS comparison (no other VELOCITY running, sampled 15 s after
launch): 5b2c6c2 198 MB vs UI pass 197 MB, which also showed no change.

**Conclusion:** neither the UI pass nor downloads made a measurable
difference to startup or memory.

### Release build vs developer build (2026-12-14)

Release = `engine/args.release.gn` via `scripts/build_release.sh`:
`is_official_build`, ThinLTO, CFI, no DCHECKs, static (not component),
`chrome_pgo_phase = 0` (no PGO profile). Same source (1d6cad5 + secure DNS
work in progress), same harness, 7 runs each, measured back to back and
then again in reverse order (load average 6–11 from other programs
during both).

| Build | Median first paint | Private dirty | PSS |
|---|---|---|---|
| Developer (`out/Velocity`, component, DCHECKs) | 1551 / 1555 ms | 132 / 134 MB | 328 / 327 MB |
| **Release (`out/Release`)** | **274 / 285 ms** | **84 / 84 MB** | **235 / 236 MB** |

**Conclusion:** the release build reaches first paint about **5.5× faster**
(~1.27 s sooner) and uses about **37% less private memory**. Every earlier
number in this file is from the developer build and is not what a user
would see. The release binary is 352 MB (static, no symbols).

Not yet tried: PGO (`chrome_pgo_phase = 2` needs a profile matching this
Chromium version).

### Web benchmarks: VELOCITY vs stock Chromium (2026-12-14)

VELOCITY release build (159.0.8154.58, no PGO) vs **Chrome for Testing
159.0.8154.59** (Google's official stock Chromium, built with PGO). Suites
served from local copies of the WebKit repos (Speedometer 3.1, JetStream
3.0) on localhost; each browser in its own hidden KWin session, fresh
profile, 1280×800; two rounds, the second in reverse order. Scores were
posted back by the suites (JetStream `report=true`) or by a same-origin
wrapper (Speedometer). Round 2 was lower for both browsers (other load).

| Suite (higher is better) | VELOCITY | Stock Chromium | VELOCITY vs stock |
|---|---|---|---|
| Speedometer 3.1 (DOM, layout, style) | 13.9, 12.0 → **12.9** | 20.1, 17.9 → **19.0** | **−32%** |
| JetStream 3.0 (JavaScript, Wasm) | 170.7, 148.2 → **159.4** | 168.2, 141.0 → **154.6** | **+3% (tie)** |

JetStream per test: median ratio 1.00 (from 0.79 richards-wasm to 1.47
segmentation): the JS engine is on par. The gap is in Speedometer, which
spends its time in Blink's C++ (DOM, style, layout, paint). That is where
PGO pays off most, and it's the one build difference: our release build
has `chrome_pgo_phase = 0`. The checkout names the official Linux profile
for this exact branch (`chrome/build/linux.pgo.txt`, 92 MB, fetched by the
`checkout_pgo_profiles` gclient hook).

**Not a like-for-like comparison** (found later the same day): VELOCITY ran
through XWayland on the real desktop, stock Chromium on native Wayland in
the hidden session. These two rows are kept for the record; see the re-run
below.

### Native Wayland (2026-12-14)

A Content API embedder gets Chromium's default display backend, the first
one compiled in: X11. On KDE Wayland that meant XWayland (Chrome detects
Wayland itself; VELOCITY now does the same, `common/display_platform.cc`).
Found when a PGO benchmark run produced no result for either browser:
VELOCITY's pages reported `document.hidden = true` (its windows were on
the real desktop while the screen was idle) and rendered 0 frames.

| Hidden KWin session, rAF probe | Frames in 4 s | `document.hidden` |
|---|---|---|
| VELOCITY before (X11 → real desktop) | 0 | true |
| VELOCITY after (native Wayland) | 232–239 | false |
| Stock Chromium | 220–340 | false |

Stock Chromium's own runs in that attempt also produced no result for a
separate reason: in a fresh hidden session Chrome waits on a keyring prompt
nobody can answer, so pages never commit. It now gets
`--password-store=basic` (no effect on rendering or JavaScript speed).

**Correction, same day:** native Wayland turned out to be worse on this
machine. On the real desktop (240 Hz DP-1, NVIDIA 620.70, KWin 6.8.3) KWin
reports every Wayland frame as "discarded" (372/373; 0 presented), so
Chromium can't learn the refresh rate:

| Real desktop, rAF probe, 4 s | VELOCITY | Stock Chrome 159 |
|---|---|---|
| Wayland | 234 frames (~58 fps) | 208 (~52 fps) |
| X11 / XWayland | 952 (~238 fps) | 922 (~230 fps) |

An earlier note here called the X11 rate "wasted frames"; it is the
monitor's real 240 Hz. VELOCITY now uses X11 on KDE + NVIDIA
(`common/display_platform.cc`); verified with no flags: ~237 fps.

### Web benchmarks re-run: PGO + native Wayland (2026-12-14)

Same suites, harness and 1280×800 hidden sessions as above; both browsers
now really hidden and on native Wayland. VELOCITY = release build with
**PGO** (`chrome_pgo_phase = 2`, official Linux profile + V8 builtins
profiles) and the Wayland fix. Two rounds, second in reverse order;
load average ~2 (idle desktop).

| Suite (higher is better) | VELOCITY | Stock Chromium | VELOCITY vs stock |
|---|---|---|---|
| Speedometer 3.1 | 17.0, 17.4 → **17.2** | 20.7, 20.8 → **20.8** | **−17%** (was −32%) |
| JetStream 3.0 | 181.2, 183.1 → **182.1** | 181.1, 185.2 → **183.2** | **−0.6% (tie)** |

VELOCITY's Speedometer went from 12.9 to 17.2 (+33%), but two things
changed at once (PGO, and XWayland on a visible screen → native Wayland),
and the morning run also had more background load, so this does **not**
say how much of it PGO alone is worth. The remaining 17% gap is not
explained yet; the build flags of Google's official binary beyond PGO are
the next thing to compare.

### Ad blocking cost (2026-12-15, developer build)
Six real lists (EasyList + 5 uBlock Origin lists, 3.3 MB of text):
- Index (58,023 URL rules, 25,773 hiding rules) built and shared ~0.5 s after launch on a fresh profile (thread pool, not the UI thread); later launches load the 5.4 MB cache instead
- Element hiding on a synthetic 8,004-element page (4,000 ids, 600 class names): first scan 12 ms total, split into ≤4 ms slices; rescans 3.5–4.9 ms (attribute values already seen are skipped)
- Why not one big stylesheet: injecting EasyList's 13.6k generic selectors as CSS cost 43–106 ms per page plus ~19 ms per later DOM change on a 3,000-element page

### Startup: where the time goes (2026-12-15)

**How to trace startup** (works in both builds; the trace is written when
VELOCITY exits, not when the duration ends):

```bash
velocity --trace-startup --trace-startup-duration=4 \
  --trace-startup-format=json --trace-startup-owner=controller \
  --trace-startup-file=/tmp/startup.json --user-data-dir=/tmp/p <url>
```

**Release build** (`out/Release`, Dec 14 build, hidden KWin Wayland
session, `scripts/bench/page.html`), median of 8 runs: **564 ms** to first
paint, 73 MB private dirty. One trace, milestones in ms after the browser's
first trace event:

| ms | What |
|---|---|
| 10–50 | Browser main thread: VELOCITY + content setup (`PreMainMessageLoopRun` 39 ms) |
| 9 → 276 | GPU process: NVIDIA EGL init 148 ms, Vulkan (WebGPU) 90 ms, sandbox 15 ms |
| 106 | Page committed in the renderer |
| 410 | Browser's GPU channel established |
| 436 | First browser frame handed to the compositor |
| 621 | First visually non-empty paint of the page |

VELOCITY's own startup work isn't on the critical path: the page is
committed by 106 ms; the rest is the GPU process and the compositor
(Chromium/Wayland internals, not changeable without patches). Turning
WebGPU's Vulkan start-up off (`--use-webgpu-adapter=opengles`) made **no
difference** (566 vs 561 ms, 8 runs each), so WebGPU stays as it is.

**Developer build** (component build, 507 shared libraries): ~1.7–1.9 s.
Loading the libraries alone delays the first child processes by ~320 ms,
so startup work must be judged on release builds.

**Fixed: the keyring held up the first page.** OSCryptAsync fetches the
encryption key lazily, on first use, which is the cookie store loading for
the first navigation: the whole Secret Service round trip (and, with a
locked wallet, the user typing the wallet password) ran in series before
the first page. VELOCITY now starts the key fetch the moment it creates
OSCryptAsync, so it overlaps the GPU process starting. Not benchmarked on
the real desktop (hidden sessions have no keyring now, see below); in a
hidden session where the keyring answered slowly the developer build was
~290 ms faster without it (1675 vs 1962 ms, 7 runs each).

**Benchmark harness fix:** hidden sessions now use a private D-Bus with no
activatable services (`scripts/lib/hidden-session-bus.conf`) and don't
inherit `WAYLAND_DISPLAY`. Before, a test run could start the user's KDE
Wallet service, whose password prompt appeared **on the real desktop**,
and runs where nobody answered it never painted ("NA").

## Background tabs: what freezing and suspending save (2026-12-15)

`scripts/e2e/run.sh bench_tabs` (hidden KWin session, developer build):
8 background tabs, each a different site (own renderer) with ~15k DOM
nodes, ~20 MB of JS data, a canvas and a 100 ms timer. Whole process tree,
private dirty memory; CPU = % of one core over 10 s.

| State | Memory | CPU |
|---|---|---|
| 8 tabs running | 795–845 MB | 2–3% |
| Frozen (Custom profile, after 1 min) | 760–784 MB | 0–7% |
| Suspended ("Suspend background tabs") | 219 MB | 0% |

- Suspending frees **72%** (795 → 219 MB); the tabs reload when clicked.
- Freezing saved 35–60 MB across three runs. Its CPU effect isn't
  measurable here: the pages' baseline is already only 2–3% of a core and
  the frozen readings ranged 0–7% (noise from the measuring page itself).
  A heavier page would be needed to show it.
- The process count stayed at 17 five seconds after suspending; memory
  dropped as expected, so the remaining processes are near-empty. Not yet
  investigated.
- The run also found a crash in "Suspend background tabs" (fixed).

## Known levers (not yet measured)
- **Spare renderer**: Chromium pre-starts one renderer so the
  next navigation is faster. Trading that off is a measured decision for
  Phase 3.

Planned next: Speedometer 3 / MotionMark / JetStream, compared against stock
Chromium of the same version.
