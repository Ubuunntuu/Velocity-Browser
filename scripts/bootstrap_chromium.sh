#!/usr/bin/env bash
# Fetch and configure the Chromium source tree for VELOCITY.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="${VELOCITY_CHROMIUM_ROOT:-$HOME/chromium}"
NEED_GB=150

avail_gb=$(df -BG --output=avail "$(dirname "$ROOT")" | tail -1 | tr -dc 0-9)
if (( avail_gb < NEED_GB )); then
  echo "error: ${avail_gb} GB free, need ${NEED_GB} GB" >&2; exit 1
fi

mkdir -p "$ROOT"; cd "$ROOT"
[[ -d depot_tools ]] || git clone https://chromium.googlesource.com/chromium/tools/depot_tools.git
export PATH="$ROOT/depot_tools:$PATH"

[[ -d src ]] || fetch --nohooks --no-history chromium

# Resolve the pin: if CHROMIUM_VERSION is a placeholder, pin the current Linux stable.
VER="$(tr -d '[:space:]' < "$REPO/CHROMIUM_VERSION")"
if [[ "$VER" == PIN_AT_BOOTSTRAP ]]; then
  VER="$(curl -fsS 'https://chromiumdash.appspot.com/fetch_releases?channel=Stable&platform=Linux&num=1' \
        | python3 -c 'import json,sys; print(json.load(sys.stdin)[0]["version"])')"
  echo "$VER" > "$REPO/CHROMIUM_VERSION"
  echo "pinned Chromium $VER"
fi

cd src
git fetch --depth=1 origin "refs/tags/$VER:refs/tags/$VER"
git checkout -f "tags/$VER"
gclient sync -D --no-history --with_branch_heads --with_tags --nohooks

./build/install-build-deps.sh --no-prompt --no-chromeos-fonts || \
  echo "warning: install-build-deps failed; install missing -devel packages manually" >&2
gclient runhooks

ln -sfn "$REPO/engine" velocity
mkdir -p out/Velocity
cp "$REPO/engine/args.gn" out/Velocity/args.gn
gn gen out/Velocity
echo "done. build with: $REPO/scripts/build.sh"
