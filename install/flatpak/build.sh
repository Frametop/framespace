#!/usr/bin/env bash
# Package a native Steam Frame runtime behind a small GTK installer.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
cd "$here/../.."
id=io.github.frametop.FrameSpaceInstaller
out=$PWD/build/flatpak
version=${1:-$(git describe --tags --always --dirty 2>/dev/null || echo dev)}
[[ $version =~ ^[a-zA-Z0-9][a-zA-Z0-9._+-]{0,63}$ ]] || exit 2
[[ $(flatpak --default-arch) = aarch64 ]] || { echo "Build on aarch64." >&2; exit 1; }
flatpak info org.gnome.Platform//51 >/dev/null
FT_BUILD_JOBS=${FT_BUILD_JOBS:-2} runtime/build.sh
mkdir -p "$out"
work=$(mktemp -d "$out/build.XXXXXX")
trap 'rm -rf "$work"' EXIT
app=$work/app
flatpak build-init "$app" "$id" org.gnome.Platform org.gnome.Platform 51
files=$app/files
data=$files/share/framespace-installer
bin=$data/runtime
install -d "$bin/actions" "$files/bin"
install -m755 runtime/build/framespace runtime/framespace-open "$bin/"
install -m644 runtime/grips.py "$bin/"
install -m644 hands/steamvr/actions/*.json "$bin/actions/"
install -m644 LICENSE "$bin/"
sed -n '/^ALTERNATIVE A - MIT License/,/^SOFTWARE\.$/p' runtime/build/include/stb_image_write.h > "$bin/NOTICES"
grep -q 'Sean Barrett' "$bin/NOTICES"
printf '%s\n' "$version" > "$bin/RUNTIME_VERSION"
install -m644 "$here/"*.py "$data/"
printf '%s\n' '#!/bin/sh' 'exec python3 -B /app/share/framespace-installer/installer.py "$@"' > "$files/bin/framespace-installer"
chmod 755 "$files/bin/framespace-installer"
install -Dm644 "$here/installer.desktop" "$files/share/applications/$id.desktop"
install -Dm644 "$here/installer.metainfo.xml" "$files/share/metainfo/$id.metainfo.xml"
install -Dm644 "$here/installer.svg" "$files/share/icons/hicolor/scalable/apps/$id.svg"
flatpak build-finish "$app" --command=framespace-installer --share=ipc --socket=wayland \
  --socket=fallback-x11 --device=dri '--filesystem=~/.local/share/framespace:create'
flatpak build-export --disable-sandbox --timestamp="$(git log -1 --format=%cI 2>/dev/null || date -u +%FT%TZ)" \
  --subject="FrameSpace Installer $version" "$work/repo" "$app" stable
flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
  "$work/repo" "$work/FrameSpaceInstaller.flatpak" "$id" stable
(cd "$work" && sha256sum FrameSpaceInstaller.flatpak >SHA256SUMS)
rm -rf "$out/app"
mv "$app" "$work/FrameSpaceInstaller.flatpak" "$work/SHA256SUMS" "$out/"
echo "Built $out/FrameSpaceInstaller.flatpak ($version)"
