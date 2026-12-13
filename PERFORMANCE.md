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
- **Startup** = wall-clock time from launching the binary to the first tab's
  first visually non-empty paint. VELOCITY logs the paint time
  (`startup_metrics.cc`); the script subtracts its own launch time.
  (`Process::CreationTime()` on Linux was too coarse; it reported times
  earlier than the launch.)
- **Memory** is sampled 3 s after first paint, summed over the whole
  process tree:
  - **USS** (private pages) is the primary number.
  - **PSS** is also reported, but it shares library pages with any other
    program mapping the same `.so` files. With a second VELOCITY open, PSS
    dropped from 436 MB to 317 MB without any code change.
- The first run is a discarded warm-up; the median of the rest is reported.

## Results

Hardware: Intel Core i3-10100 (4 cores / 8 threads, 3.6 GHz), 31 GB RAM, RTX 3070 (NVIDIA 620.70.06), Nobara/KDE
Wayland. Build: `out/Velocity` = component build, `is_debug=false`,
`dcheck_always_on=true` (a **developer** build, not a release build).

| Date | Change | First paint (median) | USS | PSS | Processes |
|---|---|---|---|---|---|
| 2026-12-13 | Phase 2 bookmarks (5b2c6c2) | 1472 ms¹ | 198 MB | 437 MB | 8 |
| 2026-12-13 | UI cleanup: dark chrome, vector icons, in-place tab updates | 1466 ms | 197 MB | 436 MB | 8 |

¹ Measured before the USS metric existed; USS/PSS for this row were measured
afterwards by rebuilding 5b2c6c2 and sampling both builds at a fixed 15 s
after launch.

Per-process (UI cleanup build, USS / PSS): browser 54/90 MB, GPU 50/77 MB,
renderer (page) 10/49 MB, renderer (spare) 50/98 MB, network service 26/52 MB,
zygotes 2/65 MB.

**Conclusion:** the UI cleanup made no measurable difference to startup or
memory (within run-to-run spread of ~±60 ms).

## Known levers (not yet measured)

- **Release build.** The developer build loads 484 shared libraries and runs
  DCHECKs everywhere. Dynamic linking itself measured small (~145 M cycles,
  roughly 40–50 ms per process), but DCHECKs and the lack of ThinLTO/PGO
  are not free. Needs a separate `out/Release` (full rebuild) and a
  before/after run here.
- **Spare renderer** (50 MB private): Chromium pre-starts one renderer so the
  next navigation is faster. Trading that off is a measured decision for
  Phase 3.
- **Startup tracing:** `--trace-startup` writes no file in this embedder yet,
  so there is no per-phase breakdown of the 1.47 s.

Planned next: Speedometer 3 / MotionMark / JetStream, compared against stock
Chromium of the same version.
