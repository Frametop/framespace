#!/usr/bin/env bash
# Recreate the package from the pinned upstream project. No hand-edited Swift.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
commit=3ebb281e712c3191310628b96e55b008b9b31ab9
sha=ada5bd5062747289d90cc1daa41b3a947e325480638bc013ea308289034e2d32
mkdir -p build
if ! echo "$sha  build/upstream.tar.gz" | sha256sum -c --status; then
    curl -fLsS --retry 2 "https://codeload.github.com/Volorf/Dicer-VisionOS/tar.gz/$commit" -o build/download
    echo "$sha  build/download" | sha256sum -c -
    mv build/download build/upstream.tar.gz
fi
tmp=$(mktemp -d build/source.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
tar xzf build/upstream.tar.gz -C "$tmp" --strip-components=1
../../tools/port.py make "$tmp/Dicer VisionOS" build/package
for model in Body Dots{1..6}; do
    cmp "$tmp/Models/$model.usdc" "build/package/Sources/Dicer_VisionOS/Models/$model.usdc"
done
../bundle.sh build/package .build/bundle
mv .build/bundle/Dicer_VisionOS .build/bundle/Dicer
for model in Body Dots{1..6}; do
    cmp "$tmp/Models/$model.usdc" ".build/bundle/Dicer_VisionOS_Dicer_VisionOS.resources/$model.usdc"
done
cp "$tmp/LICENSE" .build/bundle/LICENSE
printf 'https://github.com/Volorf/Dicer-VisionOS/tree/%s\nSHA256 %s\n' "$commit" "$sha" > .build/bundle/UPSTREAM
