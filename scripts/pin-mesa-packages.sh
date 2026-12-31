#!/usr/bin/env bash
# Point the HaikuPorts pin and the image package solver at libglvnd + Mesa 25.
# Mesa 22 is not downloaded and not installed.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HAIKU="$ROOT/haiku"
DL="$HAIKU/generated.x86_64/download"
PIN="$HAIKU/build/jam/repositories/HaikuPorts/x86_64"
REPO_TOOL="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package_repo/package_repo"
# package_repo and package find their libraries through the path of the
# worktree that linked them. That worktree can be gone (#5523, #5544).
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
CACHE="$HAIKU/generated.x86_64/objects/haiku/x86_64/packaging/repositories/HaikuPorts"
OUT="$DL/r5-haikuports.repo"

# R5-built packages are not in git (#4681). Each one comes from the local
# cache, the local build output or its GitHub Release asset, by sha256
# (distro/packages/packages.sha256, scripts/r5-packages.sh). A wrong hash
# stops the build.
# shellcheck source=/dev/null
. "$ROOT/scripts/r5-packages.sh"
mkdir -p "$DL"

# Write a repository file or package only when its content differs, so its
# time stays. Every package's -package-info depends on r5-haikuports.repo
# (PackageRules, UpdatePackageInfoRequires) and the image on the R5
# packages, so a rewrite with the same bytes remade all 10 system packages
# and the image on every build (7 Dec 2026). A real change still gets a new
# time and is built again.
# package_repo left hpkg_repo_header.reserved1 (bytes 45 to 48)
# uninitialized, so two writes of the same repository differed only there;
# those four bytes are not compared. R5's RepositoryWriterImpl.cpp sets
# them to 0 since #4968; the skip stays while a worktree without that fix
# can still build the old package_repo in the shared tree.
r5_replace_if_changed() {
	if [[ -f "$2" ]] && [[ "$(stat -c %s "$1")" == "$(stat -c %s "$2")" ]] \
			&& cmp -l "$1" "$2" | awk '$1 < 45 || $1 > 48 { d = 1 } END { exit d }'; then
		rm -f "$1"
	else
		mv -f "$1" "$2"
	fi
}
r5_copy_if_changed() {
	cmp -s "$1" "$2" || cp -f "$1" "$2"
}

# HaikuPorts current supplies these newer security-update binaries before the
# stable build-packages collection is regenerated. Fetch exact files by hash;
# the solver still sees them as Haiku Project packages, not R5 packages.
hpinned=()
fetch_haikuports_pkg() {
	local name="$1" sha="$2"
	if ! echo "$sha  $DL/$name" | sha256sum -c --status 2>/dev/null; then
		curl -fL --retry 3 -o "$DL/$name" \
			"https://eu.hpkg.haiku-os.org/haikuports/master/x86_64/current/packages/$name"
	fi
	echo "$sha  $DL/$name" | sha256sum -c --status
	hpinned+=("$name")
}

fetch_haikuports_pkg openssl3-3.5.10-1-x86_64.hpkg af8efda874888f60c889467733e4b09c543f09a62e6b984914f506cb96a9530d
fetch_haikuports_pkg openssl3_devel-3.5.10-1-x86_64.hpkg ac760f85ac421603ca10575f0ca7a1225e946a2e8d5b5413addbf667a32edbb5
# openssl3 3.5.10-1 requires ca_root_certificates >= 2026_10_20; the
# build-packages snapshot has 2026_07_16.
fetch_haikuports_pkg ca_root_certificates-2026_10_20-1-any.hpkg 2b0d001ccc8af1be383343e51d66c5ee22ee87d7aef5621f1400903f2836e0aa
fetch_haikuports_pkg zstd-1.5.7-1-x86_64.hpkg f20c71bce2961502d021e2ae5b95c994d343346b5b89bdc6eb6da0ed1df032ea
fetch_haikuports_pkg zstd_bin-1.5.7-1-x86_64.hpkg ffb0c6a40f0dafdfb1505062db6c5d77abcfc2e87917003f8f12a469d3b7a70d
fetch_haikuports_pkg zstd_devel-1.5.7-1-x86_64.hpkg e3c76f26b7e97333c50af470deb61b2e14eaf6032dd63b547c4f3c672fc86782
fetch_haikuports_pkg openssh-10.6p2-2-x86_64.hpkg c79b4ae84038e7ccdae811a5125a97c8c64602110fb9d539825fe6fa1e3e18a1
# OpenSSH 10.6p2 requires lib:libedit>=0.0.78. The build-packages pin is
# libedit 20230828, which is older than that soname.
fetch_haikuports_pkg libedit-20260512_3.1-1-x86_64.hpkg 28223979fe346853aee30f79d97061cb2337e89dbe208ec96575053cb5618c85
fetch_haikuports_pkg libedit_devel-20260512_3.1-1-x86_64.hpkg 05a4f0bcbfb7954d84491d963b06cda26bac8ec119cdfb4cc4a2c519627333da

