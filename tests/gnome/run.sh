#!/bin/bash
# Only ever use a fresh container, a private bus, and our own Xvfb/Wayland sockets.
set -euo pipefail
if [[ ! -f /.dockerenv || -n "${DISPLAY:-}" || -n "${WAYLAND_DISPLAY:-}" || -n "${DBUS_SESSION_BUS_ADDRESS:-}" ||
      -S /tmp/.X11-unix/X97 || -d /tmp/run-peek ]]; then
    echo 'Use a disposable Docker container without host display or bus mounts' >&2
    exit 1
fi
export XDG_RUNTIME_DIR=/tmp/run-peek LANG=C.UTF-8 XDG_SESSION_TYPE=wayland
export XDG_CURRENT_DESKTOP=GNOME XDG_SESSION_DESKTOP=gnome XDG_SESSION_CLASS=user
export GSETTINGS_BACKEND=keyfile LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe LP_NUM_THREADS=2
export MUTTER_DEBUG_DUMMY_MODE_SPECS=1280x840 MUTTER_DEBUG_DUMMY_MONITOR_SCALES=1
export NO_AT_BRIDGE=1 GTK_A11Y=none PAPERPEEK_TEST_DISPLAY=nested
mkdir -m 700 "$XDG_RUNTIME_DIR"
cd "$XDG_RUNTIME_DIR"
export HOME="$PWD"
export DISPLAY=:97
ulimit -c 0
gnome-shell --version
uuid=paperpeek@tudouxiang.github.io
archive="$uuid.shell-extension.zip"
if [[ -n "${1:-}" ]]; then
    cp -- "$1" "$archive"
else
    sh /source/scripts/pack-gnome.sh "$PWD"
fi
gnome-extensions install "$archive"
export PAPERPEEK_SCHEMAS="$HOME/.local/share/gnome-shell/extensions/$uuid/schemas"
gsettings set org.gnome.shell welcome-dialog-last-shown-version '99.0'
gsettings set org.gnome.desktop.interface enable-animations false
gsettings set org.gnome.shell enabled-extensions "['$uuid']"
Xvfb "$DISPLAY" -screen 0 1400x1000x24 -nolisten tcp -ac >xvfb.log 2>&1 &
xpid=$!
trap 'cat xvfb.log shell.log app.log 2>/dev/null || true' ERR
for i in {1..50}; do
    if xwininfo -root >/dev/null 2>&1; then break; fi
    sleep .1
done
kill -0 "$xpid"
timeout --kill-after=3 100 dbus-run-session -- bash -euo pipefail <<'SESSION'
export DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"
gnome-shell --sm-disable --nested --wayland --no-x11 --wayland-display=paperpeek >shell.log 2>&1 &
shellpid=$!
for i in {1..100}; do
    if [[ -S "$XDG_RUNTIME_DIR/paperpeek" ]]; then break; fi
    kill -0 "$shellpid"
    sleep .2
done
export WAYLAND_DISPLAY=paperpeek
dbus-update-activation-environment DISPLAY WAYLAND_DISPLAY XDG_RUNTIME_DIR XDG_CURRENT_DESKTOP GSETTINGS_BACKEND GTK_A11Y DBUS_SYSTEM_BUS_ADDRESS
gdbus wait --session --timeout 20 org.gnome.Shell
sleep 2
gnome-extensions info paperpeek@tudouxiang.github.io | grep 'State: ACTIVE'
xdotool windowfocus "$(xwininfo -root -tree | awk '/"gnome-shell"/{print $1;exit}')"
xdotool key Escape
sleep .4
GDK_BACKEND=wayland python3 /source/tests/gnome/fixture.py >app.log 2>&1 &
client=$!
for i in {1..100}; do
    if [[ -f ready ]]; then break; fi
    kill -0 "$client"
    sleep .1
done
test -f ready
sleep .8
python3 /source/tests/gnome/interaction.py
kill -0 "$shellpid"
if grep -Ei 'JS ERROR|TypeError|GLSL.*error|@file:.*paperpeek|Gjs-CRITICAL' shell.log; then exit 1; fi
kill "$client" "$shellpid"
SESSION
kill "$xpid"
sha256sum "$archive"
if [[ -d /output ]]; then cp "$archive" results.xml /output/; fi
