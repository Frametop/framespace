#!/usr/bin/env bash
# Build the apps' side of the shared space (space/DESIGN.md) in the build container, into
# space/sdk/build:
#   libftspace.a        the protocol (Sources/CFTSpace: ftspace.h, its shapes), C
#   libftspace_asset.a  models from files (Sources/CFTSpaceAsset: ftspace_asset.h), C++ inside, C outside
#   ft-space-view       a model file in a volume (space/demo/ft-space-view.c), on both
#   libftspace_ui.a     2D layers for windows, drawn with Cairo and Pango (Sources/CFTSpaceUI:
#                       ftspace_ui.h), and ft-space-window (space/demo/ft-space-window.c), a window
#                       through it. Only where Pango's headers are: the SDK container (Containerfile)
# and Jolt (build/jolt-build), which the Swift package's RealityKit links for collisions and physics.
# An app links libftspace.a, and libftspace_asset.a with lightusd's libraries and libstdc++
# when it loads models (the link line below). These aren't part of a Frametop release: ft-space
# (screens/build.sh) is the server, and these are what apps build against.
#
# Models are read with lightusd (Apache-2.0; USD, USDA, USDC and USDZ, and its Tydra converter
# to triangle meshes and preview-surface materials) at a pinned commit, built once into
# build/lightusd-build with CMake; cgltf (glTF and GLB, scripts/modeldeps.sh) and stb_image
# (PNG and JPEG, scripts/stb.sh) are pinned by sha256. The first build fetches and builds lightusd
# and Jolt (MIT) (a few minutes on four cores); later ones only what changed.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
"$root/scripts/sync.sh" >/dev/null
exec "$root/scripts/frame.sh" -C space/sdk 'set -e; mkdir -p build/deps
. ../../scripts/stb.sh
. ../../scripts/modeldeps.sh
. ../../scripts/objs.sh
stb_fetch build/deps stb_image.h
modeldeps_fetch build/deps
lu=a596dad9366a079892de8b003a7793188b34551a   # lightusd v1.0.0 (github.com/lighttransport/tinyusdz)
src=build/lightusd
if [ "$(git -C $src rev-parse HEAD 2>/dev/null)" != $lu ]; then
  rm -rf $src build/lightusd-build
  # Only this revision is a build input, not its history.
  git init -q $src
  git -C $src fetch -q --depth 1 https://github.com/lighttransport/tinyusdz.git $lu
  git -C $src checkout -q --detach FETCH_HEAD
  [ "$(git -C $src rev-parse HEAD)" = $lu ]
fi
# position-independent: apps (Swift links them as PIE) take these libraries in
if [ ! -f build/lightusd-build/.ft-$lu-pic ]; then
  cmake -S $src -B build/lightusd-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DLIGHTUSD_USE_CCACHE=OFF -DLIGHTUSD_BUILD_TESTS=OFF -DLIGHTUSD_BUILD_EXAMPLES=OFF \
    -DLIGHTUSD_NEXT_BUILD_EXAMPLES=OFF -DLIGHTUSD_NEXT_BUILD_TOOLS=OFF -DLIGHTUSD_BUILD_TOOLS=OFF \
    -DLIGHTUSD_NEXT_WITH_ALLOCATOR=OFF -DLIGHTUSD_NEXT_BUILD_SHARED_C_API=OFF >/dev/null
  ninja -C build/lightusd-build -j "${FT_BUILD_JOBS:-$(nproc)}" tydra_next lightusd_next >/dev/null
  touch build/lightusd-build/.ft-$lu-pic
fi
# Jolt Physics, for collisions and physics in RealityKit (Sources/CFTSpacePhysics): the same, pinned and built
# once. Run-time type information stays on, as the code that derives from its classes has it.
jolt=cf16769bb0ede9c45d57d06068ff0689e9702f5c   # v5.7.0 (github.com/jrouwe/JoltPhysics)
if [ "$(git -C build/jolt rev-parse HEAD 2>/dev/null)" != $jolt ]; then
  rm -rf build/jolt build/jolt-build
  git init -q build/jolt
  git -C build/jolt fetch -q --depth 1 https://github.com/jrouwe/JoltPhysics.git $jolt
  git -C build/jolt checkout -q --detach FETCH_HEAD
  [ "$(git -C build/jolt rev-parse HEAD)" = $jolt ]
