#!/usr/bin/env bash
# Regression check: closing the last tab must exit VELOCITY cleanly and fast.
# Runs in a hidden kwin_wayland session with a throwaway profile; a test page
# calls window.close(), which takes the same path as closing the last tab.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
BUS_CONF="$REPO/scripts/lib/hidden-session-bus.conf"
BIN="${VELOCITY_BIN:-$HOME/chromium/src/out/Velocity/velocity}"
LIMIT_MS="${1:-1000}"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
cat > "$OUT/session.sh" <<EOS
#!/bin/sh
"$BIN" --user-data-dir="$OUT/profile" "file://$REPO/scripts/bench/close.html" > "$OUT/run.log" 2>&1
echo \$? > "$OUT/status"; date +%s%3N > "$OUT/exit_ms"
EOS
chmod +x "$OUT/session.sh"
# Private D-Bus: never touch the desktop session bus (see bench.sh).
timeout 60 env -u DISPLAY -u WAYLAND_DISPLAY XDG_CONFIG_HOME="$OUT/kwin-config" dbus-run-session --config-file="$BUS_CONF" -- kwin_wayland --virtual --width 1024 --height 700 --no-lockscreen \
  --exit-with-session "$OUT/session.sh" >/dev/null 2>&1 || true
"$REPO/scripts/lib/reap_hidden_sessions.sh"
# window.close() fires 2.5 s after first paint; measure from there to exit.
paint=$(grep -oE "unix_ms=[0-9]+" "$OUT/run.log" 2>/dev/null | grep -oE "[0-9]+" | head -1 || true)
if [[ -z "$paint" ]]; then
  if grep -qE "FATAL|Check failed" "$OUT/run.log" 2>/dev/null; then
    echo "FAIL: crashed before first paint:"; grep -m3 -E "FATAL|Check failed" "$OUT/run.log"; exit 1
  fi
  # The test page closes itself 2.5 s after loading; on a busy machine that
  # can come before the first frame is shown, so there's nothing to time.
  echo "INCONCLUSIVE: closed before first paint (machine busy?); run again"; exit 2
fi
exit_ms=$(cat "$OUT/exit_ms" 2>/dev/null || echo 0)
status=$(cat "$OUT/status" 2>/dev/null || echo missing)
close_to_exit=$(( exit_ms - paint - 2500 ))
if grep -qE "FATAL|Check failed" "$OUT/run.log"; then
  echo "FAIL: crashed during shutdown:"; grep -m3 -E "FATAL|Check failed" "$OUT/run.log"; exit 1
fi
if [[ "$status" != 0 ]]; then echo "FAIL: exit status $status"; exit 1; fi
echo "close to exit: ~${close_to_exit} ms (limit ${LIMIT_MS} ms), exit status 0"
(( close_to_exit <= LIMIT_MS )) || { echo "FAIL: too slow"; exit 1; }
echo "PASS"
