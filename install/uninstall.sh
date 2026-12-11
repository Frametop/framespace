#!/usr/bin/env bash
# Take FrameSpace away again: the apps it has open, its menu entries, and the folder this script is
# in (the prefix install.sh put it in).
#
#   ./uninstall.sh
set -euo pipefail
prefix=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -f "$prefix/VERSION" ] && [ -f "$prefix/menu-entries" ] ||
  { echo "uninstall.sh: $prefix is no installed FrameSpace" >&2; exit 1; }
# what's open from it (framespace-open's units), where there is a session to ask
if command -v systemctl >/dev/null && [ -S "/run/user/$(id -u)/bus" ]; then
  for app in "$prefix"/apps/*/; do
    [ -d "$app" ] || continue
    unit=framespace-app-$(basename "$app")
    # (only this prefix's: the same app may be open from another FrameSpace, a checkout's say)
    case $(XDG_RUNTIME_DIR=/run/user/$(id -u) systemctl --user show -p ExecStart --value "$unit" 2>/dev/null || true) in
      *"$prefix/"*) XDG_RUNTIME_DIR=/run/user/$(id -u) systemctl --user stop "$unit" 2>/dev/null || true ;;
    esac
  done
fi
while IFS= read -r entry; do rm -f "$entry"; done < "$prefix/menu-entries"
rm -rf "$prefix/bin" "$prefix/apps"
rm -f "$prefix/VERSION" "$prefix/LICENSE" "$prefix/README.md" "$prefix/menu-entries" "$prefix/uninstall.sh"
rmdir "$prefix" 2>/dev/null || echo "uninstall.sh: left $prefix, which has other things in it"
echo "FrameSpace is uninstalled"
