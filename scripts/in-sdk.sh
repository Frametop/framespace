#!/usr/bin/env bash
# Run a command in the SDK container (sdk/Containerfile), where everything here is built:
#   scripts/in-sdk.sh CMD ARGS...
# It runs from the folder it's started in, which has to be inside this repo. Inside the container
# already it only runs the command, so the build scripts start themselves through it.
#
#   FRAMESPACE_SDK_IMAGE   the image to use (localhost/framespace-sdk)
#   FT_BUILD_JOBS          how many compiles at once: it's passed on
set -euo pipefail
[ -z "${FRAMESPACE_IN_SDK:-}" ] || exec "$@"
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
case "$PWD/" in "$root"/*) ;; *) echo "in-sdk.sh: start it inside $root" >&2; exit 2 ;; esac
image=${FRAMESPACE_SDK_IMAGE:-localhost/framespace-sdk}
podman image exists "$image" ||
  { echo "in-sdk.sh: there's no image $image yet: podman build -t $image -f sdk/Containerfile sdk" >&2; exit 1; }
gpu=()   # a GPU to draw on, for the programs' own tests: where there is one
[ ! -e /dev/dri ] || gpu=(--device /dev/dri --group-add keep-groups)
exec podman run --rm --userns=keep-id --user "$(id -u):$(id -g)" "${gpu[@]}" -e HOME=/tmp -e FT_BUILD_JOBS \
  -v "$root":/src -w "/src${PWD#"$root"}" "$image" "$@"
