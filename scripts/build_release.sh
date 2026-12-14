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
# The official PGO profile for this Chromium branch (~90 MB download from
# Google's public chromium-optimization-profiles bucket, once per branch).
if ! python3 tools/update_pgo_profiles.py --target=linux get_profile_path \
     >/dev/null 2>&1; then
  python3 tools/update_pgo_profiles.py --target=linux update \
    --gs-url-base=chromium-optimization-profiles/pgo_profiles
fi
# V8's own profile for its built-in functions (~18 MB, same official set).
if [[ ! -s v8/tools/builtins-pgo/profiles/x64.profile ]]; then
  python3 v8/tools/builtins-pgo/download_profiles.py download \
    --depot-tools "$ROOT/depot_tools" --check-v8-revision --quiet
fi
if ! cmp -s "$REPO/engine/args.release.gn" out/Release/args.gn; then
  cp "$REPO/engine/args.release.gn" out/Release/args.gn
  gn gen out/Release
fi
(( $# )) || set -- velocity velocity_unittests
exec systemd-run --user --scope --quiet \
  -p MemoryMax="$MEM_MAX" -p MemorySwapMax=0 -p CPUWeight=20 \
  nice -n 10 autoninja -C out/Release "$@"
