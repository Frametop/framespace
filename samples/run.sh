#!/usr/bin/env bash
# Open a bundled sample app (bundle.sh) in the headset, and the shared space with it when it isn't
# up: space/samples/run.sh NAME. It runs on the Frame, with SteamVR on. The shared space it starts
# goes when the app does.
#
#   space/samples/run.sh HelloWorld             opens it (a second time: closes and opens it again)
#   space/samples/run.sh HelloWorld close       closes it
#   space/samples/run.sh HelloWorld menu        puts it in the Frametop menu and the desktop's
#   space/samples/run.sh HelloWorld menu-remove takes it out again
#
# What it says goes to the journal: journalctl --user -t ft-sample
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
name=${1:?usage: run.sh NAME [open|close|menu|menu-remove]}
[[ $name =~ ^[A-Za-z][A-Za-z0-9]*$ && -d $here/$name ]] || { echo "run.sh: no sample called $name in $here" >&2; exit 2; }
export XDG_RUNTIME_DIR=/run/user/$(id -u)   # the desktop's apps have one of their own
export DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
unit=ft-sample-$name
app=$here/$name/.build/bundle/$name
space=$root/screens/build/ft-space
entry=$HOME/.local/share/applications/ft-sample-$name.desktop
box=$HOME/.local/share/frametop/releases/current/scripts/in-box   # the release's container: ft-space is built on its libraries

fail() {
  echo "run.sh: $*" >&2
  notify-send -a Frametop "$name didn't open" "$*" 2>/dev/null || true
  exit 1
}
up() { grep -q ' @ft_space_app$' /proc/net/unix; }

case ${2:-open} in
  open)
    [ -x "$app" ] || fail "It isn't built: run space/samples/bundle.sh space/samples/$name"
    [ -x "$space" ] || fail "The shared space isn't built (screens/build.sh)"
    [ -x "$box" ] || fail "Frametop's release isn't installed"
    pgrep -x vrserver >/dev/null || fail "SteamVR isn't running"
    systemctl --user stop "$unit" 2>/dev/null || true
    systemd-run --user --quiet --collect --unit "$unit" -p SyslogIdentifier=ft-sample "$here/run.sh" "$name" serve ;;
  close)
    systemctl --user stop "$unit" ;;
  serve)   # in its unit
    mine=0
    end() {
      [ -z "${pid:-}" ] || kill "$pid" 2>/dev/null || true
      # a signal doesn't reach a program in the container: the shared space is asked to end
      [ "$mine" = 0 ] || python3 -I "$here/say.py" quit 2>/dev/null || true
    }
    trap end EXIT
    trap 'exit 0' TERM INT
    if ! up; then
      # over the panels (5-22), so that one in front doesn't hide the app, and sharp enough to read
      trace=$XDG_RUNTIME_DIR/frametop-space/trace   # for space/anchor.py; the one before is kept too
      mkdir -p -m 700 "${trace%/*}"
      [[ -f $trace ]] && mv "$trace" "$trace.before"
      "$box" "$space" --order 23 --side 2048 --status 5 --trace "$trace" &
      mine=1
      for _ in $(seq 40); do up && break; sleep 0.5; done
      up || fail "The shared space didn't start: journalctl --user -t ft-sample"
    fi
    stdbuf -oL "$app" &   # a line at a time, so that the journal has when it was said
    pid=$!
    wait "$pid" ;;
  menu)
    mkdir -p "${entry%/*}"
    sed -e "s|@RUN@|$here/run.sh|" "$here/$name/menu.desktop" > "$entry"
    echo "in the Frametop menu and the desktop's: $(sed -n 's/^Name=//p' "$entry")" ;;
  menu-remove)
    rm -f "$entry" ;;
  *) echo "usage: $0 NAME [open|close|menu|menu-remove]" >&2; exit 2 ;;
esac
