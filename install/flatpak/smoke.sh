#!/usr/bin/env bash
# Exercise the actual bundle with an isolated per-user Flatpak installation.
# Needs the system GNOME 51 platform, Xvfb and the Steam Frame GPU.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $# == 0 || ( $# == 1 && $1 == --dicer ) ]] || { echo "usage: $0 [--dicer]" >&2; exit 2; }
id=io.github.frametop.FrameSpaceInstaller
tmp=$(mktemp -d /tmp/framespace-check.XXXXXXXX)
trap 'rm -rf "$tmp"' EXIT
export HOME="$tmp/home" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache" XDG_CONFIG_HOME="$tmp/config"
mkdir -p "$HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_CONFIG_HOME"
(cd build/flatpak && sha256sum -c SHA256SUMS)
flatpak install --user --noninteractive --assumeyes --no-deps --bundle build/flatpak/FrameSpaceInstaller.flatpak
[[ $(flatpak info --user --show-location "$id") = "$tmp/"* ]]
exercise() {
    xvfb-run -a flatpak run --user --env=GDK_BACKEND=x11 --env=GSK_RENDERER=cairo \
      --command=python3 "$id" -B -c '
import sys
sys.path.insert(0, "/app/share/framespace-installer")
import installer as ui
assert ui.ROOT == ui.Path(sys.argv[1]) and ui.supported()
app = ui.Gtk.Application(application_id=ui.APP_ID)
assert app.register()
window = ui.Window(app)
window.present()
for action in sys.argv[2:]:
    button = next(v for v in window.get_child() if isinstance(v, ui.Gtk.Button) and v.get_label() == action)
    button.emit("clicked")
window.close()
' "$HOME/.local/share/framespace" "$@"
}
exercise 'Install runtime' 'Reinstall runtime'
root=$HOME/.local/share/framespace
cmp runtime/build/framespace "$root/bin/framespace"
cmp runtime/framespace-open "$root/bin/framespace-open"
test ! -e "$root/apps"
test ! -e "$root/sdk"
"$root/bin/framespace" --quality-test >"$tmp/quality.log"
grep 'passed' "$tmp/quality.log"
if [[ ${1:-} == --dicer ]]; then
    # Flatpak normalizes mtimes. After cmp above, use the build time for
    # the integration suite's check that the server matches its sources.
    touch -r runtime/build/framespace "$root/bin/framespace"
    PYTHONPATH=tests python3 -B - "$root/bin/framespace" <<'END'
from pathlib import Path
import sys
import unittest
import test_space_apps
import test_space_dicer

test_space_apps.SPACE = Path(sys.argv[1])
suite = unittest.defaultTestLoader.loadTestsFromTestCase(test_space_dicer.DicerTest)
result = unittest.TextTestRunner(verbosity=2).run(suite)
if result.skipped or result.testsRun < 2 or not result.wasSuccessful():
    sys.exit("Dicer checks incomplete. Build samples/Dicer/build.sh and retry.")
END
fi
exercise 'Remove runtime…' 'Remove runtime'
test ! -e "$root/bin"
echo "Runtime-only install, reinstall, native GPU checks and removal passed."