mapfile -t needed < <(r5_pkg_list image)
if [[ "${#needed[@]}" -eq 0 ]]; then
	echo "ERROR: no image packages in $R5_PKG_LIST" >&2
	exit 1
fi
for name in "${needed[@]}"; do
	src="$(r5_pkg_fetch "$name")" || exit 1
	r5_copy_if_changed "$src" "$DL/$name"
done

# r5servo keeps its own pin (Aomi part 2); the local Servo build output is
# taken when its hash matches.
# shellcheck source=/dev/null
. "$ROOT/distro/servo/r5servo.sha256"
r5servo_local="${SERVO_SRC:-$HOME/r5os/servo-build}/r5servo-out/$R5SERVO_PKG"
if r5_pkg_hash_ok "$r5servo_local" "$R5SERVO_SHA256" \
		&& ! r5_pkg_hash_ok "$R5_PKG_CACHE/$R5SERVO_PKG" "$R5SERVO_SHA256"; then
	mkdir -p "$R5_PKG_CACHE"
	cp -f "$r5servo_local" "$R5_PKG_CACHE/$R5SERVO_PKG"
fi
src="$(r5_pkg_fetch "$R5SERVO_PKG" "$R5SERVO_SHA256" "$R5SERVO_URL")" || exit 1
r5_copy_if_changed "$src" "$DL/$R5SERVO_PKG"
needed+=("$R5SERVO_PKG")

# The staging tree of a build-only library belongs to one package version.
# Its name is in <stage>.from; a new pin unpacks the tree again (31 Dec 2026:
# until then an old library stayed in use after the pin had moved).
staging_is() {
	[[ -f "$1/develop/lib/$2" && "$(cat "$1.from" 2> /dev/null)" == "$3" ]]
}


unpack_staging() {
	rm -rf "$1.new"
	mkdir -p "$1.new"
	"$PKG_TOOL" extract -C "$1.new" "$4"
	# the file keeps the time of its package; Jam has to see that it is new
	touch "$1.new/develop/lib/$2"
	rm -rf "$1"
	mv "$1.new" "$1"
	echo "$3" > "$1.from"
}


# Skia is build-only: app_server links the staging tree of
# distro/skia/pack-skia.sh. The tree is that of the pinned package.
SKIA_STAGE="$HOME/r5os/skia-build/pkg-root"
PKG_TOOL="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
for name in $(r5_pkg_list skia); do
	src="$(r5_pkg_fetch "$name")" || exit 1
	if ! staging_is "$SKIA_STAGE" "libskia.a" "$name"; then
		if [[ ! -x "$PKG_TOOL" ]]; then
			echo "ERROR: $PKG_TOOL missing; cannot unpack $name" >&2
			exit 1
		fi
		unpack_staging "$SKIA_STAGE" "libskia.a" "$name" "$src"
		echo "skia staging tree unpacked from $name"
	fi
done
# PDFium is build-only too: the PDF translator links the staging tree of
# distro/pdfium/pack-pdfium.sh. The tree is that of the pinned package.
PDFIUM_STAGE="$HOME/r5os/pdfium-build/pkg-root"
for name in $(r5_pkg_list pdfium); do
	src="$(r5_pkg_fetch "$name")" || exit 1
	if ! staging_is "$PDFIUM_STAGE" "libpdfium.a" "$name"; then
		if [[ ! -x "$PKG_TOOL" ]]; then
			echo "ERROR: $PKG_TOOL missing; cannot unpack $name" >&2
			exit 1
		fi
		unpack_staging "$PDFIUM_STAGE" "libpdfium.a" "$name" "$src"
		echo "pdfium staging tree unpacked from $name"
	fi
