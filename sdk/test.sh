#!/usr/bin/env bash
# The SDK's own tests (Tests/FTSpaceSDKTests: the Swift modules against a fake ft-space over a
# socket pair), in the SDK container (Containerfile), which it starts when run outside it. The C
# libraries the Swift package links are built first (build.sh).
#
#   space/sdk/test.sh       FT_BUILD_JOBS: how many compiles at once (4); FT_ENGINE: podman
#
# .github/workflows/check.yml runs it, and bundles the samples (space/samples/bundle.sh).
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
if ! command -v swift >/dev/null; then
  # SwiftPM leaves a .swiftpm folder where it starts: start it in the package's own folder
  exec "${FT_ENGINE:-podman}" run --rm --userns=keep-id --user "$(id -u):$(id -g)" -e HOME=/tmp -e FT_BUILD_JOBS \
    -v "$root":/src -w /src/space/sdk localhost/ftspace-sdk /src/space/sdk/test.sh
fi
cd "$here"
FRAME_IN_BOX=1 ./build.sh
swift test -j "${FT_BUILD_JOBS:-4}"
