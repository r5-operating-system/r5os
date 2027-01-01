#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Cross-build the guest stability tests in distro/tests (WSL):
#   tls_dtor_test + libtlsdtor.so  thread_local destructor after dlclose()
#                                  (GitHub #3012)
#   tls_leak_test + libtlsleak_a.so + libtlsleak_b.so + libtlsleak_big.so
#                                  TLS memory and counters across
#                                  dlopen()/dlclose() (GitHub #4700, #5337)
#   window_stress                  many windows opened and closed quickly
#                                  (GitHub #3933, #3409)
#   app_quit_stress                apps quit while app_server still closes
#                                  their windows (GitHub #3933)
#   zero_size_draw                 drawing into 0- and 1-pixel windows,
#                                  views and bitmaps, and through masks
#                                  without pixels (Skia, 6 Dec 2026)
#   bilinear_red_test              a red B_RGB32 bitmap scaled with
#                                  B_FILTER_BITMAP_BILINEAR stays red
#                                  (GitHub #4787)
#   desktop_switch_stress          sign in, switch and log out in a loop
#                                  (compose-slot race, 6 Dec 2026; root)
#   time_test                      time without a system call (performance
#                                  phase 3, scripts/perf3-guest.sh)
#   account_fixture                a standard account or guest through
#                                  Login (root; scripts/qemu-mount-owner.py)
#   session_env_check              PATH and the other SetupEnvironment
#                                  values of a program that Tracker or
#                                  Deskbar starts (GitHub #5530,
#                                  scripts/session-env-guest.sh)
#   ether_ioctl_test               ethernet ioctls with user buffers (SMAP,
#                                  scripts/ether-ioctl-guest.sh)
#   user_boundary_test             the kernel/user boundary audit fixes
#                                  (December 2026): bad addresses, ARP,
#                                  GPU, FAT, seat devices; as a standard
#                                  account and as root
#   efi_boot_test                  the firmware boot entry and BootNext
#                                  (root; scripts/efi-boot-root.sh)
#   admin_trust_test               installer audit M1 and M2 (#5051,
#                                  scripts/admin-trust-guest.sh)
#   boot_try_test                  the boot counter R5BootTry (root;
#                                  docs/BOOT-TRY.md, "Test")
#   file_panel_frame_test          a Save panel with a saved frame larger
#                                  than the screen; where it opens
#                                  (GitHub #4012,
#                                  scripts/file-panel-frame-guest.sh)
#   secret-test                    folders by reference: another
#                                  person's folder stays closed through
#                                  entry_refs, node_refs, queries, live
#                                  queries and node monitors (two standard
#                                  accounts and root; docs/MULTIUSER.md,
#                                  "Folders by reference")
#   mapped_shrink_test FILE SECONDS
#                                  a file that gets shorter while threads
#                                  read it through mmap()
#   shared_fd_unmount_test MOUNT   a file that programs share, while its file
#                                  system is forced off (GitHub #6341; root)
#   fcntl_lock_test                POSIX record locks: downgrade, upgrade
#                                  and an unlock in the middle (GitHub
#                                  #3898, scripts/fcntl-lock-guest.sh)
#   utime_ctime_test               utime() and friends mark the status
#                                  change time (GitHub #3375,
#                                  scripts/utime-ctime-guest.sh)
#   sigprof_threads_test           ITIMER_PROF and ITIMER_VIRTUAL signal
#                                  the busy threads (GitHub #3706,
#                                  scripts/sigprof-threads-guest.sh)
#   haiku_merge_test               threads that were never resumed, event
#                                  queues and timers that are over (GitHub
#                                  #6329, scripts/haiku-merge-guest.sh)
#   timer_clock_test               setting the clock while timers go off;
#                                  needs sudo and two or more processors
#                                  (GitHub #6351)
#   strtod_l_test                  strtod_l(), strtof_l() and strtold_l()
#                                  in a given locale (GitHub #3235,
#                                  scripts/strtod-l-guest.sh)
#   wcstoimax_test                 wcstoimax() and wcstoumax() (GitHub
#                                  #3025, scripts/wcstoimax-guest.sh)
#   sudo_shell_test                sudo -s in a pseudo terminal (#5200;
#                                  root; scripts/sudo-shell-guest.sh)
#   roundeven_test                 roundeven() and its float and long
#                                  double forms (GitHub #3382,
#                                  scripts/roundeven-guest.sh)
#   calendar_invoke_test           one BCalendarView; where a day is and
#                                  whether the button is still down when
#                                  it is invoked (GitHub #3726,
#                                  scripts/calendar-invoke-guest.sh)
#   pread_espipe_test              pread and pwrite on a socket or pipe
#                                  fail with ESPIPE (GitHub #3293,
#                                  scripts/pread-espipe-guest.sh)
#   ui_probe                       modifiers() and the windows on screen
#                                  of an application, menus included
#                                  (GitHub #3270, #3402, #3801)
#   spinner_click_test             one BSpinner; where its + button is
#                                  and every value (GitHub #3698,
#                                  scripts/spinner-click-guest.sh)
#   touch_view_test                what a view gets of two fingers: pinch,
#                                  scroll and every finger (GitHub #5813,
#                                  scripts/touch-guest.sh)
#   rich_text_pictures_test        a picture in a BRichTextView through a
#                                  draft and through copy and paste
#   power_hold_test                holds while the power service is busy
#                                  (GitHub #5596; root;
#                                  scripts/power-hold-root.sh)
#   setlocale_stress               setlocale(), numbers from streams and
#                                  strcoll() from several threads (GitHub
#                                  #5620, scripts/setlocale-race-guest.sh)
#   bfs_fdatasync_test             what fsync(), O_SYNC and O_DSYNC wrote is
#                                  there after a crash (GitHub #6075; root;
#                                  scripts/bfs-sync-write-guest.sh)
#   unmap_read_stress              memory unmapped in one thread while
#                                  others read a file into memory behind
#                                  it (GitHub #5916,
#                                  scripts/unmap-read-guest.sh)
#   short_write_test               a write into an existing file that
#                                  stops early keeps the end of the file
#                                  (GitHub #5924; root;
#                                  scripts/bfs-short-write-guest.sh)
#   tls_room_test + libtlsroom_small.so + libtlsroom_big.so +
#   libtlsroom_ie.so + libtlsroom_iebig.so + libtlsroom_base.so +
#   libtlsroom_user.so
#                                  every thread has room for thread-local
#                                  data (GitHub #6615,
#                                  scripts/tls-room-guest.sh)
#   clone_rights_test              a clone of a read-only file mapping
#                                  does not become writable (GitHub #6573,
#                                  scripts/clone-rights-guest.sh)
#   fork_area_test                 fork() copies an area after a clone that
#                                  was refused, and a locked area (GitHub
#                                  #6574; root;
#                                  scripts/kernel-fork-timer-unmount-root.sh)
#   cpu_timer_thread_exit_test     threads that exit while a CPU-time timer
#                                  runs; two or more processors (GitHub
#                                  #6575; the same script)
#   forced_unmount_test            a forced unmount of a volume that a
#                                  program or a mapped file uses (GitHub
#                                  #6579; root; the same script)
#   bfs_attr_mapped_test           an attribute whose data is a mapped part of
#                                  the same file; two processors (GitHub
#                                  #6577; scripts/bfs-attr-mapped-root.sh)
#   stack_tile_close_test          windows that close during Stack and Tile
#                                  (GitHub #6576;
#                                  scripts/stack-tile-close-guest.sh)
#   bfs_index_race_test            files closed and removed at the same time;
#                                  a query must find only what matches
#                                  (GitHub #6071; root;
#                                  scripts/bfs-index-race-guest.sh)
#   truncate_sync_test             files cut and written again while another
#                                  thread calls sync() (GitHub #5937; root;
#                                  scripts/truncate-sync-guest.sh)
#   fd_position_test               threads and programs that share one
#                                  descriptor (GitHub #6156)
#   r5_sleep_test                  a driver for the kernel that keeps the
#                                  computer awake when it is told to (root;
#                                  scripts/sleep-root.sh, STAB_SLEEP)
#   multicast_ping_test            a network card keeps receiving when a
#                                  multicast address is added or removed
#                                  while packets come in (root;
#                                  scripts/sleep-root.sh, STAB_SLEEP)
# They link against the libraries of the last jam in the shared tree, so
# build the image first. The programs are not part of the image; copy them
# into a private image copy with bfs_shell.
#
# Usage: scripts/build-stability-tests.sh [OUT]
set -eu
HAIKU=$HOME/r5os/haiku
WIN="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$HOME/r5os/stability-tests}"
CXX="$HAIKU/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-g++"
LIBS="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"

