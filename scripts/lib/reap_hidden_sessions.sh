#!/usr/bin/env bash
# Stops helpers left behind by finished hidden test sessions. A
# `dbus-run-session` bus lives at /tmp/dbus-XXXX and its socket is removed
# when the session ends, but D-Bus-activated services (ksecretd, kwalletd6,
# xdg-desktop-portal...) get re-parented to systemd and keep running, ~200 MB
# per session. Only processes whose bus is such a /tmp socket that no longer
# exists are touched; the desktop's own bus is /run/user/<uid>/bus.
for pid in $(pgrep -u "$(id -u)" .); do
  [[ $pid == "$$" ]] && continue
  addr=$( { tr '\0' '\n' < "/proc/$pid/environ"; } 2>/dev/null |
         sed -n 's/^DBUS_SESSION_BUS_ADDRESS=unix:path=\(\/tmp\/dbus-[A-Za-z0-9]*\).*/\1/p')
  [[ -n $addr && ! -S $addr ]] && kill "$pid" 2>/dev/null
done
exit 0
