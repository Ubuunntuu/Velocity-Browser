#!/usr/bin/env bash
# Runs inside a hidden kwin_wayland --virtual session (see ../bench.sh).
# Prints: <ms from launch to first paint> <private_dirty_mb> <total_pss_mb> <process_count>
# Private dirty = memory the browser itself wrote; stable regardless of other
# programs. PSS also counts a share of library pages, so it shifts whenever
# another process maps the same .so files.
set -u
BIN="$1"; URL="$2"; PROFILE="$3"; LOG="$4"
start_ms=$(date +%s%3N)
"$BIN" --user-data-dir="$PROFILE" ${VELOCITY_ARGS:-} "$URL" >"$LOG" 2>&1 &
pid=$!
if [[ -n "${BENCH_FIXED_WAIT:-}" ]]; then
  sleep "$BENCH_FIXED_WAIT"  # sample at a fixed time (compare builds fairly)
else
  for _ in $(seq 1 200); do  # up to 20 s
    grep -q "VELOCITY startup: first paint" "$LOG" && break
    sleep 0.1
  done
  sleep 3  # let the page settle before sampling memory
fi
descendants() {  # all processes under $1, including $1
  echo "$1"
  for c in $(cat /proc/"$1"/task/*/children 2>/dev/null); do descendants "$c"; done
}
pss_kb=0; uss_kb=0; n=0
for p in $(descendants "$pid"); do
  v=$(awk '/^Pss:/{print $2}' /proc/"$p"/smaps_rollup 2>/dev/null)
  # Private_Dirty: memory this browser wrote itself (heaps, buffers). Unlike
  # USS/PSS it does not change when other programs map the same libraries.
  u=$(awk '/^Private_Dirty:/{s+=$2} END{print s}' /proc/"$p"/smaps_rollup 2>/dev/null)
  [[ -n "$v" ]] && { pss_kb=$((pss_kb + v)); uss_kb=$((uss_kb + ${u:-0})); n=$((n + 1)); }
  if [[ -n "${BENCH_DETAIL:-}" && -n "$v" ]]; then  # per-process breakdown
    type=$(tr '\0' '\n' < /proc/"$p"/cmdline | grep -oE -- '--type=[a-z-]+' | head -1)
    echo "detail $(( ${u:-0} / 1024 )) MB private-dirty  $((v / 1024)) MB PSS  ${type:---type=browser}"
  fi
done
paint_ms=$(grep -oE "unix_ms=[0-9]+" "$LOG" | grep -oE "[0-9]+" | head -1)
ms=$([[ -n "$paint_ms" ]] && echo $((paint_ms - start_ms)) || echo NA)
echo "${ms:-NA} $((uss_kb / 1024)) $((pss_kb / 1024)) $n"
kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
