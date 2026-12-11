#!/usr/bin/env bash
# Open a bundled sample app (bundle.sh) in the headset, and the shared space with it when it isn't
# up: samples/run.sh NAME. It runs on the Frame, with SteamVR on. The shared space it starts
# goes when the app does.
#
#   samples/run.sh HelloWorld             opens it (a second time: closes and opens it again)
#   samples/run.sh HelloWorld close       closes it
#   samples/run.sh HelloWorld menu        puts it in the desktop's menu, SteamVR's dashboard's list
#                                         of programs, and Frametop's menu where that's installed
#   samples/run.sh HelloWorld menu-remove takes it out again
#
# What it says goes to the journal: journalctl --user -t framespace-sample
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/.." && pwd)
name=${1:?usage: run.sh NAME [open|close|menu|menu-remove]}
[[ $name =~ ^[A-Za-z][A-Za-z0-9]*$ && -d $here/$name ]] || { echo "run.sh: no sample called $name in $here" >&2; exit 2; }
export XDG_RUNTIME_DIR=/run/user/$(id -u)   # the desktop's apps have one of their own
export DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
unit=framespace-sample-$name
app=$here/$name/.build/bundle/$name
space=$root/runtime/build/framespace
entry=$HOME/.local/share/applications/framespace-sample-$name.desktop

fail() {
  echo "run.sh: $*" >&2
  notify-send -a FrameSpace "$name didn't open" "$*" 2>/dev/null || true
  exit 1
}
up() { grep -q ' @framespace_app$' /proc/net/unix; }

case ${2:-open} in
  open)
    [ -x "$app" ] || fail "It isn't built: run samples/bundle.sh samples/$name"
    [ -x "$space" ] || fail "The shared space isn't built (runtime/build.sh)"
    pgrep -x vrserver >/dev/null || fail "SteamVR isn't running"
    systemctl --user stop "$unit" 2>/dev/null || true
    systemd-run --user --quiet --collect --unit "$unit" -p SyslogIdentifier=framespace-sample "$here/run.sh" "$name" serve ;;
  close)
    systemctl --user stop "$unit" ;;
  serve)   # in its unit
    mine=0
    end() {
      [ -z "${pid:-}" ] || kill "$pid" 2>/dev/null || true
      [ "$mine" = 0 ] || python3 -I "$here/say.py" quit 2>/dev/null || true
    }
    trap end EXIT
    trap 'exit 0' TERM INT
    if ! up; then
      # over Frametop's panels (5-22), so that one in front doesn't hide the app, and sharp enough to read
      trace=$XDG_RUNTIME_DIR/frametop-space/trace   # for tools/anchor.py; the one before is kept too
      mkdir -p -m 700 "${trace%/*}"
      [[ -f $trace ]] && mv "$trace" "$trace.before"
      "$space" --order 23 --side 2048 --status 5 --trace "$trace" &
      mine=1
      for _ in $(seq 40); do up && break; sleep 0.5; done
      up || fail "The shared space didn't start: journalctl --user -t framespace-sample"
    fi
    stdbuf -oL "$app" &   # a line at a time, so that the journal has when it was said
    pid=$!
    wait "$pid" ;;
  menu)
    mkdir -p "${entry%/*}"
    sed -e "s|@RUN@|$here/run.sh|" "$here/$name/menu.desktop" > "$entry"
    echo "in the menu: $(sed -n 's/^Name=//p' "$entry")" ;;
  menu-remove)
    rm -f "$entry" ;;
  *) echo "usage: $0 NAME [open|close|menu|menu-remove]" >&2; exit 2 ;;
esac