mkdir -p "$OUT"
"$CXX" -O2 -Wall -shared -fPIC -o "$OUT/libtlsdtor.so" \
	"$WIN/distro/tests/libroot/tls_dtor_lib.cpp"
"$CXX" -O2 -Wall -o "$OUT/tls_dtor_test" \
	"$WIN/distro/tests/libroot/tls_dtor_test.cpp"
"$CXX" -O2 -Wall -shared -fPIC -o "$OUT/libtlsleak_a.so" \
	"$WIN/distro/tests/libroot/tls_leak_lib.cpp"
"$CXX" -O2 -Wall -shared -fPIC -o "$OUT/libtlsleak_b.so" \
	"$WIN/distro/tests/libroot/tls_leak_lib.cpp"
"$CXX" -O2 -Wall -shared -fPIC -o "$OUT/libtlsleak_big.so" \
	"$WIN/distro/tests/libroot/tls_leak_big_lib.cpp"
"$CXX" -O2 -Wall -o "$OUT/tls_leak_test" \
	"$WIN/distro/tests/libroot/tls_leak_test.cpp"
tls_room_lib() {
	name=$1
	shift
	"$CXX" -O2 -Wall -shared -fPIC -o "$OUT/libtlsroom_$name.so" "$@" \
		"$WIN/distro/tests/libroot/tls_room_lib.cpp"
}
tls_room_lib small -DDATA_SIZE=400
tls_room_lib big -DDATA_SIZE=2097152
tls_room_lib ie -DDATA_SIZE=20000 -DINITIAL_EXEC
tls_room_lib iebig -DDATA_SIZE=2097152 -DINITIAL_EXEC
tls_room_lib base -DDATA_SIZE=90000 -DSHARED_DATA=1
tls_room_lib user -DDATA_SIZE=90000 -DSHARED_DATA=2 -DINITIAL_EXEC \
	-Wl,--no-as-needed -L"$OUT" -ltlsroom_base -Wl,-rpath,'$ORIGIN'
