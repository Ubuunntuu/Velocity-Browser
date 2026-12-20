#!/usr/bin/env bash
# New-tab flash check (see newtab_flash.py). Needs X11 (Xwayland) in the
# hidden session, so it has its own runner instead of run.sh.
set -u
DIR="$(cd "$(dirname "$0")" && pwd)"
BUS_CONF="$DIR/../lib/hidden-session-bus.conf"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
status=0
for run in "gradient:5" "default" "color:3" "gradient:5 ntp" "default ntp"; do
  bg="$run"
  cat > "$OUT/session.sh" <<EOS
#!/bin/sh
python3 -I "$DIR/newtab_flash.py" $run > "$OUT/result.txt" 2>&1; echo \$? > "$OUT/status"
EOS
  chmod +x "$OUT/session.sh"
  rm -f "$OUT/status" "$OUT/result.txt"
  timeout 180 env -u DISPLAY -u WAYLAND_DISPLAY XDG_CONFIG_HOME="$OUT/kwin-config" \
    dbus-run-session --config-file="$BUS_CONF" -- kwin_wayland --virtual --xwayland \
    --width 1280 --height 800 --no-lockscreen --exit-with-session "$OUT/session.sh" \
    >/dev/null 2>&1 || true
  "$DIR/../lib/reap_hidden_sessions.sh"
  grep -E '^(PASS|FAIL)' "$OUT/result.txt" 2>/dev/null || { echo "FAIL  no result ($bg)"; cat "$OUT/result.txt" 2>/dev/null; }
  [ "$(cat "$OUT/status" 2>/dev/null || echo 1)" = 0 ] || status=1
done
exit $status
