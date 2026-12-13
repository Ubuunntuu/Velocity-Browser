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

## Known levers (not yet measured)

- **Release build.** The developer build loads 484 shared libraries and runs
  DCHECKs everywhere. Dynamic linking itself measured small (~145 M cycles,
  roughly 40–50 ms per process), but DCHECKs and the lack of ThinLTO/PGO
  are not free. Needs a separate `out/Release` (full rebuild) and a
  before/after run here.
- **Spare renderer**: Chromium pre-starts one renderer so the
  next navigation is faster. Trading that off is a measured decision for
  Phase 3.
- **Startup tracing:** `--trace-startup` writes no file in this embedder yet,
  so there is no per-phase breakdown of the 1.47 s.

Planned next: Speedometer 3 / MotionMark / JetStream, compared against stock
Chromium of the same version.
