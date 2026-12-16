#!/bin/bash
# Copyright 2026, Andrea Bernardi
# SPDX-License-Identifier: MIT
#
# build-release-packages.sh <output folder>
#
# Builds the AC100 packages of the release image that have no recipe
# elsewhere:
#   ac100_install  the installer for the internal eMMC (tools/ac100-install),
#                  its Terminal wizard and the "Install to internal memory"
#                  window, with its translations (tools/ac100-install/locales;
#                  "make" the English keys again with collectcatkeys when the
#                  strings change)
#   yt_dlp         yt-dlp, for YouTube in Cinema
#   salagiochi     SalaGiochi and "Add games", with the libretro cores
#   ac100_keys     the shortcuts of the keys of the top row (tools/ac100-keys):
#                  mediakey for the media keys, ac100-volume for the volume
#                  keys (it shows the level), ac100-wifi-toggle for the
#                  antenna key, and ac100-keys-setup that writes them, with
#                  Haiku's default shortcuts, after the package is installed
#
# ONLY="ac100_install" (a list) builds only those packages.
#
# Needs the cross tools environment of apps-extra (scripts/env.sh there), the
# SalaGiochi sources in $SALAGIOCHI, the built cores in $CORES and the U-Boot
# of the release in $UBOOT.
set -e
OUTDIR=$(realpath "${1:?usage: $0 <output folder>}")
HERE=$(cd "$(dirname "$0")/.." && pwd)
ONLY=${ONLY:-}
want() { [ -z "$ONLY" ] || [[ " $ONLY " == *" $1 "* ]]; }
INSTALL_VERSION=1.1.1
KEYS_VERSION=1.0.0
SALAGIOCHI_VERSION=1.1.1
. "$HOME/haiku-arm/apps-extra/scripts/env.sh"
SALAGIOCHI=${SALAGIOCHI:-$HOME/haiku-arm/salagiochi}
if want salagiochi; then
	CORES=${CORES:?the folder with the *_libretro.so cores}
fi
# the U-Boot of the release (u-boot-dtb-tegra.bin, the u-boot-ac100.bin sent
# with tegrarcm): the installer can put it on the eMMC
if want ac100_install; then
	UBOOT=${UBOOT:?the u-boot-dtb-tegra.bin of the release}
fi
# the Haiku sources: their default shortcuts go in ac100_keys
HAIKU_SRC=${HAIKU_SRC:-$HOME/haiku-arm/wt-rel}
# the single-file release of yt-dlp (Cinema plays YouTube with it) and its
# version, e.g. YTDLP=~/Downloads/yt-dlp YTDLP_VERSION=2026.11.23; check it
# against the SHA2-256SUMS of that release first
if want yt_dlp; then
	YTDLP=${YTDLP:?the yt-dlp file of a yt-dlp release}
	YTDLP_VERSION=${YTDLP_VERSION:?the version of that yt-dlp release}
fi
FIXATTR=$HERE/packaging/fix-attributes.sh
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
mkdir -p "$OUTDIR"

# make execs these by name; on Linux they cannot set attributes, which
# fix-attributes.sh does on the packages afterwards
mkdir -p "$W/hostbin"
printf '#!/bin/sh\nexit 0\n' > "$W/hostbin/mimeset"
printf '#!/bin/sh\nexit 0\n' > "$W/hostbin/addattr"
chmod +x "$W/hostbin/"*

if want ac100_install; then
# -------------------------------------------------------------- ac100_install
S=$HERE/tools/ac100-install
ST=$W/ac100_install
mkdir -p "$ST/bin" "$ST/apps" "$ST/data/deskbar/menu/Applications"
$CXX -O2 -Wall $ARCHFLAGS -s -o "$ST/bin/ac100-install" "$S/ac100-install.cpp"
cp "$S/ac100-install-wizard.sh" "$ST/bin/ac100-install-wizard"
chmod +x "$ST/bin/ac100-install-wizard"
APP="$ST/apps/Install to internal memory"
$CXX -O2 -Wall $ARCHFLAGS -s -o "$APP" "$S/InstallLauncher.cpp" -lbe \
	-llocalestub
