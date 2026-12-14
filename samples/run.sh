#!/usr/bin/env bash
# Open a bundled sample app (bundle.sh) in the headset, and the shared space with it when it isn't
# up: samples/run.sh NAME. It runs on the Frame, with SteamVR on. The installed runtime's
# framespace-open does the opening when it speaks this checkout's protocol, so the sample shares a
# space with the menu's apps, and this checkout's own (../runtime/framespace-open) otherwise or
# with FRAMESPACE_OWN=1 (runtime.sh says which, and why).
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
    launcher=$("$here/runtime.sh")
    # one copy: a copy open on the other runtime's server goes first
    for other in "$here/../runtime/framespace-open" "$HOME/.local/share/framespace/bin/framespace-open"; do
      [[ $(readlink -m "$other") == $(readlink -m "$launcher") || ! -x $other ]] || "$other" "$app" close >/dev/null 2>&1 || true
    done
    exec "$launcher" "$app" open ;;
  close)
    closed=0
    for launcher in "$here/../runtime/framespace-open" "$HOME/.local/share/framespace/bin/framespace-open"; do
      [[ -x $launcher ]] && "$launcher" "$app" close 2>/dev/null && closed=1
    done
    (( closed )) || { echo "run.sh: $name isn't open" >&2; exit 1; } ;;
  menu)
    mkdir -p "${entry%/*}"
    sed -e "s|@RUN@|$here/run.sh|" "$here/$name/menu.desktop" > "$entry"
    echo "in the menu: $(sed -n 's/^Name=//p' "$entry")" ;;
  menu-remove)
    rm -f "$entry" ;;
  *) echo "usage: $0 NAME [open|close|menu|menu-remove]" >&2; exit 2 ;;
esac
