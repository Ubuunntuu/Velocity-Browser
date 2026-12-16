#!/usr/bin/env bash
# Startup + memory benchmark. Runs VELOCITY N times in a hidden KWin Wayland
# session (nothing appears on screen) with a throwaway profile each run.
#   scripts/bench.sh [runs] [url]
# Reports median time from launch to the first tab's first paint,
# and median private dirty memory and PSS of the whole process tree.
# Set BENCH_DETAIL=1 for a per-process breakdown.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${VELOCITY_BIN:-$HOME/chromium/src/out/Velocity/velocity}"
RUNS="${1:-7}"
BUS_CONF="$REPO/scripts/lib/hidden-session-bus.conf"
URL="${2:-file://$REPO/scripts/bench/page.html}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

echo "binary: $BIN"
echo "page:   $URL"
echo "runs:   $RUNS (first run discarded as cold-cache warmup)"
ms_list=(); uss_list=(); pss_list=()
for i in $(seq 0 "$RUNS"); do
  profile="$OUT/profile$i"; mkdir -p "$profile"
  # kwin splits the session command on spaces (the repo path has one), so
  # launch through a generated wrapper whose own path has no spaces.
  launcher="$OUT/launch$i.sh"
  printf '#!/bin/sh\nexec %q %q %q %q %q > %q\n' \
    "$REPO/scripts/bench/session.sh" "$BIN" "$URL" "$profile" \
    "$OUT/run$i.log" "$OUT/result$i" > "$launcher"
  chmod +x "$launcher"
  # Private D-Bus: the hidden KWin must never touch the desktop session bus
  # (it would register, then on exit deactivate, the real KWin shortcuts
  # such as Alt+Tab).
  timeout 90 env -u DISPLAY -u WAYLAND_DISPLAY XDG_CONFIG_HOME="$OUT/kwin-config" dbus-run-session --config-file="$BUS_CONF" -- kwin_wayland --virtual --width 1280 --height 800 --no-lockscreen \
    --exit-with-session "$launcher" >/dev/null 2>&1 || true
  "$REPO/scripts/lib/reap_hidden_sessions.sh"
  line=$(tail -1 "$OUT/result$i" 2>/dev/null || echo "NA 0 0 0")
  [[ -n "${BENCH_DETAIL:-}" ]] && grep '^detail' "$OUT/result$i" | sed 's/^detail/    /' || true
  read -r ms uss pss n <<<"$line"
  printf '  run %d: first paint %s ms, %s MB private dirty, %s MB PSS, %s processes\n' \
    "$i" "$ms" "$uss" "$pss" "$n"
  (( i == 0 )) && continue
  [[ "$ms" =~ ^[0-9]+$ ]] && ms_list+=("$ms") && uss_list+=("$uss") && pss_list+=("$pss")
done
median() { printf '%s\n' "$@" | sort -n | awk '{a[NR]=$1} END{print (NR%2)?a[(NR+1)/2]:int((a[NR/2]+a[NR/2+1])/2)}'; }
echo "median first paint: $(median "${ms_list[@]}") ms"
echo "median memory:      $(median "${uss_list[@]}") MB private dirty, $(median "${pss_list[@]}") MB PSS"
