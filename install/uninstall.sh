#!/usr/bin/env bash
# Take FrameSpace away again: the apps it has open, its menu entries, and the folder this script is
# in (the prefix install.sh put it in).
#
#   ./uninstall.sh
set -euo pipefail
prefix=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
[ -f "$prefix/VERSION" ] && [ -f "$prefix/menu-entries" ] ||
  { echo "uninstall.sh: $prefix is no installed FrameSpace" >&2; exit 1; }
. "$prefix/stop.sh"
stop_framespace_units "$prefix"
while IFS= read -r entry; do rm -f "$entry"; done < "$prefix/menu-entries"
rm -rf "$prefix/bin" "$prefix/apps"
rm -f "$prefix/VERSION" "$prefix/LICENSE" "$prefix/README.md" "$prefix/menu-entries" "$prefix/uninstall.sh" "$prefix/stop.sh"
rmdir "$prefix" 2>/dev/null || echo "uninstall.sh: left $prefix, which has other things in it"
echo "FrameSpace is uninstalled"
