#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
QT_BIN="$HOME/.local/bin/wl-shimeji-qt"

# Start Qt companion daemon (right-click bubble menu + 50/10 focus timer + Qt config window)
if [[ -x "$QT_BIN" ]]; then
  if systemctl --user list-unit-files wl-shimeji-qt.service >/dev/null 2>&1; then
    systemctl --user start wl-shimeji-qt.service
  elif command -v systemd-run >/dev/null 2>&1; then
    systemd-run --user --quiet --unit=wl-shimeji-qt --collect \
      --setenv=WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-wayland-0}" \
      --setenv=XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}" \
      --setenv=PATH="$HOME/.local/bin:$PATH" \
      "$QT_BIN" 2>/dev/null || setsid -f "$QT_BIN" >/dev/null 2>&1 </dev/null
  else
    setsid -f "$QT_BIN" >/dev/null 2>&1 </dev/null
  fi
fi

# Summon default mascot if none running
PROTOS="$(shimejictl prototypes list 2>/dev/null || true)"
MASCOT="${1:-PixelCat}"
if echo "$PROTOS" | grep -q "$MASCOT"; then
  shimejictl mascot summon "$MASCOT"
else
  echo "未找到原型 $MASCOT，当前可用原型："
  echo "$PROTOS"
fi
