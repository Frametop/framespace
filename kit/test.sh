#!/usr/bin/env bash
# The kit's own tests (Tests/FrameSpaceHandsTests: the rules of holding, on their own), in the SDK
# container (../sdk/Containerfile), which it starts when run outside it. The SDK's C libraries are
# built first (../sdk/build.sh). The hands themselves are tested through Blocks
# (../tests/test_space_blocks.py).
#
#   kit/test.sh       FT_BUILD_JOBS: how many compiles at once (4)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# SwiftPM leaves a .swiftpm folder where it starts: it starts in the package's own folder
[ -n "${FRAMESPACE_IN_SDK:-}" ] || { cd "$here" && exec ../scripts/in-sdk.sh ./test.sh "$@"; }
cd "$here"
../sdk/build.sh
swift test -j "${FT_BUILD_JOBS:-4}"
