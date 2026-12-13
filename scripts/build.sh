#!/usr/bin/env bash
set -euo pipefail
ROOT="${VELOCITY_CHROMIUM_ROOT:-$HOME/chromium}"
export PATH="$ROOT/depot_tools:$PATH"
cd "$ROOT/src"
autoninja -C out/Velocity "${@:-velocity velocity_unittests}"
