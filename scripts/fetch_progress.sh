#!/usr/bin/env bash
# Live progress bar for the Chromium fetch: disk used in ~/chromium vs. expected size.
ROOT="${VELOCITY_CHROMIUM_ROOT:-$HOME/chromium}"
TARGET_GB="${1:-42}"   # expected checkout size; adjust if it overshoots
LOG="$(cd "$(dirname "$0")/.." && pwd)/logs/bootstrap.log"
W=40
prev=0; prev_t=$(date +%s)
while true; do
  kb=$(du -sk "$ROOT" 2>/dev/null | cut -f1); kb=${kb:-0}
  now=$(date +%s)
  gb=$(awk "BEGIN{printf \"%.1f\", $kb/1048576}")
  pct=$(awk "BEGIN{p=100*$kb/($TARGET_GB*1048576); if(p>100)p=100; printf \"%d\", p}")
  rate=$(awk "BEGIN{d=$now-$prev_t; if(d<1)d=1; printf \"%.1f\", ($kb-$prev)/1024/d}")
  eta=$(awk "BEGIN{r=($kb-$prev)/($now-$prev_t+0.001); left=$TARGET_GB*1048576-$kb; if(r<=0||left<=0){print \"--\"} else {s=left/r; printf \"%dh%02dm\", s/3600, (s%3600)/60}}")
  fill=$((pct*W/100))
  bar=$(printf '%*s' "$fill" '' | tr ' ' '#')$(printf '%*s' $((W-fill)) '' | tr ' ' '-')
  stage=$(tail -c 2000 "$LOG" 2>/dev/null | tr '\r' '\n' | grep -v '^\s*$' | tail -1 | cut -c1-70)
  printf '\033[2K\r[%s] %3d%%  %5s/%d GB  %6s MB/s  ETA %s\n\033[2K  %s\033[1A\r' \
    "$bar" "$pct" "$gb" "$TARGET_GB" "$rate" "$eta" "$stage"
  if grep -q '^done\.' "$LOG" 2>/dev/null; then printf '\n\nFetch finished.\n'; break; fi
  prev=$kb; prev_t=$now
  sleep 5
done
