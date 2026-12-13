# Building VELOCITY

Requirements: Linux x86_64, ≥ 150 GB free disk, ≥ 16 GB RAM (32 GB recommended).

## 1. One-time bootstrap (fetches ~40 GB, takes hours)

```bash
scripts/bootstrap_chromium.sh
```

This script:
1. Clones depot_tools to `$VELOCITY_CHROMIUM_ROOT/depot_tools` (default `~/chromium`).
2. Runs `fetch --nohooks --no-history chromium`.
3. Checks out the pinned tag from `CHROMIUM_VERSION`.
4. Runs `build/install-build-deps.sh` (needs sudo; on Fedora it uses dnf) and `gclient runhooks`.
5. Symlinks `engine/` to `src/velocity`.
6. Writes `out/Velocity/args.gn` from `engine/args.gn`.

## 2. Build

```bash
scripts/build.sh            # autoninja -C out/Velocity velocity
```

## 3. Run

```bash
~/chromium/src/out/Velocity/velocity https://example.org
```

Wayland is used automatically (`--ozone-platform-hint=auto` is the default on current Chromium).