done
# Older r5servo packages: only the pinned one stays in the repository.
rm -f "$DL/r5servo-0.8.0-1-x86_64.hpkg" "$DL/r5servo-0.8.0-2-x86_64.hpkg" \
	"$DL/r5servo-0.8.0-3-x86_64.hpkg" "$DL/r5servo-0.8.0-4-x86_64.hpkg" \
	"$DL/r5servo-0.8.0-5-x86_64.hpkg" "$DL/r5servo-0.8.0-6-x86_64.hpkg" \
	"$DL/r5servo-0.8.0-7-x86_64.hpkg" \
	"$DL/r5servo-0.9.0-1-x86_64.hpkg" "$DL/r5servo-0.9.0-2-x86_64.hpkg" \
	"$DL/r5servo-0.9.0-3-x86_64.hpkg" "$DL/r5servo-0.9.0-4-x86_64.hpkg" \
	"$DL/r5servo-0.9.0-5-x86_64.hpkg" "$DL/r5servo-0.9.0-6-x86_64.hpkg"
rm -f "$DL/mesa-25.3.6-1-x86_64.hpkg" "$DL/mesa-25.3.6-2-x86_64.hpkg" "$DL/mesa-25.3.6-3-x86_64.hpkg" "$DL/mesa-25.3.6-4-x86_64.hpkg" "$DL/mesa-25.3.6-5-x86_64.hpkg" "$DL/mesa-25.3.6-6-x86_64.hpkg" "$DL/mesa_zink-25.3.6-1-x86_64.hpkg" \
	"$DL/mesa_radv-25.3.6-1-x86_64.hpkg" "$DL/mesa_radv-25.3.6-2-x86_64.hpkg" \
	"$DL/mesa_radv-25.3.6-3-x86_64.hpkg" "$DL/mesa_radv-25.3.6-4-x86_64.hpkg" "$DL/mesa_radv-25.3.6-5-x86_64.hpkg" "$DL/mesa_radv-25.3.6-6-x86_64.hpkg" "$DL/mesa_radv-25.3.6-7-x86_64.hpkg" "$DL/mesa_radv-25.3.6-8-x86_64.hpkg" "$DL/mesa_radv-25.3.6-9-x86_64.hpkg" "$DL/mesa_radv-25.3.6-10-x86_64.hpkg" "$DL/mesa_radv-25.3.6-11-x86_64.hpkg" "$DL/mesa_radv-25.3.6-12-x86_64.hpkg" "$DL/mesa_radv-25.3.6-13-x86_64.hpkg" \
	"$DL/mesa_lavapipe-25.3.6-2-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-3-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-4-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-5-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-6-x86_64.hpkg" \
	"$DL/libdrm-2.4.124-1-x86_64.hpkg" "$DL/libdrm-2.4.124-2-x86_64.hpkg" "$DL/libdrm-2.4.124-3-x86_64.hpkg" "$DL/libdrm-2.4.124-4-x86_64.hpkg" \
	"$DL/libdrm-2.4.124-5-x86_64.hpkg" "$DL/libdrm-2.4.124-6-x86_64.hpkg" "$DL/libdrm-2.4.124-7-x86_64.hpkg" \
	"$DL/mesa-25.3.6-7-x86_64.hpkg" "$DL/mesa_devel-25.3.6-1-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-7-x86_64.hpkg" "$DL/mesa_radv-25.3.6-14-x86_64.hpkg" \
	"$DL/mesa-26.3.2-1-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-1-x86_64.hpkg" "$DL/mesa_radv-26.3.2-1-x86_64.hpkg" \
	"$DL/mesa-26.3.2-2-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-2-x86_64.hpkg" "$DL/mesa_radv-26.3.2-2-x86_64.hpkg" \
	"$DL/mesa-26.3.2-3-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-3-x86_64.hpkg" "$DL/mesa_radv-26.3.2-3-x86_64.hpkg" "$DL/mesa_anv-26.3.2-3-x86_64.hpkg" \
	"$DL/mesa-26.3.2-4-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-4-x86_64.hpkg" "$DL/mesa_radv-26.3.2-4-x86_64.hpkg" "$DL/mesa_anv-26.3.2-4-x86_64.hpkg" \
	"$DL/mesa-26.3.2-5-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-5-x86_64.hpkg" "$DL/mesa_radv-26.3.2-5-x86_64.hpkg" "$DL/mesa_anv-26.3.2-5-x86_64.hpkg" \
	"$DL/mesa-26.3.2-6-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-6-x86_64.hpkg" "$DL/mesa_radv-26.3.2-6-x86_64.hpkg" "$DL/mesa_anv-26.3.2-6-x86_64.hpkg" \
	"$DL/mesa-26.3.2-7-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-7-x86_64.hpkg" "$DL/mesa_radv-26.3.2-7-x86_64.hpkg" "$DL/mesa_anv-26.3.2-7-x86_64.hpkg" \
	"$DL/mesa-26.3.2-8-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-8-x86_64.hpkg" "$DL/mesa_radv-26.3.2-8-x86_64.hpkg" "$DL/mesa_anv-26.3.2-8-x86_64.hpkg" \
	"$DL/mesa-26.3.2-9-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-9-x86_64.hpkg" "$DL/mesa_radv-26.3.2-9-x86_64.hpkg" "$DL/mesa_anv-26.3.2-9-x86_64.hpkg" \
	"$DL/mesa-26.3.2-10-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-10-x86_64.hpkg" "$DL/mesa_radv-26.3.2-10-x86_64.hpkg" "$DL/mesa_anv-26.3.2-10-x86_64.hpkg" \
	"$DL/mesa-26.3.2-11-x86_64.hpkg" "$DL/mesa_lavapipe-26.3.2-11-x86_64.hpkg" "$DL/mesa_radv-26.3.2-11-x86_64.hpkg" "$DL/mesa_anv-26.3.2-11-x86_64.hpkg" \
	"$DL/libdrm-2.4.134-1-x86_64.hpkg" "$DL/libdrm-2.4.134-2-x86_64.hpkg" "$DL/libdrm-2.4.134-3-x86_64.hpkg" "$DL/libdrm-2.4.134-4-x86_64.hpkg" "$DL/libdrm-2.4.134-5-x86_64.hpkg" "$DL/libdrm-2.4.134-6-x86_64.hpkg" "$DL/libdrm-2.4.134-7-x86_64.hpkg" "$DL/libdrm-2.4.134-8-x86_64.hpkg" "$DL/libdrm-2.4.134-9-x86_64.hpkg" \
	"$DL/vulkan_loader-1.4.367-2-x86_64.hpkg" "$DL/vulkan_loader-1.4.367-3-x86_64.hpkg" "$DL/vulkan_loader-1.4.367-4-x86_64.hpkg" "$DL/vulkan_loader-1.4.367-5-x86_64.hpkg" \
	"$DL/vulkan_tools-1.4.367-1-x86_64.hpkg" "$DL/vulkan_tools-1.4.367-2-x86_64.hpkg" \
	"$DL/vulkanteapot-1.0.0-1-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-2-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-3-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-4-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-5-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-6-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-7-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-8-x86_64.hpkg"

