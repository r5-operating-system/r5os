#!/bin/sh
# Boot 2 of the GPU window test. Writes the settings file again. Reboots only on y.
# Boot 1's window files stay in ~/boot1. A file already there is left as it is.
keep1=$HOME/boot1
mkdir -p "$keep1"
keep_boot1() {
	name=$(basename "$1")
	if [ -f "$1" ] && [ ! -f "$keep1/$name" ]; then
		cp "$1" "$keep1/$name"
	fi
}
# The self-test writes its window files to the cache folder (#5352).
cache=$(finddir B_USER_CACHE_DIRECTORY 2>/dev/null || echo "$HOME/config/cache")
keep_boot1 "$cache/wsi.txt"
keep_boot1 "$cache/win-teapot.txt"
keep_boot1 "$cache/win-vkcube.txt"
keep_boot1 "$cache/r5-gpu-selftest.txt"
# The computer's driver settings (home layout, 9 Dec 2026): only root may
# write /boot/system/settings/kernel/drivers. An administrator's write goes
# through Login with r5-machine-file, which asks the administrator prompt.
drv_put() {
	if [ -w "$(dirname "$1")" ]; then
		cat > "$1"
	else
		r5-machine-file "kernel/drivers/$(basename "$1")" -
	fi
}
drv_rm() {
	[ -e "$1" ] || return 0
	if [ -w "$(dirname "$1")" ]; then
		rm -f "$1"
	else
		r5-machine-file --remove "kernel/drivers/$(basename "$1")"
	fi
}
file=/boot/system/settings/kernel/drivers/radeon_hd
old=$(cat "$file" 2>/dev/null || true)
{
	printf '%s\n' "$old" | grep -v '^gpu_present' | grep -v '^gpu_present_fail' \
		| grep -v '^gpu_isolation_test' \
		| grep -v '^gfx9_vmids' | grep -v '^gfx9_vmid_per_file' \
		| grep -v '^gfx9_pasid_map' | grep -v '^$'
	echo "gfx9_vmids true"
	echo "gfx9_vmid_per_file true"
	echo "gfx9_pasid_map true"
	echo "gpu_present true"
	echo "gpu_present_fail true"
} | drv_put "$file"
echo "boot 2 settings:"
cat "$file"
printf 'reboot? [y] '
read ans
if [ "$ans" = y ]; then
	shutdown -
fi
