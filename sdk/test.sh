#!/usr/bin/env bash
# The SDK's own tests (Tests/FTSpaceSDKTests: the Swift modules against a fake framespace over a
# socket pair), in the SDK container (Containerfile), which it starts when run outside it. The C
# libraries the Swift package links are built first (build.sh).
#
#   sdk/test.sh       FT_BUILD_JOBS: how many compiles at once (4)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# SwiftPM leaves a .swiftpm folder where it starts: it starts in the package's own folder
[ -n "${FRAMESPACE_IN_SDK:-}" ] || { cd "$here" && exec ../scripts/in-sdk.sh ./test.sh "$@"; }
cd "$here"
./build.sh
swift test -j "${FT_BUILD_JOBS:-4}"