# The HaikuPorts list itself: scripts/pin-haikuports-list.sh (#4968), also
# run by apply-overlay.sh before tree-owner.sh end.
bash "$ROOT/scripts/pin-haikuports-list.sh" "$HAIKU"

list="$(mktemp)"
if [[ -f "$CACHE" ]]; then
	"$REPO_TOOL" list -f "$CACHE" \
		| sed -n 's/^[[:space:]]*\(.*\.hpkg\)$/\1/p' \
		| grep -v -E '^(mesa|mesa_devel|mesa_swpipe|mesa_source)-22\.0\.5-3-' \
		| grep -v -E '^vulkan_loader-1\.4\.367-1-' \
		| grep -v -E '^mesa_radv-25\.3\.6-4-' \
		| grep -v -E '^(libsdl2|libsdl2_devel|libsdl3|libsdl3_devel)-' \
		| grep -v -E '^(openssl3|openssl3_devel|ca_root_certificates|zstd|zstd_bin|zstd_devel|openssh|libedit|libedit_devel)-' \
		> "$list"
	cat > "$DL/r5-haikuports.repo.new.info" <<'EOF'
name HaikuPorts-BuildPackages
vendor "Haiku Project"
summary "The HaikuPorts/Build-Packages repository"
priority 1
baseurl https://eu.hpkg.haiku-os.org/haikuports/master/build-packages
identifier https://eu.hpkg.haiku-os.org/haikuports/master/build-packages/
architecture x86_64
EOF
	for name in "${hpinned[@]}"; do
		echo "$name" >> "$list"
	done
	# package_repo update reads the info next to its output file.
	"$REPO_TOOL" update -C "$DL" -q -t "$CACHE" "$OUT.new" "$list"
	r5_replace_if_changed "$OUT.new" "$OUT"