"$CXX" -O2 -Wall -o "$OUT/tls_room_test" \
	"$WIN/distro/tests/libroot/tls_room_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/time_test" \
	"$WIN/distro/tests/libroot/time_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/ether_ioctl_test" \
	-I"$HAIKU/headers/private/net" -I"$HAIKU/headers/os/drivers" \
	"$WIN/distro/tests/kernel/ether_ioctl_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/user_boundary_test" \
	-I"$HAIKU/headers/private/net" -I"$HAIKU/headers/os/drivers" \
	-I"$HAIKU/headers/os/device" \
	-I"$WIN/distro/graphics/headers/private/r5gpu" \
	"$WIN/distro/tests/kernel/user_boundary_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/window_stress" \
	"$WIN/distro/tests/app_server/window_stress.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/app_quit_stress" \
	"$WIN/distro/tests/app_server/app_quit_stress.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/zero_size_draw" \
	"$WIN/distro/tests/app_server/zero_size_draw.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/bilinear_red_test" \
	"$WIN/distro/tests/app_server/bilinear_red_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/desktop_switch_stress" \
	-I"$WIN/distro/admin" -I"$HAIKU/headers/private/app" \
	"$WIN/distro/tests/app_server/desktop_switch_stress.cpp" \
	-L"$LIBS/kits" -L"$(dirname "$(find "$LIBS" -name libr5admin.so | head -1)")" \
	-lbe -lr5admin
"$CXX" -O2 -Wall -o "$OUT/account_fixture" \
	-I"$WIN/distro/admin" \
	"$WIN/distro/tests/login/account_fixture.cpp" \
	-L"$LIBS/kits" -L"$(dirname "$(find "$LIBS" -name libr5admin.so | head -1)")" \
	-lbe -lr5admin
