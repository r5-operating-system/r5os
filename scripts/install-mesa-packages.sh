#!/usr/bin/env bash
# The image solver installs libglvnd and Mesa 26. This checks older Mesa stayed off.
#
#   install-mesa-packages.sh [@r5-raw|@r5-debug|@r5-anyboot]
#
# The profile (jam-r5-raw.sh passes its own) names the image that was just
# built. @r5-anyboot checks r5-os-anyboot.iso through its BFS partition, as
# check-pre-stick.py does; the raw image is stale after an anyboot build and
# gave a false "old mesa package" (13 Dec 2026). The default is the raw image.
set -eu
R5DIR="$(cd "$(dirname "$0")/.." && pwd)"
HAIKU="$R5DIR/haiku"
BFS="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
# bfs_shell here, and package below and in check-egl-vendor.py, find their
# libraries through the path of the worktree that linked them. That worktree
# can be gone (#5523, #5544).
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
BFS_ARGS=()
case "${1:-@r5-raw}" in
	@r5-raw|@r5-debug)
		IMG="$HAIKU/generated.x86_64/r5-os.image"
		;;
	@r5-anyboot)
		IMG="$HAIKU/generated.x86_64/r5-os-anyboot.iso"
		# The BFS partition's offset in the anyboot image
		# (check-pre-stick.py OFFSET, publish-release.py BFS_OFFSET).
		BFS_ARGS=(--start-offset 6291456)
		;;
	*)
		echo "mesa check skipped: no image check for profile $1"
		exit 0
		;;
esac

if [[ ! -f "$IMG" ]]; then
	echo "no image: $IMG" >&2
	exit 1
fi
echo "mesa check: $IMG"

out="$("$BFS" ${BFS_ARGS[@]+"${BFS_ARGS[@]}"} "$IMG" <<'EOF'
ls myfs/system/packages
quit
EOF
)"
printf '%s\n' "$out" | grep -E 'mesa|libglvnd|llvm2[0-9]_runtime|vulkan_loader' || true

if printf '%s\n' "$out" | grep -E -q 'mesa-22|mesa_devel-22|mesa_swpipe-22|mesa-25.3.6-1|mesa-25.3.6-2|mesa-25.3.6-3|mesa-25.3.6-4|mesa-25.3.6-5|mesa-25.3.6-6|mesa_zink-25|mesa_radv-25.3.6-1-|mesa_radv-25.3.6-2|mesa_radv-25.3.6-3|mesa_radv-25.3.6-4|mesa_radv-25.3.6-5|mesa_radv-25.3.6-6|mesa_radv-25.3.6-7|mesa_radv-25.3.6-8|mesa_radv-25.3.6-9|mesa_radv-25.3.6-10-|mesa_radv-25.3.6-11-|mesa_radv-25.3.6-12-|mesa_radv-25.3.6-13-|mesa_lavapipe-25.3.6-4|mesa_lavapipe-25.3.6-5|mesa_lavapipe-25.3.6-6|libdrm-2.4.124-1|libdrm-2.4.124-2|libdrm-2.4.124-3|libdrm-2.4.124-4|libdrm-2.4.124-5|libdrm-2.4.124-6|mesa_lavapipe-25.3.6-2|mesa_lavapipe-25.3.6-3|mesa-26.3.2-[1-9]-|mesa-26.3.2-10-|mesa-26.3.2-11-|mesa_radv-26.3.2-[1-9]-|mesa_radv-26.3.2-1[01]-|mesa_lavapipe-26.3.2-[1-9]-|mesa_lavapipe-26.3.2-1[01]-|mesa_anv-26.3.2-[1-9]-|mesa_anv-26.3.2-1[01]-|libdrm-2.4.134-[1-9]-|vulkan_loader-1.4.367-2|vulkan_loader-1.4.367-3|vulkan_loader-1.4.367-4|vulkanteapot-1.0.0-1|vulkanteapot-1.0.0-2|vulkanteapot-1.0.0-3|vulkanteapot-1.0.0-4|vulkanteapot-1.0.0-5|vulkanteapot-1.0.0-6|mesa-25\.3\.6|mesa_devel-25|mesa_lavapipe-25|mesa_radv-25|libdrm-2\.4\.124|llvm21_runtime'; then
	echo "the image still has the old mesa package" >&2
	exit 1
fi
for name in \
	libglvnd-1.7.0-1-x86_64.hpkg \
	libdrm-2.4.134-11-x86_64.hpkg \
	mesa-26.3.2-12-x86_64.hpkg \
	mesa_devel-26.3.2-1-x86_64.hpkg \
	mesa_lavapipe-26.3.2-12-x86_64.hpkg \
	mesa_radv-26.3.2-12-x86_64.hpkg \
	mesa_anv-26.3.2-12-x86_64.hpkg \
	llvm23_runtime-23.1.6-1-x86_64.hpkg \
	vulkan_loader-1.4.367-5-x86_64.hpkg \
	vulkan_tools-1.4.367-2-x86_64.hpkg \
	vulkanteapot-1.0.0-9-x86_64.hpkg
do
	if ! printf '%s\n' "$out" | grep -q "$name"; then
		echo "missing $name" >&2
		exit 1
	fi
done
echo mesa_packages_ok
# The packages are not in git (#4681); pin-mesa-packages.sh put the pinned
# copies in the download folder.
PKGDIR="$HAIKU/generated.x86_64/download"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
LEAK="$(mktemp -d)"
for name in \
	libdrm-2.4.134-11-x86_64.hpkg \
	mesa-26.3.2-12-x86_64.hpkg \
	mesa_radv-26.3.2-12-x86_64.hpkg \
	mesa_anv-26.3.2-12-x86_64.hpkg \
	mesa_lavapipe-26.3.2-12-x86_64.hpkg \
	vulkanteapot-1.0.0-9-x86_64.hpkg
do
	rm -rf "$LEAK/$name"
	mkdir -p "$LEAK/$name"
	"$PKG" extract -C "$LEAK/$name" "$PKGDIR/$name"
done
if grep -R -a -l '/home/nickr' "$LEAK"; then
	echo "a shipped package still contains /home/nickr" >&2
	exit 1
fi
rm -rf "$LEAK"
echo ok package paths
python3 "$R5DIR/scripts/check-egl-vendor.py"
