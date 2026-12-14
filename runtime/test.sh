#!/usr/bin/env bash
# The server's own tests (tests/*-test.cpp), under the address and undefined-behaviour sanitizers,
# in the SDK container, which it starts when run outside it. None needs a headset or a GPU.
#
#   runtime/test.sh [NAME...]   every test, or those named (volume, input, ...)
#   FT_BUILD_JOBS               how many at once (4)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -n "${FRAMESPACE_IN_SDK:-}" ] || { cd "$here/.." && exec scripts/in-sdk.sh runtime/test.sh "$@"; }
cd "$here"
out=build/tests
mkdir -p $out
flags="-std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined"
# the apps' C library, as one object: world, input and touch are tested through it
capi=$out/ftspace-c.o
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -nostdlib -r -o $capi \
  ../sdk/Sources/CFTSpace/ftspace.c ../sdk/Sources/CFTSpace/shapes.c
input="input.cpp hold.cpp touch.cpp reach.cpp shape.cpp pick.cpp glow.cpp chrome.cpp fingers.cpp intake.cpp world.cpp apps.cpp $capi"
# NAME: what tests/NAME-test.cpp is built with
with() {
  case $1 in
    volume) echo commands.cpp ../lib/model/modelfile.cpp ;;
    hands) echo steady.cpp pinching.cpp ../hands/frametop/handcut.cpp ;;
    steamhands) echo handsin.cpp steady.cpp pinching.cpp fingers.cpp ../hands/frametop/handcut.cpp ;;
    solids) echo solids.cpp world.cpp intake.cpp ;;
    handcontact) echo handcontact.cpp ;;
    drawlist) echo drawlist.cpp world.cpp intake.cpp ;;
    world) echo intake.cpp world.cpp apps.cpp $capi ;;
    tracking) echo tracking.cpp intake.cpp world.cpp ;;
    eyehint) echo eyehint.cpp ;;
    input | touch) echo $input ;;
  esac
}
one() {
  local name=$1
  # shellcheck disable=SC2046
  rm -f $out/$name.ok
  g++ $flags -o $out/$name-test tests/$name-test.cpp $(with $name) -lpthread -lm > $out/$name.log 2>&1 &&
    $out/$name-test >> $out/$name.log 2>&1 && touch $out/$name.ok
}
names=("$@")
[ ${#names[@]} -gt 0 ] || for f in tests/*-test.cpp; do f=${f#tests/}; names+=("${f%-test.cpp}"); done
failed=()
for n in "${names[@]}"; do
  [ -f tests/$n-test.cpp ] || { echo "test.sh: no tests/$n-test.cpp" >&2; exit 2; }
  while [ "$(jobs -rp | wc -l)" -ge "${FT_BUILD_JOBS:-4}" ]; do wait -n || true; done
  one $n &
done
wait
for n in "${names[@]}"; do
  [ -f $out/$n.ok ] || { failed+=("$n"); echo "--- $n"; cat $out/$n.log; }
done
[ ${#failed[@]} -eq 0 ] || { echo "runtime/test.sh: failed: ${failed[*]}" >&2; exit 1; }
echo "runtime/test.sh: ${#names[@]} tests passed"
