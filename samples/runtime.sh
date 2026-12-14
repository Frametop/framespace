#!/usr/bin/env bash
# Which framespace-open a sample opens with (run.sh): the installed runtime's when it speaks this
# checkout's protocol and offers everything this checkout's server does, so the sample shares one
# space with the menu's apps; this checkout's own otherwise. Two servers side by side each have a
# picture of their own, depth-tested against each other as flat planes, and only one of them can
# tell the hand tracker what's round the hands (DESIGN.md, "Hands and depth").
#
#   samples/runtime.sh            prints the launcher's path, and why to stderr
#
# FRAMESPACE_OWN=1 or FRAMESPACE_SERVER keeps the checkout's own (working on the server itself).
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
checkout=$(readlink -m "$here/../runtime")
installed=$(readlink -m "$HOME/.local/share/framespace/bin")
own() { echo "runtime.sh: the checkout's own server: $*" >&2; echo "$checkout/framespace-open"; exit 0; }

[[ ${FRAMESPACE_OWN:-} != 1 ]] || own "FRAMESPACE_OWN=1"
[[ -z ${FRAMESPACE_SERVER:-} ]] || own "FRAMESPACE_SERVER is set"
[[ $installed != "$checkout" ]] || own "this is the installed runtime"
[[ -x $installed/framespace-open && -x $installed/framespace ]] || own "no runtime installed"
ours=$checkout/framespace
[[ -x $ours ]] || ours=$checkout/build/framespace
[[ -x $ours ]] || own "this checkout's server isn't built"
read -r ov oc < <("$ours" --protocol 2>/dev/null) || own "this checkout's server can't say its protocol"
read -r tv tc < <("$installed/framespace" --protocol 2>/dev/null) || own "the installed runtime is older (no --protocol): reinstall it"
[[ $ov =~ ^[0-9]+$ && $oc =~ ^[0-9]+$ && $tv =~ ^[0-9]+$ && $tc =~ ^[0-9]+$ ]] || own "an unreadable protocol"
[[ $ov == "$tv" ]] || own "the installed runtime speaks protocol $tv, this checkout $ov"
(( (oc & tc) == oc )) || own "the installed runtime lacks capabilities this checkout has ($oc, it has $tc): reinstall it"
echo "$installed/framespace-open"
