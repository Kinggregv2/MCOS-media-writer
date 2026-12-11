# Built by .github/workflows/mcos-build.yml:
#   rpmbuild -bb --define "mcosversion X" --define "srcdir DIR" dist/mcos/mcos-mediawriter.spec
%global debug_package %{nil}

Name:           mcos-mediawriter
Version:        %{mcosversion}
Release:        1%{?dist}
Summary:        Puts MC OS on a USB drive
License:        GPL-2.0-or-later AND LGPL-2.0-or-later
URL:            https://github.com/Kinggregv2/MCOS-media-writer

BuildRequires:  gcc-c++ cmake make
BuildRequires:  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg-devel xz-devel
Requires:       qt6-qtsvg qt6-qtdeclarative polkit xz-libs udisks2

%description
MC OS Media Writer, based on Fedora Media Writer: downloads MC OS and writes it to a
USB drive, or writes any other bootable image file.

%build
cmake -S %{srcdir} -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
      -DCMAKE_INSTALL_LIBEXECDIR=libexec
cmake --build build --parallel

%install
DESTDIR=%{buildroot} cmake --install build

%files
/usr/bin/mcos-mediawriter
/usr/libexec/mcos-mediawriter/
/usr/share/applications/mcos-mediawriter.desktop
/usr/share/icons/hicolor/*/apps/mcos-mediawriter.png
