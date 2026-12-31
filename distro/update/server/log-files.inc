// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The log files of a test start, one list for two readers:
// scripts/read-stick-logs.py (a USB stick) and the update service (the
// test channel, docs/design/X1-TEST-UPDATER.md, "Collecting results").
// Between the two R5 markers: one file per line, a path on the boot volume
// and the name it gets, separated by a tab. The first hit wins for a name.
// Lines that start with # are notes.
// Since the home layout of 9 Dec 2026 the administrator's files are in
// home/users/user, root's in system/var/root and the driver settings in
// system/settings/kernel/drivers. The driver settings are no longer looked
// for in home/config (#5165); other old places stay listed for a disk from
// before that layout.
R"R5(
system/var/log/syslog	syslog
system/var/log/previous_syslog	previous_syslog
system/var/log/syslog.old	syslog.old
system/var/log/syslog.1	syslog.1
common/var/log/syslog	syslog
common/var/log/syslog.old	syslog.old
common/var/log/syslog.1	syslog.1
system/var/log/r5-session.log	r5-session.log
home/r5-session.log	r5-session.log
home/users/user/r5-session.log	r5-session.log
# The installer's own log (InstallLog.cpp). Root writes it, also on the
# installation medium, where the welcome screen starts the installer.
system/var/log/r5-installer.log	r5-installer.log
# M13 stick: app_server's stderr with gpu_debug (RADV, R5 DRM library)
system/var/log/app_server-stderr.log	app_server-stderr.log
home/config/cache/r5-gpu-selftest.txt	r5-gpu-selftest.txt
home/users/user/config/cache/r5-gpu-selftest.txt	r5-gpu-selftest.txt
system/var/root/config/cache/r5-gpu-selftest.txt	r5-gpu-selftest.txt
home/config/cache/r5-gpu-selftest.old.txt	r5-gpu-selftest.old.txt
home/users/user/config/cache/r5-gpu-selftest.old.txt	r5-gpu-selftest.old.txt
system/var/root/config/cache/r5-gpu-selftest.old.txt	r5-gpu-selftest.old.txt
system/settings/kernel/drivers/radeon_hd	radeon_hd
# Display Core (docs/DISPLAY-CORE.md): the fsynced report of the last two
# starts, and the marker a start that did not finish leaves.
system/settings/kernel/drivers/radeon_hd_display_core_report	display-core-report
system/settings/kernel/drivers/radeon_hd_display_core_report.prev	display-core-report.prev
system/settings/kernel/drivers/radeon_hd_display_core_marker	display-core-marker
system/settings/kernel/drivers/radeon_hd_screen_start	radeon-screen-start
system/settings/kernel/drivers/radeon_hd_start_try	radeon-start-try
system/settings/kernel/drivers/intel_extreme_start_try	intel-start-try
system/settings/kernel/drivers/radeon_hd_video_start	radeon-video-start
system/settings/kernel/drivers/intel_extreme_screen_start	intel-screen-start
system/settings/kernel/drivers/intel_extreme_video_start	intel-video-start
system/settings/kernel/drivers/intel_extreme_screen_start_try	intel-screen-start-try
system/settings/kernel/drivers/intel_extreme_screen_screen_start	intel-screen-screen-start
system/settings/kernel/drivers/intel_extreme_screen_video_start	intel-screen-video-start
system/var/log/intel_extreme-maker-failed	intel-maker-failed
system/settings/packages	packages-settings
system/settings/kernel/drivers/radeon_hd_display_core_once	display-core-once
# CS35L41 speaker stick: boot-next cs35l41 writes it (#4482).
system/settings/kernel/drivers/cs35l41	cs35l41-home
system/settings/kernel/drivers/mt7922wifi	mt7922wifi
# Intel graphics and Wi-Fi (the second AMD64 machine, step I0).
system/settings/kernel/drivers/intel_extreme	intel_extreme
system/settings/kernel/drivers/iaxwifi200	iaxwifi200
# Deskbar's add-on list (TReplicantTray). The M10 stick crashed in it.
home/config/settings/deskbar/replicants	deskbar-replicants
home/users/user/config/settings/deskbar/replicants	deskbar-replicants
system/var/root/config/settings/deskbar/replicants	deskbar-replicants
# The self-test's window and WSI files, also when check never ran. The
# self-test writes them into the home of the person it runs as (#5352).
home/win-teapot.txt	win-teapot.txt
home/users/user/win-teapot.txt	win-teapot.txt
system/var/root/win-teapot.txt	win-teapot.txt
home/win-vkcube.txt	win-vkcube.txt
home/users/user/win-vkcube.txt	win-vkcube.txt
system/var/root/win-vkcube.txt	win-vkcube.txt
home/win-glteapot.txt	win-glteapot.txt
home/users/user/win-glteapot.txt	win-glteapot.txt
system/var/root/win-glteapot.txt	win-glteapot.txt
home/win-glteapot-zink-cpu.txt	win-glteapot-zink-cpu.txt
home/users/user/win-glteapot-zink-cpu.txt	win-glteapot-zink-cpu.txt
system/var/root/win-glteapot-zink-cpu.txt	win-glteapot-zink-cpu.txt
home/wsi.txt	wsi.txt
home/users/user/wsi.txt	wsi.txt
system/var/root/wsi.txt	wsi.txt
# The standard account of the stick card (check-user).
home/users/test/config/cache/r5-gpu-selftest.txt	r5-gpu-selftest-test.txt
home/users/test/config/settings/kernel/drivers/radeon_hd	radeon_hd-test
# AMD64 stick: the CPU report, the test run and the kernel settings
# (amd64_large_pages).
home/r5-cpu.txt	r5-cpu.txt
home/users/user/r5-cpu.txt	r5-cpu.txt
home/r5-hardware.txt	r5-hardware.txt
home/users/user/r5-hardware.txt	r5-hardware.txt
home/r5-amd64-check.txt	r5-amd64-check.txt
home/users/user/r5-amd64-check.txt	r5-amd64-check.txt
system/settings/kernel/drivers/kernel	kernel-settings
system/var/log/r5-screen-test.txt	r5-screen-test.txt
)R5"