else
	# The extracted repository cache is not always on disk. The repo file
	# from the last successful pin still lists every other package, so
	# rebuild it from that list and the security packages fetched above.
	echo "haikuports cache missing; updating $OUT from itself" >&2
	if [[ -f "$OUT" ]]; then
		"$REPO_TOOL" list -f "$OUT" \
			| sed -n 's/^[[:space:]]*\(.*\.hpkg\)$/\1/p' \
			| grep -v -E '^(mesa|mesa_devel|mesa_swpipe|mesa_source)-22\.0\.5-3-' \
			| grep -v -E '^vulkan_loader-1\.4\.367-1-' \
			| grep -v -E '^mesa_radv-25\.3\.6-4-' \
			| grep -v -E '^(libsdl2|libsdl2_devel|libsdl3|libsdl3_devel)-' \
			| grep -v -E '^(openssl3|openssl3_devel|ca_root_certificates|zstd|zstd_bin|zstd_devel|openssh|libedit|libedit_devel)-' \
			> "$list"
		cat > "$DL/r5-haikuports.repo.new.info" <<'EOF'
name HaikuPorts-BuildPackages
vendor "Haiku Project"
summary "The HaikuPorts/Build-Packages repository"
priority 1
baseurl https://eu.hpkg.haiku-os.org/haikuports/master/build-packages
identifier https://eu.hpkg.haiku-os.org/haikuports/master/build-packages/
architecture x86_64
EOF
		for name in "${hpinned[@]}"; do
			echo "$name" >> "$list"
		done
		updated="$DL/r5-haikuports.repo.new"
		"$REPO_TOOL" update -C "$DL" -q -t "$OUT" "$updated" "$list"
		r5_replace_if_changed "$updated" "$OUT"
	fi
fi
rm -f "$list"

# Official packages stay in a Haiku Project repository. R5 packages use
# another repository because package_repo rejects a mixed vendor.
cat > "$DL/r5-opengl.repo.info" <<'EOF'
name R5OpenGL
vendor "R5OS"
summary "R5OS OpenGL packages"
priority 1
baseurl https://eu.hpkg.haiku-os.org/haikuports/master/build-packages
identifier tag:r5os.local,2026:repositories/opengl/x86_64
architecture x86_64
EOF
# R5 builds vulkan_loader. The HaikuPorts copy stays out of this repository.
r5pkgs=()
for name in "${needed[@]}"; do
	r5pkgs+=("$DL/$name")
done
"$REPO_TOOL" create -q "$DL/r5-opengl.repo.info" "${r5pkgs[@]}"
# create always writes a file named "repo" next to the info file.
r5_replace_if_changed "$DL/repo" "$DL/r5-opengl.repo"
echo "repo $OUT"
echo "repo $DL/r5-opengl.repo"
"$REPO_TOOL" list -f "$OUT" | grep -E 'mesa|libglvnd|llvm2[0-9]' || echo "no mesa 22 in haikuports cache"
"$REPO_TOOL" list -f "$DL/r5-opengl.repo" | sed -n 's/^[[:space:]]*\(.*\.hpkg\)$/\1/p'
