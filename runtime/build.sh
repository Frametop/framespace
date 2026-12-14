#!/usr/bin/env bash
# Build the shared space's server and a small app to try it with, in the SDK container
# (sdk/Containerfile), which it starts when run outside it:
#   runtime/build/framespace        the server (README.md)
#   runtime/build/framespace-demo   an app in C (../demo/framespace-demo.c)
#   runtime/build/fs-gazecheck      how far the eye tracker lands from known dots (gazecheck.cpp)
#
# It draws with EGL and OpenGL ES on a GBM device, and shows its pictures on SteamVR's overlays
# through OpenVR: the public header at a pinned commit, and SteamVR's own library on the headset
# (../scripts/openvr.sh). Only what changed is compiled (../scripts/objs.sh).
#
#   FT_BUILD_JOBS   how many compiles at once (every CPU the build may use)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -n "${FRAMESPACE_IN_SDK:-}" ] || { cd "$here/.." && exec scripts/in-sdk.sh runtime/build.sh "$@"; }
cd "$here"
mkdir -p build/include
. ../scripts/openvr.sh
openvr_latch
. ../scripts/stb.sh
stb_fetch build/include stb_image_write.h
. ../scripts/objs.sh
cxx="g++ -std=c++17 -O2 -Wall -Wno-missing-field-initializers -Ibuild/include $(pkg-config --cflags egl glesv2 gbm libdrm)"
objs=""
for f in commands intake world apps meshgpu program eyeconsent eyehint eyelive latchvr qualitynotice insetpass insetlayer foveation_pass drawlist twosheets backend bench qualitychart focuschart modelscene admin chrome glow shape \
         pick reach hold touch fingers steady pinching solids handcontact handsin skeletons tracking input panes grips laser space headless picture main; do
  obj $cxx -Wextra -c -o build/$f.o $f.cpp
  objs="$objs build/$f.o"
done
# what it shows its pictures with, the model files its own volumes are, and Frametop's hands
for f in draw/sheet draw/canvas draw/rendernode draw/vroutput model/bodyfile model/modelfile; do
  obj $cxx -c -o build/lib-${f#*/}.o ../lib/$f.cpp
  objs="$objs build/lib-${f#*/}.o"
done
for f in handcut handrender; do
  obj $cxx -c -o build/hands-$f.o ../hands/frametop/$f.cpp
  objs="$objs build/hands-$f.o"
done
obj $cxx -Wextra -c -o build/hands-steamvr.o ../hands/steamvr/input.cpp   # SteamVR's hands, and what tells SteamVR of them
objs="$objs build/hands-steamvr.o"
cp grips.py build/
mkdir -p build/actions && cp ../hands/steamvr/actions/*.json build/actions/
for f in ftspace shapes; do   # the apps' library (../sdk), for its own shapes and the demo
  obj gcc -std=c11 -O2 -Wall -Wextra -c -o build/c-$f.o ../sdk/Sources/CFTSpace/$f.c
done
obj $cxx -Wextra -c -o build/gazecheck.o gazecheck.cpp   # the eye tracker's accuracy, read the server's way
objs_done
g++ -o build/framespace $objs build/c-ftspace.o build/c-shapes.o $(pkg-config --libs egl glesv2 gbm) $OPENVR_LIBS -lm
g++ -o build/fs-gazecheck build/gazecheck.o $OPENVR_LIBS -lm
gcc -std=c11 -O2 -Wall -Wextra -o build/framespace-demo ../demo/framespace-demo.c build/c-ftspace.o build/c-shapes.o -lm
strip --strip-unneeded build/framespace build/framespace-demo build/fs-gazecheck
echo "built runtime/build/framespace runtime/build/framespace-demo runtime/build/fs-gazecheck"
