#!/usr/bin/env bash
# Open a bundled sample app (bundle.sh) in the headset, and the shared space with it when it isn't
# up: samples/run.sh NAME. It runs on the Frame, with SteamVR on (../runtime/framespace-open, which
# does the opening).
#
#   samples/run.sh HelloWorld             opens it (a second time: closes and opens it again)
#   samples/run.sh HelloWorld close       closes it
#   samples/run.sh HelloWorld menu        puts it in the desktop's menu, SteamVR's dashboard's list
#                                         of programs, and Frametop's menu where that's installed
#   samples/run.sh HelloWorld menu-remove takes it out again
#
# What it says goes to the journal: journalctl --user -t framespace-app
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
name=${1:?usage: run.sh NAME [open|close|menu|menu-remove]}
[[ $name =~ ^[A-Za-z][A-Za-z0-9]*$ && -d $here/$name ]] || { echo "run.sh: no sample called $name in $here" >&2; exit 2; }
app=$here/$name/.build/bundle/$name
entry=$HOME/.local/share/applications/framespace-sample-$name.desktop

case ${2:-open} in
  open)
    [ -x "$app" ] || { echo "run.sh: it isn't built: samples/bundle.sh samples/$name" >&2; exit 1; }
    exec "$here/../runtime/framespace-open" "$app" open ;;
  close)
    exec "$here/../runtime/framespace-open" "$app" close ;;
  menu)
    mkdir -p "${entry%/*}"
    sed -e "s|@RUN@|$here/run.sh|" "$here/$name/menu.desktop" > "$entry"
    echo "in the menu: $(sed -n 's/^Name=//p' "$entry")" ;;
  menu-remove)
    rm -f "$entry" ;;
  *) echo "usage: $0 NAME [open|close|menu|menu-remove]" >&2; exit 2 ;;
esac
