#!/usr/bin/env bash
# Optimized release build into ~/chromium/src/out/Release.
# Runs inside a systemd scope with a memory cap and low CPU priority, so a
# heavy ThinLTO link can never freeze the desktop: if it would exceed the cap,
# the build is stopped, not your apps.
#   scripts/build_release.sh [targets...]   (default: velocity velocity_unittests)
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="${VELOCITY_CHROMIUM_ROOT:-$HOME/chromium}"
MEM_MAX="${VELOCITY_BUILD_MEM_MAX:-20G}"
export PATH="$ROOT/depot_tools:$PATH"
cd "$ROOT/src"
mkdir -p out/Release
if ! cmp -s "$REPO/engine/args.release.gn" out/Release/args.gn; then
  cp "$REPO/engine/args.release.gn" out/Release/args.gn
  gn gen out/Release
fi
(( $# )) || set -- velocity velocity_unittests
exec systemd-run --user --scope --quiet \
  -p MemoryMax="$MEM_MAX" -p MemorySwapMax=0 -p CPUWeight=20 \
  nice -n 10 autoninja -C out/Release "$@"
