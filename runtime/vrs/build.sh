#!/usr/bin/env bash
# Lab only. SteamOS supplies glslc. Compile C++ inside the normal SDK.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/vrs
mkdir -p "$out"
if [[ -z ${FRAMESPACE_IN_SDK:-} ]]; then
    for shader in scene.vert scene.frag; do
        glslc --target-env=vulkan1.3 -O "vrs/$shader" -o "$out/$shader.spv"
    done
    for stage in vert frag; do
        { echo "constexpr uint32_t $stage[] = {"; od -An -v -tu4 "$out/scene.$stage.spv" | awk '{for(i=1;i<=NF;i++)print $i ","}'; echo "};"; } >"$out/$stage.inc"
    done
    cd ..
    runtime/build.sh
    exec scripts/in-sdk.sh runtime/vrs/build.sh
fi
commit=6802bb4733b63ed5efd3adb308a6c885ef180ea1
file=$out/headers.tar.gz
hash=9044fbb356160e43201dc2094acb44c8a906722a63a35f48fc0f051579db9bb6
if ! echo "$hash  $file" | sha256sum -c --status 2>/dev/null; then
    curl -fsSL "https://codeload.github.com/KhronosGroup/Vulkan-Headers/tar.gz/$commit" -o "$file"
    echo "$hash  $file" | sha256sum -c
fi
tar xzf "$file" -C "$out" --strip-components=1 "Vulkan-Headers-$commit/include"
. ../scripts/openvr.sh
objects=()
for f in build/*.o; do
    case "$f" in build/bench.o|build/meshgpu.o|build/foveation_pass.o) continue;; esac
    objects+=("$f")
done
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -DFRAMESPACE_VRS_LAB \
    -Ibuild/include -I"$out/include" -I"$out" $(pkg-config --cflags egl glesv2 gbm libdrm) \
    -o "$out/framespace-lab" bench.cpp meshgpu.cpp foveation_pass.cpp vrs/*.cpp "${objects[@]}" \
    $(pkg-config --libs egl glesv2 gbm) $OPENVR_LIBS -l:libvulkan.so.1 -lm
