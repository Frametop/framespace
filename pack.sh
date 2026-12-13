#!/usr/bin/env bash
# Make a FrameSpace to install: build/FrameSpace/ and build/FrameSpace-VERSION.tar.gz, with the
# server, the launcher, install.sh and the bundled samples that have a menu entry.
#
#   ./pack.sh [SAMPLE...]   those samples (default: every bundled one with a menu.desktop)
#
# It packs what's built already and builds nothing: runtime/build.sh and samples/bundle.sh
# samples/NAME come first. On the Frame, unpack it and run its install.sh (install/README.md).
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
cd "$root"
[ -x runtime/build/framespace ] || { echo "pack.sh: runtime/build/framespace isn't built (runtime/build.sh)" >&2; exit 1; }
samples=("$@")
if [ ${#samples[@]} -eq 0 ]; then
  for entry in samples/*/menu.desktop; do
    name=$(basename "$(dirname "$entry")")
    [ ! -x "samples/$name/.build/bundle/$name" ] || samples+=("$name")
  done
fi
version=$(git describe --always --dirty 2>/dev/null || echo unknown)
out=build/FrameSpace
rm -rf "$out"
mkdir -p "$out/bin" "$out/apps"
cp runtime/build/framespace runtime/framespace-open runtime/grips.py "$out/bin/"
cp -r runtime/build/actions "$out/bin/"
declare -A libraries=()
for name in "${samples[@]}"; do
  bundle=samples/$name/.build/bundle
  [ -x "$bundle/$name" ] || { echo "pack.sh: samples/$name isn't bundled (samples/bundle.sh samples/$name)" >&2; exit 1; }
  dest=$out/apps/$name
  cp -r "$bundle" "$dest"
  if [[ $name == HelloWorld ]]; then cp samples/HelloWorld/Apple/LICENSE.txt "$dest/"; fi
  # Each bundle still resolves $ORIGIN/lib on its own. Tar and cp -a keep
  # hard links inside this pack. Never link back to a developer's build.
  for lib in "$dest"/lib/*; do
    [[ -f $lib && ! -L $lib ]] || continue
    base=${lib##*/}
    first=${libraries[$base]:-}
    if [[ -z $first ]]; then
      libraries[$base]=$lib
    elif cmp -s "$first" "$lib"; then
      ln -f "$first" "$lib"
    fi
  done
  [ ! -f "samples/$name/menu.desktop" ] || cp "samples/$name/menu.desktop" "$out/apps/$name/"
done
cp install/stop.sh install/install.sh install/uninstall.sh install/README.md LICENSE "$out/"
echo "$version" > "$out/VERSION"
tar -C build -czf "build/FrameSpace-$version.tar.gz" FrameSpace
echo "packed build/FrameSpace-$version.tar.gz ($(du -sh "$out" | cut -f1)): ${samples[*]:-no apps}"
