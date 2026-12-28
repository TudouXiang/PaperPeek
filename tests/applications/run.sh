#!/bin/bash
# Run in a disposable container without host display, bus, profile, or network.
set -euo pipefail
if [[ $# -lt 1 || $# -gt 2 || ! -f "$1" || ( $# -eq 2 && "$2" != --motion ) ]]; then
    echo 'Usage: bash /suite/run.sh /package.tar.gz [--motion]' >&2
    exit 2
fi
if [[ ! -f /.dockerenv || -n "${DISPLAY:-}" || -n "${WAYLAND_DISPLAY:-}" || -n "${DBUS_SESSION_BUS_ADDRESS:-}" || -e /tmp/.X11-unix/X92 ]]; then
    echo 'Use the isolated test container with no display, home or D-Bus mounts' >&2
    exit 1
fi
if [[ -n "$(find /sys/class/net -mindepth 1 ! -name lo -print -quit)" ]]; then
    echo 'The application test requires --network=none.' >&2
    exit 1
fi
export HOME=/tmp/peek-apps XDG_RUNTIME_DIR=/tmp/peek-runtime LANG=C.UTF-8 XDG_SESSION_TYPE=x11
export XDG_CONFIG_HOME="$HOME/.config" GDK_BACKEND=x11 GTK_A11Y=none NO_AT_BRIDGE=1
export LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=2 SDL_RENDER_DRIVER=software SDL_VIDEODRIVER=x11
export PAPERPEEK_TEST_DISPLAY=applications
if [[ "${2:-}" == --motion ]]; then export PAPERPEEK_MOTION_ONLY=1; fi
mkdir -m 700 "$HOME" "$XDG_RUNTIME_DIR"
cd "$HOME"
ulimit -c 0
sha256sum "$1"
dpkg-query -W firefox-esr ffmpeg pcmanfm xterm xserver-common
mkdir -p "$XDG_CONFIG_HOME" PeekFiles browser
for i in {1..80}; do touch "PeekFiles/Example-$i.txt"; done
cat > browser/user.js <<'PREFS'
user_pref("browser.shell.checkDefaultBrowser", false);
user_pref("browser.aboutwelcome.enabled", false);
user_pref("browser.startup.homepage_override.mstone", "ignore");
user_pref("browser.startup.page", 0);
user_pref("datareporting.policy.dataSubmissionEnabled", false);
user_pref("browser.tabs.warnOnClose", false);
PREFS
cat > page.html <<'HTML'
<!DOCTYPE html><title>PeekBrowser</title>
<style>html {background:#1122dd; color:white;}</style><body>Local test page
<script>let blue=true;setInterval(()=>{blue=!blue;document.documentElement.style.backgroundColor=blue?'#1122dd':'#11dd22';},500)</script>
HTML
ffmpeg -hide_banner -loglevel error -threads 1 \
    -f lavfi -i 'color=c=blue:s=640x360:r=20:d=0.5'  \
    -f lavfi -i 'color=c=green:s=640x360:r=20:d=0.5' -filter_complex '[0:v][1:v]concat=n=2:v=1:a=0'  \
    -c:v mpeg4 -threads 1 sample.mp4
# Extract only the test executable, never any user's application data.
tar -xzf "$1" PaperPeek/bin/paperpeek
export DISPLAY=:92
Xvfb "$DISPLAY" -screen 0 1920x1080x24 -nolisten tcp -ac >display.log 2>&1 &
for i in {1..50}; do if xwininfo -root >/dev/null 2>&1; then break; fi; sleep .1; done
xwininfo -root >/dev/null

timeout --kill-after=3 260 dbus-run-session -- bash -euo pipefail <<'SESSION'
openbox --config-file /etc/xdg/openbox/rc.xml >openbox.log 2>&1 &
for i in {1..60}; do if xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id'; then break; fi; sleep .1; done
xcompmgr -n >compositor.log 2>&1 &
compositor=$!
sleep .35
kill -0 "$compositor"
python3 -u /suite/desktop.py
SESSION
if [[ -d /output ]]; then cp results.xml observations.json /output/; fi
