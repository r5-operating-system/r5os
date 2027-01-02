#!/usr/bin/env bash
# Install the R5OS Jam profile, version header, and artwork into the Haiku tree.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# One build at a time in the shared WSL tree (build-lock.sh).
. "$ROOT/scripts/build-lock.sh"
python3 "$ROOT/scripts/generate-r5-artwork.py" --check
DEST="$ROOT/haiku/build/jam/UserBuildConfig"
REV="$("$ROOT/scripts/r5-version.sh" --revision)"
VER="$("$ROOT/scripts/r5-version.sh")"
BUILD="$("$ROOT/scripts/r5-version.sh" --build)"

if [[ ! -d "$ROOT/haiku/build/jam" ]]; then
	echo "haiku/ is missing. Run scripts/setup-wsl.sh first." >&2
	exit 1
fi
# Put back what an apply from another worktree left in the shared tree, and
# record what this apply writes (tree-owner.sh), also when it fails.
bash "$ROOT/scripts/tree-owner.sh" begin "$ROOT"
trap 'bash "$ROOT/scripts/tree-owner.sh" end "$ROOT"' EXIT

tr -d '\r' < "$ROOT/distro/UserBuildConfig" | sed "s/^HAIKU_REVISION = .*/HAIKU_REVISION = ${REV} ;/" > "$DEST"
echo "Wrote $DEST (HAIKU_REVISION=${REV})"

# Late image script named in UserBuildConfig (no Haiku repository in the image).
lateImage="$ROOT/haiku/build/scripts/r5_late_image"
# The product update channel goes in only when the R5 release key's public
# half is in the tree (scripts/product-channel.py prints nothing otherwise).
productChannel="$(python3 "$ROOT/scripts/product-channel.py")"
tr -d '\r' < "$ROOT/distro/image/r5_late_image" \
	| sed "s|@R5_PRODUCT_CHANNEL@|${productChannel}|" > "$lateImage"
if grep -q '@R5_PRODUCT_CHANNEL@' "$lateImage"; then
	echo "the product channel was not filled in" >&2
	exit 1
fi
echo "Wrote $lateImage${productChannel:+ (with the product update channel)}"
# The files of R5's own packages, for the image's list of package sources
# (r5_late_image).
r5PackageFiles="$ROOT/haiku/build/scripts/r5_package_files"
{
	tr -d '\r' < "$ROOT/distro/packages/packages.sha256" \
		| awk -F '\t' '$1 ~ /\.hpkg$/ && $3 == "image" { print $1 }'
	tr -d '\r' < "$ROOT/distro/servo/r5servo.sha256" | sed -n 's/^R5SERVO_PKG=//p'
} > "$r5PackageFiles"
echo "Wrote $r5PackageFiles ($(wc -l < "$r5PackageFiles") packages)"
# The minimum image's home layout (Haiku's minimum-* profiles).
minimumImage="$ROOT/haiku/build/scripts/r5_late_minimum"
tr -d '\r' < "$ROOT/distro/image/r5_late_minimum" > "$minimumImage"
echo "Wrote $minimumImage"
# Only the stick image runs this one (@r5-anyboot, installer audit H1).
liveImage="$ROOT/haiku/build/scripts/r5_late_live_medium"
tr -d '\r' < "$ROOT/distro/image/r5_late_live_medium" > "$liveImage"
echo "Wrote $liveImage"

