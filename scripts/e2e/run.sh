#!/usr/bin/env bash
# Runs an end-to-end suite in a hidden KWin session (private D-Bus, so the
# desktop's shortcuts and Alt+Tab are never touched). Needs a developer
# build: the test hook isn't compiled into release builds.
#   scripts/e2e/run.sh [suite]     (default: phase4)
# E2E_PROGRESS=<file> also copies the suite's output there as it runs
# (handy when a suite hangs and the session is killed).
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
SUITE="${1:-phase4}"
BUS_CONF="$DIR/../lib/hidden-session-bus.conf"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
cat > "$OUT/session.sh" <<EOS
#!/bin/sh
{ node "$DIR/$SUITE.mjs" 2>&1; echo \$? > "$OUT/status"; } | tee "\${E2E_PROGRESS:-/dev/null}" > "$OUT/result.txt"
EOS
chmod +x "$OUT/session.sh"
timeout 600 env -u DISPLAY -u WAYLAND_DISPLAY XDG_CONFIG_HOME="$OUT/kwin-config" dbus-run-session --config-file="$BUS_CONF" -- kwin_wayland --virtual --width 1280 \
  --height 800 --no-lockscreen --exit-with-session "$OUT/session.sh" \
  >/dev/null 2>&1 || true
"$DIR/../lib/reap_hidden_sessions.sh"
cat "$OUT/result.txt" 2>/dev/null || echo "FAIL  no result (session didn't run)"
exit "$(cat "$OUT/status" 2>/dev/null || echo 1)"