LSIG=application/x-vnd.atomozero-AC100-InstallLauncher
mkdir -p "$ST/data/locale/catalogs/${LSIG#application/}"
for c in "$S"/locales/*.catkeys; do
	l=$(basename "$c" .catkeys)
	[ "$l" = en ] && continue
	"$HAIKU_TOOLS/locale/linkcatkeys" -s "$LSIG" -l "$l" \
		-o "$ST/data/locale/catalogs/${LSIG#application/}/$l.catalog" "$c"
done
"$HAIKU_TOOLS/rc/rc" -o "$W/launcher.rsrc" "$S/InstallLauncher.rdef"
"$HAIKU_TOOLS/xres" -o "$APP" "$W/launcher.rsrc"
mkdir -p "$ST/data/ac100-install"
cp "$UBOOT" "$ST/data/ac100-install/u-boot-ac100.bin"
ln -s "../../../../apps/Install to internal memory" \
	"$ST/data/deskbar/menu/Applications/Install to internal memory"
cat > "$W/ac100_install.PackageInfo" <<EOF
name			ac100_install
version			$INSTALL_VERSION-1
architecture	arm
summary			"Installs RenkuOS on the internal memory of the Toshiba AC100"
description		"\"Install to internal memory\" copies the system started from the microSD card to the internal eMMC of the Toshiba AC100 (8, 16 or 32 GB), without touching the NVIDIA boot data and the original bootloader in the first 16 MB. A window guides through it; the work is done by ac100-install, which can also be used from the Terminal."
packager		"atomozero <bernardi.andrea@gmail.com>"
vendor			"atomozero"
copyrights		{
	"2026 Andrea Bernardi"
}
licenses		{
	"MIT"
}
urls			{
	"https://github.com/atomozero/Toshiba_AC100"
}
provides		{
	ac100_install = $INSTALL_VERSION
	cmd:ac100_install = $INSTALL_VERSION
	app:Install_to_internal_memory = $INSTALL_VERSION
}
requires		{
	haiku
	cmd:bash
}
EOF
bash "$HOME/haiku-arm/apps-extra/scripts/mkpkg.sh" "$ST" "$W/ac100_install.PackageInfo" \
	"$OUTDIR/ac100_install-$INSTALL_VERSION-1-arm.hpkg"
fi

if want ac100_keys; then
# ----------------------------------------------------------------- ac100_keys
S=$HERE/tools/ac100-keys
ST=$W/ac100_keys
mkdir -p "$ST/bin" "$ST/data/ac100-keys" "$ST/boot/post-install"
for t in mediakey ac100-keys-setup; do
	$CXX -O2 -Wall $ARCHFLAGS -s -o "$ST/bin/$t" "$S/$t.cpp" -lbe
done
$CXX -O2 -Wall $ARCHFLAGS -s -o "$ST/bin/ac100-volume" "$S/ac100-volume.cpp" \
	-lbe -lmedia
cp "$S/ac100-wifi-toggle.sh" "$ST/bin/ac100-wifi-toggle"
cp "$S/post-install.sh" "$ST/boot/post-install/ac100-keys-setup.sh"
chmod +x "$ST/bin/ac100-wifi-toggle" "$ST/boot/post-install/ac100-keys-setup.sh"
cp "$HAIKU_SRC/data/settings/shortcuts_settings" "$ST/data/ac100-keys/"
cat > "$W/ac100_keys.PackageInfo" <<EOF
name			ac100_keys
version			$KEYS_VERSION-1
architecture	arm
summary			"The media, volume and Wi-Fi keys of the Toshiba AC100"
description		"Gives the keys of the AC100's top row their shortcuts: the media keys control the player that is open (Cinema or MediaPlayer, also from behind), the volume keys show the level as they change it, the antenna key switches the Wi-Fi off and on again. Haiku's default shortcuts are written too when there are none."
packager		"atomozero <bernardi.andrea@gmail.com>"
vendor			"atomozero"
copyrights		{
	"2026 Andrea Bernardi"
}
licenses		{
	"MIT"
}
urls			{
	"https://github.com/atomozero/Toshiba_AC100"
}
provides		{
	ac100_keys = $KEYS_VERSION
	cmd:mediakey = $KEYS_VERSION
	cmd:ac100_wifi_toggle = $KEYS_VERSION
	cmd:ac100_keys_setup = $KEYS_VERSION
	cmd:ac100_volume = $KEYS_VERSION
}
requires		{
	haiku
}
post-install-scripts {
	"boot/post-install/ac100-keys-setup.sh"
}
EOF
bash "$HOME/haiku-arm/apps-extra/scripts/mkpkg.sh" "$ST" "$W/ac100_keys.PackageInfo" \
	"$OUTDIR/ac100_keys-$KEYS_VERSION-1-arm.hpkg"
fi

if want yt_dlp; then
# --------------------------------------------------------------------- yt_dlp
# HaikuPorts has no yt-dlp for ARM; Cinema needs it for YouTube
ST=$W/yt_dlp
mkdir -p "$ST/bin"
cp "$YTDLP" "$ST/bin/yt-dlp"
chmod 755 "$ST/bin/yt-dlp"
cat > "$W/yt_dlp.PackageInfo" <<EOF
name			yt_dlp
version			$YTDLP_VERSION-1
architecture	any
summary			"Downloads videos from YouTube and many other sites"
description		"yt-dlp, the single-file release from https://github.com/yt-dlp/yt-dlp (The Unlicense). Cinema uses it to find and play YouTube videos. A newer yt-dlp in ~/config/non-packaged/bin takes its place."
packager		"atomozero <bernardi.andrea@gmail.com>"
vendor			"atomozero"
copyrights		{
	"yt-dlp contributors"
}
licenses		{
	"Public Domain"
}
urls			{
	"https://github.com/yt-dlp/yt-dlp"
}
provides		{
	yt_dlp = $YTDLP_VERSION
	cmd:yt_dlp = $YTDLP_VERSION
}
requires		{
	cmd:python3
}
EOF
bash "$HOME/haiku-arm/apps-extra/scripts/mkpkg.sh" "$ST" "$W/yt_dlp.PackageInfo" \
	"$OUTDIR/yt_dlp-$YTDLP_VERSION-1-any.hpkg"
fi

if want salagiochi; then
# ----------------------------------------------------------------- salagiochi
B=$W/salagiochi-build
git clone -q "$SALAGIOCHI" "$B"
COMMIT=$(git -C "$B" rev-parse --short=12 HEAD)
(cd "$B" && PATH=$W/hostbin:$PATH make -j8 CXX="$CXX" ARCHFLAGS="$ARCHFLAGS" \
	RC="$HAIKU_TOOLS/rc/rc" XRES="$HAIKU_TOOLS/xres" \
	LINKCATKEYS="$HAIKU_TOOLS/locale/linkcatkeys" \
	COLLECTCATKEYS="$HAIKU_TOOLS/locale/collectcatkeys" > "$W/salagiochi.log" 2>&1) \
	|| { cat "$W/salagiochi.log"; exit 1; }
ST=$W/salagiochi
A=$ST/apps/SalaGiochi
mkdir -p "$A/cores" "$ST/data/deskbar/menu/Applications" \
	"$ST/data/locale/catalogs/x-vnd.atomozero-SalaGiochi" \
	"$ST/data/locale/catalogs/x-vnd.atomozero-SalaGiochi-Installer" \
	"$ST/documentation/packages/salagiochi"
cp "$B/objects/SalaGiochi" "$B/objects/AddGames" "$A/"
cp "$CORES"/*_libretro.so "$A/cores/"
cp "$B/objects/catalogs/"*.catalog \
	"$ST/data/locale/catalogs/x-vnd.atomozero-SalaGiochi/"
cp "$B/objects/catalogs-installer/"*.catalog \
	"$ST/data/locale/catalogs/x-vnd.atomozero-SalaGiochi-Installer/"
ln -s ../../../../apps/SalaGiochi/SalaGiochi \
	"$ST/data/deskbar/menu/Applications/SalaGiochi"
cp "$HERE/packaging/salagiochi/CORES.md" "$ST/documentation/packages/salagiochi/"
# the licenses that are not among Haiku's common ones
mkdir -p "$ST/data/licenses"
cp "$HERE/packaging/salagiochi/licenses/"* "$ST/data/licenses/"
cat > "$W/salagiochi.PackageInfo" <<EOF
name			salagiochi
version			$SALAGIOCHI_VERSION-1
architecture	arm
summary			"Games for children, with the gamepad or the keyboard"
description		"SalaGiochi shows the games in big pictures and starts them with the libretro cores it comes with: NES, Game Boy (Color, Advance), Mega Drive, 32X, Master System, Game Gear, Super Nintendo, arcade, Vectrex, PlayStation, Nintendo DS and TIC-80. No games are included: \"Add games\" puts the game files dropped on it in the right place. Built from commit $COMMIT."
packager		"atomozero <bernardi.andrea@gmail.com>"
vendor			"atomozero"
copyrights		{
	"2026 Andrea Bernardi"
}
licenses		{
	"MIT"
	"GNU GPL v2"
	"GNU GPL v3"
	"MAME"
	"Snes9x"
	"PicoDrive"
}
urls			{
	"https://github.com/atomozero/Toshiba_AC100"
}
provides		{
	salagiochi = $SALAGIOCHI_VERSION
	app:SalaGiochi = $SALAGIOCHI_VERSION
}
requires		{
	haiku
	lib:libstdc++
}
EOF
bash "$HOME/haiku-arm/apps-extra/scripts/mkpkg.sh" "$ST" "$W/salagiochi.PackageInfo" \
	"$OUTDIR/salagiochi-$SALAGIOCHI_VERSION-1-arm.hpkg"
fi

FIX=()
want ac100_keys && FIX+=("$OUTDIR/ac100_keys-$KEYS_VERSION-1-arm.hpkg")
want ac100_install && FIX+=("$OUTDIR/ac100_install-$INSTALL_VERSION-1-arm.hpkg")
want salagiochi && FIX+=("$OUTDIR/salagiochi-$SALAGIOCHI_VERSION-1-arm.hpkg")
for f in "${FIX[@]}"; do
	rm -f "$OUTDIR/orig/$(basename "$f")"
done
[ ${#FIX[@]} -eq 0 ] || bash "$FIXATTR" "${FIX[@]}"
bash "$HOME/haiku-arm/apps-extra/scripts/check-d16.sh" -q "$OUTDIR"/*.hpkg \
	2>/dev/null || true
ls -l "$OUTDIR"