"$CXX" -O2 -Wall -o "$OUT/session_env_check" \
	"$WIN/distro/tests/login/session_env_check.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/mime_own_changes_test" \
	"$WIN/distro/tests/storage/mime_own_changes_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/efi_boot_test" \
	-I"$WIN/distro/admin" -I"$HAIKU/headers/private/drivers" \
	-I"$HAIKU/headers/os/drivers" -I"$HAIKU/headers/private/storage" \
	"$WIN/distro/tests/kernel/efi_boot_test.cpp" \
	-L"$LIBS/kits" -L"$(dirname "$(find "$LIBS" -name libr5admin.so | head -1)")" \
	-lbe -lr5admin
"$CXX" -O2 -Wall -o "$OUT/admin_trust_test" \
	-I"$WIN/distro/admin" \
	"$WIN/distro/tests/kernel/admin_trust_test.cpp" \
	-L"$LIBS/kits" -L"$(dirname "$(find "$LIBS" -name libr5admin.so | head -1)")" \
	-lbe -lr5admin
"$CXX" -O2 -Wall -o "$OUT/power_hold_test" \
	-I"$WIN/distro/power/lib" \
	"$WIN/distro/tests/kernel/power_hold_test.cpp" \
	-L"$LIBS/kits" -L"$(dirname "$(find "$LIBS" -name libr5power.so | head -1)")" \
	-lbe -lr5power
"$CXX" -O2 -Wall -o "$OUT/boot_try_test" \
	-I"$HAIKU/headers/private/drivers" -I"$HAIKU/headers/os/drivers" \
	"$WIN/distro/tests/kernel/boot_try_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/fcntl_lock_test" \
	"$WIN/distro/tests/kernel/fcntl_lock_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/strtod_l_test" \
	"$WIN/distro/tests/kernel/strtod_l_test.cpp" \
	-L"$LIBS/system/libroot" -lroot
"$CXX" -O2 -Wall -std=c++17 -o "$OUT/setlocale_stress" \
	"$WIN/distro/tests/libroot/setlocale_stress.cpp"
"$CXX" -O2 -Wall -o "$OUT/utime_ctime_test" \
	"$WIN/distro/tests/kernel/utime_ctime_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/wcstoimax_test" \
	"$WIN/distro/tests/kernel/wcstoimax_test.cpp" \
	-L"$LIBS/system/libroot" -lroot
"$CXX" -O2 -Wall -o "$OUT/secret-test" \
	"$WIN/distro/tests/kernel/secret_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/file_panel_frame_test" \
	"$WIN/distro/tests/interface/file_panel_frame_test.cpp" \
	-L"$LIBS/kits" -L"$LIBS/kits/tracker" -lbe -ltracker
"$CXX" -O2 -Wall -o "$OUT/sudo_shell_test" \
	-I"$WIN/distro/admin" -I"$WIN/distro/security" \
	"$WIN/distro/tests/sudo/sudo_shell_test.cpp" \
	-L"$LIBS/kits" -L"$(dirname "$(find "$LIBS" -name libr5admin.so | head -1)")" \
	-L"$(dirname "$(find "$LIBS" -name libr5security.so | head -1)")" \
	-lbe -lr5admin -lr5security
"$CXX" -O2 -Wall -o "$OUT/roundeven_test" \
	"$WIN/distro/tests/kernel/roundeven_test.cpp" \
	-L"$LIBS/system/libroot" -lroot
"$CXX" -O2 -Wall -o "$OUT/calendar_invoke_test" \
	-I"$HAIKU/headers/private/shared" \
	"$WIN/distro/tests/interface/calendar_invoke_test.cpp" \
	"$LIBS/kits/shared/libshared.a" -L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/pread_espipe_test" \
	"$WIN/distro/tests/kernel/pread_espipe_test.cpp" \
	-L"$LIBS/system/libnetwork" -lnetwork
"$CXX" -O2 -Wall -o "$OUT/sigprof_threads_test" \
	"$WIN/distro/tests/kernel/sigprof_threads_test.cpp" \
	-L"$LIBS/system/libroot" -lroot
"$CXX" -O2 -Wall -I"$HAIKU/headers/private/system" \
	-I"$HAIKU/headers/private/system/arch/x86_64" \
	-o "$OUT/haiku_merge_test" \
	"$WIN/distro/tests/kernel/haiku_merge_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/timer_clock_test" \
	"$WIN/distro/tests/kernel/timer_clock_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/bfs_fdatasync_test" \
	"$WIN/distro/tests/kernel/bfs_fdatasync_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/unmap_read_stress" \
	"$WIN/distro/tests/kernel/unmap_read_stress.cpp"