fi
if [ ! -f build/jolt-build/.ft-$jolt ]; then
  cmake -S build/jolt/Build -B build/jolt-build -G Ninja -DCMAKE_BUILD_TYPE=Distribution -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DTARGET_UNIT_TESTS=OFF -DTARGET_HELLO_WORLD=OFF -DTARGET_PERFORMANCE_TEST=OFF -DTARGET_SAMPLES=OFF -DTARGET_VIEWER=OFF \
    -DINTERPROCEDURAL_OPTIMIZATION=OFF -DGENERATE_DEBUG_SYMBOLS=OFF -DENABLE_ALL_WARNINGS=OFF -DENABLE_INSTALL=OFF -DCPP_RTTI_ENABLED=ON \
    -DENABLE_OBJECT_STREAM=OFF -DJPH_USE_VK=OFF -DJPH_USE_CPU_COMPUTE=OFF >/dev/null
  ninja -C build/jolt-build -j "${FT_BUILD_JOBS:-$(nproc)}" Jolt >/dev/null
  touch build/jolt-build/.ft-$jolt
fi
lb=build/lightusd-build/src/next
usd_libs="$lb/tydra_next_build/libtydra_next.a $lb/tydra_next_build/liblightusd_asset_import.a $lb/liblightusd_obj_import.a"
usd_libs="$usd_libs $lb/tydra_next_build/liblightusd_tinyvdb.a $lb/liblightusd_next.a $lb/liblightusd_core_c.a"
for f in ftspace shapes; do
  obj gcc -std=c11 -O2 -Wall -Wextra -c -o build/c-$f.o Sources/CFTSpace/$f.c
done
cxx="g++ -std=c++17 -O2 -Wall -Wextra -ISources/CFTSpace/include -Ibuild/deps"
usd="-DLIGHTUSD_ENABLE_THREAD -DLIGHTUSD_NATIVE_HOST_SERVICES=1 -I$src/src -I$src/src/external/tinyvdb"
for f in asset images gltf; do
  obj $cxx -c -o build/asset-$f.o Sources/CFTSpaceAsset/$f.cpp
done
obj $cxx $usd -Wno-unused-parameter -c -o build/asset-usd.o Sources/CFTSpaceAsset/usd.cpp
objs_done
rm -f build/libftspace.a build/libftspace_asset.a
ar rcs build/libftspace.a build/c-ftspace.o build/c-shapes.o
ar rcs build/libftspace_asset.a build/asset-asset.o build/asset-images.o build/asset-gltf.o build/asset-usd.o
gcc -std=c11 -O2 -Wall -Wextra -ISources/CFTSpace/include -c -o build/ft-space-view.o ../demo/ft-space-view.c
g++ -o build/ft-space-view build/ft-space-view.o build/libftspace_asset.a build/libftspace.a -Wl,--start-group $usd_libs -Wl,--end-group -ldl -lpthread -lm
if pkg-config --exists pangocairo; then
  ui="gcc -std=c11 -O2 -Wall -Wextra -ISources/CFTSpace/include -ISources/CFTSpaceUI/include $(pkg-config --cflags pangocairo)"
  $ui -c -o build/ui-layer.o Sources/CFTSpaceUI/layer.c
  rm -f build/libftspace_ui.a
  ar rcs build/libftspace_ui.a build/ui-layer.o
  $ui -o build/ft-space-window ../demo/ft-space-window.c build/libftspace_ui.a build/libftspace.a $(pkg-config --libs pangocairo) -lm
  echo "built build/libftspace_ui.a build/ft-space-window"
else
  echo "libftspace_ui and ft-space-window not built: no Pango headers here (build in the SDK container: space/sdk/Containerfile)"
fi
strip --strip-unneeded build/ft-space-view
echo "built build/libftspace.a build/libftspace_asset.a build/ft-space-view"'
