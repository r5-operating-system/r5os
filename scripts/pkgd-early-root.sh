#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# #5393: pkgman very early in the boot must not crash package_daemon.
# Root part, run by scripts/qemu-tracker-cleanup.py as TRTEST_ROOT from a
# launch job "on initial_volumes_mounted", so while package_daemon may still
# be reading the installed packages. Run:
#
#   TRTEST_GUEST=scripts/pkgd-early-guest.sh \
#   TRTEST_ROOT=scripts/pkgd-early-root.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It makes a small local package and installs it with pkgman at once, then
# removes it again. Both answers, and the package's file appearing and going,
# show that package_daemon is alive and answering (a team that sits in the
# debugger is still listed by ps). The result is the last line of
# /tmp/pkgd-early/root.txt, which the session part copies into its notes.
out=/tmp/pkgd-early
mkdir -p "$out"
chmod 755 "$out"
say() { echo "trtest: root $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/root.txt"; }
daemons() { ps | grep -c '[p]ackage_daemon'; }

# The package: one data file, no dependencies.
src=$out/src
pkg=$out/r5_early_test-1-1-any.hpkg
file=/boot/system/data/r5-early-test/readme
mkdir -p "$src/data/r5-early-test"
echo "R5 early pkgman test (#5393)" > "$src/data/r5-early-test/readme"
cat > "$src/.PackageInfo" << 'EOF'
name			r5_early_test
version			1-1
architecture	any
summary			"Early pkgman test"
description		"A package for the early pkgman test of package_daemon."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
licenses		{ "MIT" }
copyrights		{ "2026 R5 Operating System Contributors" }
provides		{ r5_early_test = 1-1 }
EOF
package create -q -C "$src" "$pkg" >> "$out/root.txt" 2>&1 \
	|| note "package create failed"

note "== pkgman install right after the disks are mounted"
note "package_daemon teams before: $(daemons)"
say "install"
start=$(date +%s)
/bin/pkgman install -y "$pkg" > "$out/install.txt" 2>&1
installStatus=$?
note "install: exit $installStatus after $(( $(date +%s) - start )) s"
sleep 3
installed=no
[ -f "$file" ] && installed=yes
note "installed file present: $installed"

note "== pkgman uninstall: package_daemon still answers"
/bin/pkgman uninstall -y r5_early_test > "$out/uninstall.txt" 2>&1
uninstallStatus=$?
note "uninstall: exit $uninstallStatus"
sleep 3
removed=no
[ -f "$file" ] || removed=yes
note "installed file gone: $removed"
note "package_daemon teams after: $(daemons)"

if [ $installStatus -eq 0 ] && [ $installed = yes ] \
		&& [ $uninstallStatus -eq 0 ] && [ $removed = yes ] \
		&& [ "$(daemons)" -ge 1 ]; then
	note "RESULT PASS"
	say "PASS"
else
	note "RESULT FAIL"
	say "FAIL"
fi
sync
