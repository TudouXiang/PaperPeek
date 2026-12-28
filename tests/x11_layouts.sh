#!/bin/bash
# Only configure monitors on a new private X server. Never target a host DISPLAY.
set -euo pipefail
if [[ $# -ne 2 || ! -x "$1" || ! -x "$2" ]]; then
    echo 'Usage: bash tests/x11_layouts.sh path/to/x11_tests path/to/paperpeek' >&2
    exit 2
fi
unset DISPLAY WAYLAND_DISPLAY XAUTHORITY
export LC_ALL=C
export PAPERPEEK_TEST_DISPLAY=isolated
for size in 3840x1080 1920x2160; do
    xvfb-run -a -s "-screen 0 ${size}x24 -nolisten tcp -noreset" bash -euo pipefail -s -- "$size" "$1" "$2" <<'LAYOUT'
size=$1
driver=$2
binary=$3
[[ -n "$DISPLAY" && -f "$XAUTHORITY" ]]
if [[ "$size" == 3840x1080 ]]; then
    xrandr --setmonitor Left 1920/508x1080/286+0+0 screen
    xrandr --setmonitor Right 1920/338x1080/190+1920+0 none
    positions=(left right across)
else
    xrandr --setmonitor Top 1920/508x1080/286+0+0 screen
    xrandr --setmonitor Bottom 1920/338x1080/190+0+1080 none
    positions=(stacked)
fi
monitors=$(xrandr --listactivemonitors)
echo "$monitors"
[[ "$monitors" == 'Monitors: 2'* ]]
for dpi in 96 120 144; do
    printf 'Xft.dpi: %d\n' "$dpi" | xrdb -nocpp -load -
    for pos in "${positions[@]}"; do
        "$driver" "$binary" --layout "$pos" "$dpi"
        echo "Passed $pos at $dpi DPI"
    done
done
LAYOUT
done