"$CXX" -O2 -Wall -o "$OUT/clone_rights_test" \
	"$WIN/distro/tests/kernel/clone_rights_test.cpp"
"$CXX" -O2 -Wall -I"$HAIKU/headers/private/system" \
	-I"$HAIKU/headers/private/system/arch/x86_64" \
	-o "$OUT/fork_area_test" \
	"$WIN/distro/tests/kernel/fork_area_test.cpp"
"$CXX" -O2 -Wall -x c++ -o "$OUT/cpu_timer_thread_exit_test" \
	"$WIN/distro/tests/kernel/cpu_timer_thread_exit_test.c"
"$CXX" -O2 -Wall -o "$OUT/forced_unmount_test" \
	"$WIN/distro/tests/kernel/forced_unmount_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/short_write_test" \
	"$WIN/distro/tests/kernel/short_write_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/bfs_attr_mapped_test" \
	"$WIN/distro/tests/kernel/bfs_attr_mapped_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/bfs_index_race_test" \
	"$WIN/distro/tests/kernel/bfs_index_race_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/truncate_sync_test" \
	"$WIN/distro/tests/kernel/truncate_sync_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/fd_position_test" \
	"$WIN/distro/tests/kernel/fd_position_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/multicast_ping_test" \
	"$WIN/distro/tests/kernel/multicast_ping_test.cpp" \
	-L"$LIBS/system/libnetwork" -lnetwork
"$CXX" -O2 -Wall -o "$OUT/ui_probe" \
	-I"$HAIKU/headers/private/interface" \
	"$WIN/distro/tests/app_server/ui_probe.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/stack_tile_close_test" \
	-I"$HAIKU/headers/private/app" -I"$HAIKU/headers/private/interface" \
	"$WIN/distro/tests/app_server/stack_tile_close_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/spinner_click_test" \
	-I"$HAIKU/headers/private/interface" \
	"$WIN/distro/tests/interface/spinner_click_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -I"$HAIKU/headers/private/system" \
	-I"$HAIKU/headers/private/system/arch/x86_64" \
	-o "$OUT/shared_fd_unmount_test" \
	"$WIN/distro/tests/kernel/shared_fd_unmount_test.cpp" -lbe
"$CXX" -O2 -Wall -o "$OUT/mapped_shrink_test" \
	"$WIN/distro/tests/kernel/mapped_shrink_test.cpp"
"$CXX" -O2 -Wall -o "$OUT/touch_view_test" \
	-I"$WIN/distro/rest/headers/os/interface" \
	"$WIN/distro/tests/interface/touch_view_test.cpp" \
	-L"$LIBS/kits" -lbe
"$CXX" -O2 -Wall -o "$OUT/rich_text_pictures_test" \
	-I"$WIN/distro/ui" \
	"$WIN/distro/tests/interface/rich_text_pictures_test.cpp" \
	-L"$LIBS/kits" -L"$(dirname "$(find "$LIBS" -name libr5ui.so | head -1)")" \
	-lbe -lr5ui -Wl,--allow-shlib-undefined

# A driver, linked as the rule KernelAddon does it (build/jam/KernelRules)
includes=
for folder in private/kernel private/kernel/arch/x86 private/libroot \
		private/shared private/system private/system/arch/x86_64 \
		private/drivers private os os/drivers os/kernel os/support os/storage \
		posix; do
	includes="$includes -I$HAIKU/headers/$folder"
done
"$CXX" -O2 -Wall -Wno-multichar -ffreestanding -fno-exceptions \
	-fno-use-cxa-atexit -fno-strict-aliasing -mno-red-zone -mno-avx \
	-fno-omit-frame-pointer -fPIC -D_KERNEL_MODE -DARCH_x86_64 \
	-I"$HAIKU/build/config_headers" $includes \
	-shared -nostdlib -Xlinker --no-undefined -Xlinker -soname=r5_sleep_test \
	-Bsymbolic-functions -Wl,--hash-style=sysv -z max-page-size=0x1000 \
	-o "$OUT/r5_sleep_test" "$WIN/distro/tests/kernel/r5_sleep_test.cpp" \
	"$LIBS/system/kernel/kernel.so" "$LIBS/system/glue/haiku_version_glue.o"
ls -l "$OUT"
