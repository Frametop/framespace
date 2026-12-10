#!/usr/bin/env bash
# Gets the sources of Apple's "Hello World" sample for visionOS
# (https://developer.apple.com/documentation/visionos/world), from a mirror of it at a pinned
# commit, into Apple/ here. They aren't part of Frametop: Apple/LICENSE.txt is their license, and
# .gitignore leaves the folder out. What it changes in them, so they build without Xcode:
#   - the #Preview blocks go: a macro only Xcode has
#   - the cloudy Earth's 4K textures stay behind (50 MB): only the Solar System uses them, and
#     that takes a full immersive space, which the shared space doesn't have
set -euo pipefail
repo=https://github.com/XRealityZone/Apple_HelloWord
commit=c0234c6c1c2c22ea40eb6c65f8641028130c4142
cd "$(dirname "${BASH_SOURCE[0]}")"
[ "$(cat Apple/.commit 2>/dev/null)" = "$commit" ] && exit 0

tmp=$(mktemp -d .fetch.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
git -C "$tmp" init -q
git -C "$tmp" fetch -q --depth 1 "$repo" "$commit"
git -C "$tmp" checkout -q FETCH_HEAD

rm -rf Apple
mkdir Apple
cp "$tmp/LICENSE.txt" Apple/
cp -r "$tmp/World" Apple/World
cp -r "$tmp/Packages/WorldAssets/Sources/WorldAssets" Apple/WorldAssets
rm -f Apple/WorldAssets/WorldAssets.rkassets/{earthClouds_opacity,M_earth_baseColor,M_earth_clouds_normal,M_earth_normal}.png \
  Apple/WorldAssets/WorldAssets.rkassets/Moon/M_earth_baseColor_combined.jpg
# a #Preview at the start of a line, to the } that closes it at the start of one
find Apple -name '*.swift' -exec sed -i '/^#Preview/,/^}/d' {} +
echo "$commit" > Apple/.commit
