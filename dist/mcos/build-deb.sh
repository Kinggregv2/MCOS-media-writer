#!/bin/bash
# Builds the .deb (Debian/Ubuntu) in a Debian container: dist/mcos/build-deb.sh VERSION OUTDIR
set -euo pipefail
version=$1; out=$(realpath -m "$2")
src=$(cd "$(dirname "$0")/../.." && pwd)
arch=$(dpkg --print-architecture)
cmake -S "$src" -B /tmp/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
      -DCMAKE_INSTALL_LIBEXECDIR=libexec
cmake --build /tmp/build --parallel
pkg=/tmp/pkg
rm -rf "$pkg"
DESTDIR="$pkg" cmake --install /tmp/build
# the libraries it links to, as Debian package names
mkdir -p /tmp/shlibs/debian && cd /tmp/shlibs
printf 'Source: mcos-mediawriter\n\nPackage: mcos-mediawriter\nArchitecture: any\n' > debian/control
libs=$(dpkg-shlibdeps -O "$pkg/usr/bin/mcos-mediawriter" "$pkg/usr/libexec/mcos-mediawriter/helper" |
       sed -n 's/^shlibs:Depends=//p')
mkdir -p "$pkg/DEBIAN"
cat > "$pkg/DEBIAN/control" <<CONTROL
Package: mcos-mediawriter
Version: $version
Architecture: $arch
Maintainer: MC OS <noreply@github.com>
Depends: $libs, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-window, qml6-module-qtquick-dialogs, qml6-module-qtqml-workerscript, qml6-module-qtquick-templates, libqt6svg6, qt6-svg-plugins, udisks2, polkitd
Section: utils
Priority: optional
Homepage: https://github.com/Kinggregv2/MCOS-media-writer
Description: Puts MC OS on a USB drive
 MC OS Media Writer, based on Fedora Media Writer: downloads MC OS and writes it
 to a USB drive, or writes any other bootable image file.
CONTROL
mkdir -p "$out"
dpkg-deb --root-owner-group --build "$pkg" "$out/mcos-mediawriter_${version}_$arch.deb"
