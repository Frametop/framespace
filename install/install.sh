#!/usr/bin/env bash
# Install FrameSpace from the folder this script is in (what pack.sh makes): the shared space's
# server, the launcher, and the apps that came with it, each with a menu entry.
#
#   ./install.sh [--prefix DIR] [--no-menu]
#
#   --prefix DIR   where it goes (~/.local/share/framespace). A folder that isn't a FrameSpace
#                  already, and isn't empty, is refused.
#   --no-menu      no menu entries
#
# It needs no password and changes nothing of SteamVR's or SteamOS's. Besides the prefix it writes
# only menu entries in ~/.local/share/applications (framespace-NAME.desktop), which the desktop's
# menu, SteamVR's dashboard's list of programs and Frametop's menu read. uninstall.sh, beside it in
# the prefix afterwards, takes all of it away.
set -euo pipefail
from=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
prefix=${XDG_DATA_HOME:-$HOME/.local/share}/framespace
menu=1
while [ $# -gt 0 ]; do
  case $1 in
    --prefix) prefix=${2:?--prefix DIR}; shift 2 ;;
    --no-menu) menu=0; shift ;;
    *) echo "usage: $0 [--prefix DIR] [--no-menu]" >&2; exit 2 ;;
  esac
done
[ -f "$from/VERSION" ] && [ -x "$from/bin/framespace" ] ||
  { echo "install.sh: $from is no FrameSpace pack (pack.sh makes one)" >&2; exit 1; }
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd -P)
[[ ! "$prefix" -ef "$from" ]] || { echo "install.sh: that's the pack itself" >&2; exit 2; }
if [ -n "$(ls -A "$prefix")" ] && [ ! -f "$prefix/VERSION" ]; then
  echo "install.sh: $prefix has other things in it: give an empty folder or a FrameSpace" >&2
  exit 1
fi
entries=${XDG_DATA_HOME:-$HOME/.local/share}/applications

# the one before goes first: its menu entries (an app this pack doesn't have any more), then its files
if [ -f "$prefix/menu-entries" ]; then
  . "$from/stop.sh"
  stop_framespace_units "$prefix"
  while IFS= read -r entry; do rm -f "$entry"; done < "$prefix/menu-entries"
fi
rm -rf "$prefix/bin" "$prefix/apps"
cp -a "$from/bin" "$from/apps" "$prefix/"
cp -a "$from/VERSION" "$from/LICENSE" "$from/README.md" "$from/uninstall.sh" "$from/stop.sh" "$prefix/"
: > "$prefix/menu-entries"
for app in "$prefix"/apps/*/; do
  [ -d "$app" ] || continue
  name=$(basename "$app")
  [ "$menu" = 1 ] && [ -f "$app/menu.desktop" ] || continue
  mkdir -p "$entries"
  entry=$entries/framespace-$name.desktop
  sed -e "s|^Exec=.*|Exec=\"$prefix/bin/framespace-open\" \"$prefix/apps/$name/$name\"|" "$app/menu.desktop" > "$entry"
  echo "$entry" >> "$prefix/menu-entries"
  echo "in the menu: $(sed -n 's/^Name=//p' "$entry")"
done
echo "installed FrameSpace $(cat "$prefix/VERSION") in $prefix"
echo "open an app: $prefix/bin/framespace-open $prefix/apps/NAME/NAME (with SteamVR on), or from the menu"