# Stick boot tools (docs/STICK-BOOT-TOOLS.md). UserBuildConfig installs them
# from here in /boot/system/non-packaged/bin, so the image always has the
# copy of this checkout. radeon_hd is boot 1 settings, not a tool.
bootTools="$ROOT/haiku/data/r5_boot_tools"
rm -rf "$bootTools"
mkdir -p "$bootTools"
for tool in "$ROOT"/distro/graphics/boot/*; do
	name="$(basename "$tool")"
	[[ "$name" == radeon_hd ]] && continue
	tr -d '\r' < "$tool" > "$bootTools/$name"
	chmod 755 "$bootTools/$name"
done
echo "Wrote $bootTools"

hdr="$ROOT/haiku/headers/private/system/r5_os_version.h"
printf '%s\n' \
	'#ifndef R5_OS_VERSION_H' \
	'#define R5_OS_VERSION_H' \
	"#define R5_OS_VERSION \"${VER}\"" \
	"#define R5_OS_BUILD ${BUILD}" \
	'#endif' > "$hdr"
echo "Wrote $hdr (R5_OS_VERSION=${VER} R5_OS_BUILD=${BUILD})"

logoSrc="$ROOT/distro/artwork/r5-os-logo.png"
logoDst="$ROOT/haiku/data/artwork/R5OS-logo.png"
if [[ -f "$logoSrc" ]]; then
	cp "$logoSrc" "$logoDst"
	echo "Wrote $logoDst"
fi

deskSrc="$ROOT/distro/artwork/r5-os-deskbar.png"
deskDst="$ROOT/haiku/data/artwork/R5OS-deskbar.png"
if [[ -f "$deskSrc" ]]; then
	cp "$deskSrc" "$deskDst"
	echo "Wrote $deskDst"
fi

# The image gets the Deskbar mark, the logo, the splash, and the About symbol.
# Previews in distro/artwork/brand-kit/ stay out of the image.
symbolSrc="$ROOT/distro/artwork/r5-symbol.png"
symbolDst="$ROOT/haiku/data/artwork/r5-symbol.png"
if [[ -f "$symbolSrc" ]]; then
	cp "$symbolSrc" "$symbolDst"
	echo "Wrote $symbolDst"
fi

paperSrc="$ROOT/distro/artwork/r5-wallpaper.jpg"
paperDst="$ROOT/haiku/data/artwork/r5-wallpaper.jpg"
if [[ -f "$paperSrc" ]]; then
	cp "$paperSrc" "$paperDst"
	echo "Wrote $paperDst"
fi

splashSrc="$ROOT/distro/artwork/r5-os-splash.png"
if [[ -f "$splashSrc" ]]; then
	cp "$splashSrc" "$ROOT/haiku/data/artwork/boot_splash/splash_logo-empty.png"
	echo "Wrote splash_logo-empty.png"
fi

python3 "$ROOT/scripts/apply-desktop-native.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-smb.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-rest-native.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-branding.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-darkmode.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-ui-bugs.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-kernel-bugs.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-cpu-baseline.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-amd-ucode.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-amdgpu-fw.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-cirrus-fw.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-display.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-radeon.py" "$ROOT/haiku"
# R5's own Intel display driver (docs/design/INTEL-GPU-PLAN.md, I1a).
python3 "$ROOT/scripts/apply-intel-extreme.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-media.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-netservices.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-mail.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-terminal.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-textsearch.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-welcome.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-webpositive.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-devicemanager.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-cpuinfo.py" "$ROOT/haiku"
python3 "$ROOT/scripts/apply-aomi.py" "$ROOT/haiku"
for patch in apply-deskbar-bugs.py apply-tracker-desktop.py apply-ui-shell.py apply-high-bugs.py apply-qemu-drivers.py apply-desktop-enh.py apply-zeroconf.py apply-print-pdf.py apply-print-escpr.py apply-airplay.py apply-wifi.py apply-vboxclip.py apply-ipv6.py apply-users.py apply-settings.py apply-notifications.py apply-osd.py apply-icons.py apply-r5ui.py apply-login.py apply-app-server.py apply-vbox-guest.py apply-about.py apply-user-paths.py apply-debugger.py apply-midimonitor.py apply-wireless.py apply-bluetooth.py apply-game.py apply-power.py apply-security.py apply-sudo.py; do
	if [[ -f "$ROOT/scripts/$patch" ]]; then
		python3 "$ROOT/scripts/$patch" "$ROOT/haiku"
	fi
done
# Writan and the Document Kit (docs/WRITAN.md); after apply-r5ui.py.
python3 "$ROOT/scripts/apply-writan.py" "$ROOT/haiku"
# Sendan, the mail app (docs/design/MAIL.md); after apply-r5ui.py and
# apply-writan.py, whose lines it follows.
python3 "$ROOT/scripts/apply-sendan.py" "$ROOT/haiku"
# Doubles, the sliding number game (docs/design/DOUBLES.md); links
# libr5game.so from apply-game.py.
python3 "$ROOT/scripts/apply-doubles.py" "$ROOT/haiku"
# Appsolutely, the app store on HaikuDepot's engine (docs/design/
# APPSOLUTELY.md), and the HaikuPorts repository at priority 10.
python3 "$ROOT/scripts/apply-appsolutely.py" "$ROOT/haiku"
# Quick Preview (docs/design/TRACKER-2027.md); after Aomi and Writan, whose
# lines it follows.
python3 "$ROOT/scripts/apply-quickpreview.py" "$ROOT/haiku"
# Problem Reports (docs/design/problem-reports-mockup/README.md);
# debug_server builds its ReportFormat.cpp as well.
python3 "$ROOT/scripts/apply-problemreports.py" "$ROOT/haiku"
# A zip as a folder: the Archive Kit, archivefs (docs/design/TRACKER-2027.md,
# 3a); after apply-smb.py and apply-writan.py, whose lines it follows.
python3 "$ROOT/scripts/apply-archive.py" "$ROOT/haiku"
# libr5storage.so, the Documents folder (docs/LIBR5.md, "Storage calls");
# after apply-archive.py, whose lines it follows.
python3 "$ROOT/scripts/apply-storage.py" "$ROOT/haiku"
# libr5media.so, the sound devices and virtual surround (docs/LIBR5.md,
# "Media calls"); after apply-storage.py, whose lines it follows.
python3 "$ROOT/scripts/apply-r5media.py" "$ROOT/haiku"
# cast_server, "Play on" for a TV (docs/design/CHROMECAST.md); after
# apply-airplay.py, whose lines it follows.
python3 "$ROOT/scripts/apply-cast.py" "$ROOT/haiku"
# libr5graphics.so, the Graphics Kit (docs/LIBR5.md, "Graphics Kit"); after
# apply-r5media.py, whose lines it follows.
python3 "$ROOT/scripts/apply-graphicskit.py" "$ROOT/haiku"
# libr5online.so, the Online Accounts Kit (docs/LIBR5.md, "Online accounts");
# after apply-storage.py, whose lines it follows.
python3 "$ROOT/scripts/apply-online.py" "$ROOT/haiku"
# libr5networksettings.so, the classes the network settings add-ons share
# (docs/LIBR5.md); after apply-online.py, whose lines it follows.
python3 "$ROOT/scripts/apply-networksettings.py" "$ROOT/haiku"
# The R5 update service and libr5update.so (docs/design/X1-TEST-UPDATER.md);
# after apply-sudo.py and apply-storage.py, whose lines it follows.
python3 "$ROOT/scripts/apply-update.py" "$ROOT/haiku"
# Translations of R5's own programs (distro/catalogs, docs/TRANSLATIONS.md).
python3 "$ROOT/scripts/catalogs.py" apply "$ROOT/haiku" "$ROOT"
sans="$ROOT/haiku/headers/private/kernel/boot/images-sans-tm.h"
if [[ -f "$ROOT/distro/artwork/r5-os-splash.bgr" && -f "$sans" ]]; then
	python3 "$ROOT/scripts/generate_images_sans_tm.py" "$sans"
fi

# The HaikuPorts package list (#4968): pinned here, inside the apply, so
# tree-owner.sh end compares the pinned list with its record and keeps its
# time. pin-mesa-packages.sh (jam-r5-raw.sh) runs it again and keeps it.
bash "$ROOT/scripts/pin-haikuports-list.sh" "$ROOT/haiku"

# intel_gpu, intel_gpu_screen and amd_gpu, with the makers' own core from Linux. After all others:
# their list of inputs has the headers of the tree in it.
python3 "$ROOT/scripts/apply-gpu-maker.py" "$ROOT/haiku"

# Every file of distro/kernel has to be in the tree now.
python3 "$ROOT/scripts/check-applied.py" "$ROOT/haiku"

gen="$ROOT/haiku/generated.x86_64/build"
if [[ -d "$gen" ]]; then
	# Only when it differs (#4968): every package's -package-info depends
	# on it. jam-r5-raw.sh gives jam the same HAIKU_REVISION.
	if [[ "$(cat "$gen/haiku-revision" 2>/dev/null)" != "$REV" ]]; then
		printf '%s\n' "$REV" > "$gen/haiku-revision"
		echo "Wrote $gen/haiku-revision"
	else
		echo "Kept $gen/haiku-revision ($REV)"
	fi
	rm -f "$gen/last-built-revision"
fi
