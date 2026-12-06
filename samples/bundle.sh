#!/usr/bin/env bash
# Build an app (a Swift package of the shared space's SDK, such as a sample here) for release
# and put it in a folder that runs inside Frametop's image (README.md):
#   OUT/NAME              the program, which finds lib/ beside it (-rpath $ORIGIN/lib in its Package.swift)
#   OUT/lib/              the Swift runtime it links: Foundation, Dispatch and the rest that
#                         Fedora's swift-lang-runtime package installs. Frametop's image starts
#                         from the same Fedora as the SDK container, so Cairo, Pango and the
#                         C and C++ libraries are there already and don't go in.
#   OUT/NAME_NAME.resources  its bundled files (Package.swift's resources), if it has any
#
#   space/samples/bundle.sh space/samples/Viewer [OUT]     OUT defaults to PACKAGE/.build/bundle
#
# It runs in the SDK container (space/sdk/Containerfile), and starts one when run outside it, in
# the package's folder: SwiftPM leaves a .swiftpm folder where it starts, as well as in each package.
set -euo pipefail
pkg=${1:?usage: bundle.sh PACKAGE_DIR [OUT]}
pkg=$(cd "$pkg" && pwd)
out=${2:-$pkg/.build/bundle}
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)

if ! command -v swift >/dev/null; then
  case "$pkg/" in "$root"/*) ;; *) echo "bundle.sh: outside the SDK container, PACKAGE_DIR has to be inside $root" >&2; exit 2 ;; esac
  mkdir -p "$out"
  out=$(cd "$out" && pwd)
  case "$out/" in "$root"/*) ;; *) echo "bundle.sh: outside the SDK container, OUT has to be inside $root" >&2; exit 2 ;; esac
  exec podman run --rm --userns=keep-id --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$root":/src \
    -w "/src/${pkg#"$root"/}" localhost/ftspace-sdk /src/space/samples/bundle.sh "/src/${pkg#"$root"/}" "/src/${out#"$root"/}"
fi

cd "$pkg"
swift build -c release -j "${FT_BUILD_JOBS:-4}"
bin=$(swift build -c release --show-bin-path)
# the one program in it
progs=$(find "$bin" -maxdepth 1 -type f -perm -u+x ! -name '*.*' -printf '%f\n')
[ "$(printf '%s\n' "$progs" | grep -c .)" = 1 ] || { echo "bundle.sh: want one program in $bin, found: $progs" >&2; exit 1; }
name=$progs

rm -rf "$out"
mkdir -p "$out/lib"
cp "$bin/$name" "$out/"
for r in "$bin"/*.resources; do
  [ -e "$r" ] && cp -r "$r" "$out/"
done
# what it links that the Swift runtime package owns, and what those link in turn
ldd "$out/$name" | awk '$2 == "=>" && $3 ~ /^\// { print $3 }' | while read -r lib; do
  if rpm -qf --qf '%{NAME}\n' "$lib" 2>/dev/null | grep -qx 'swift-lang-runtime'; then
    cp -L "$lib" "$out/lib/"
  fi
done
echo "$out/$name ($(du -sh "$out" | cut -f1))"
