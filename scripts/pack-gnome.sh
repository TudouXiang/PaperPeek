#!/bin/sh
# Run with GNOME 48's gnome-extensions CLI. Keep the ZIP usable by install.
set -eu
root=$(CDPATH='' cd -- "$(dirname "$0")/.." && pwd)
out=${1:-"$root/dist"}
mkdir -p "$out"
glib-compile-schemas --strict --dry-run "$root/gnome/schemas"
gnome-extensions pack --force --extra-source=fold.js --extra-source=paper.js \
    --schema=schemas/org.gnome.shell.extensions.paperpeek.gschema.xml \
    --out-dir="$out" "$root/gnome"
