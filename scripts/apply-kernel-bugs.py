#!/usr/bin/env python3
"""Copy R5OS kernel sources over the Haiku tree. Jam and launch hooks stay."""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")


def install_kernel_sources() -> None:
    root = pathlib.Path(__file__).resolve().parents[1]
    files = (
        "build/config_headers/kernel_debug_config.h",
        "src/add-ons/kernel/network/stack/utility.cpp",
        "src/system/kernel/arch/x86/arch_timer.cpp",
        "src/system/kernel/arch/x86/timers/x86_apic.cpp",
        "headers/private/kernel/arch/x86/arch_cpu.h",
        "src/system/kernel/arch/x86/arch_cpu.cpp",
        "src/system/kernel/arch/x86/arch_system_info.cpp",
        "src/system/kernel/arch/x86/arch_vm.cpp",
        "src/system/kernel/arch/x86/r5_direct_map.cpp",
        "src/system/kernel/arch/x86/paging/64bit/paging.h",
        "src/system/kernel/arch/x86/paging/64bit/X86PagingMethod64Bit.h",
        "src/system/kernel/arch/x86/paging/64bit/X86PagingMethod64Bit.cpp",
        "src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.h",
        "src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.cpp",
        "headers/private/kernel/vm/VMTranslationMap.h",
        "headers/private/kernel/ksignal.h",
        "headers/private/kernel/tracing.h",
        # R5: SSIZE_MAX and the address limits are long on 64 bit (issue #3830)
        "headers/config/types.h",
        "headers/private/kernel/arch/x86/arch_altcodepatch.h",
        "headers/private/kernel/arch/user_memory.h",
        "headers/private/kernel/thread_types.h",
        "src/system/kernel/arch/x86/asm_offsets.cpp",
        "src/system/kernel/arch/x86/64/interrupts.S",
        "src/system/kernel/arch/x86/64/arch.S",
        # R5: MSR reads and writes that survive a #GP (issue #5259)
        "headers/private/kernel/arch/x86/r5_msr.h",
        # R5: the ACPI processor handshake, once before the cpufreq and
        # cpuidle modules (issue #5614, distro/kernel/x86/r5_acpi_processor.cpp)
        "headers/private/kernel/arch/x86/r5_acpi_processor.h",
        "src/system/kernel/arch/x86/64/stubs.S",
        "src/system/kernel/arch/x86/64/thread.cpp",
        # R5: a #GP under user_memcpy()'s fault handler (a non-canonical
        # address) returns B_BAD_ADDRESS instead of a panic (kernel audit)
        "src/system/kernel/arch/x86/64/descriptors.cpp",
        # R5: port messages are wiped when freed (issue #5043); only the
        # team that owns or made a port, or uid 0, reads, closes, deletes
        # or gives it away, and _kern_r5_read_port_with_info_etc() (accounts
        # audit P2, docs/KERNEL.md "Ports")
        "src/system/kernel/port.cpp",
        "headers/private/kernel/port.h",
        "src/system/kernel/signal.cpp",
        "src/system/kernel/team.cpp",
        "src/system/kernel/thread.cpp",
        # R5: the CPU-time timers (ITIMER_PROF, ITIMER_VIRTUAL) stay listed
        # while set, so the scheduler arms them again (issue #3706)
        "src/system/kernel/UserEvent.cpp",
        "src/system/kernel/UserTimer.cpp",
        "headers/private/kernel/UserTimer.h",
        "src/system/kernel/timer.cpp",
        "src/system/kernel/vm/vm.cpp",
        "headers/private/kernel/vm/vm.h",
        # R5: out-of-memory handling (docs/KERNEL.md, "Out of memory")
        "headers/private/kernel/r5_oom.h",
        "headers/private/kernel/vm/VMAddressSpace.h",
        "src/system/kernel/system_info.cpp",
        "src/system/kernel/vm/vm_page.cpp",
        "headers/private/kernel/arch/vm.h",
        "src/system/runtime_loader/arch/x86_64/arch_relocate.cpp",
        "src/system/runtime_loader/export.cpp",
        # R5: a uid 0 team loads add-ons only from the system folders
        # (audit R1, R4, R8; the TLS snippet was in the copy before, but the
        # file was not in this list)
        "src/system/runtime_loader/elf_load_image.cpp",
        # air/OS b0afd6c: PT_GNU_RELRO read-only after relocation
        "src/system/runtime_loader/images.cpp",
        "src/system/runtime_loader/images.h",
        "headers/private/file_systems/QueryParser.h",
        "headers/private/runtime_loader/runtime_loader.h",
        "src/system/libroot/os/thread.c",
        "src/system/libroot/posix/pthread/pthread.cpp",
        "src/system/libroot/posix/time/timer_support.cpp",
        # R5: clock_gettime in nanoseconds from the TSC (x86_64)
        "src/system/libroot/posix/time/clock_support.cpp",
        # R5: TSCs kept when already in sync at boot; system_time() counts
        # from the TSC base in the commpage (arch_cpu.cpp, x86_init_tsc)
        "src/system/libroot/os/arch/x86_64/system_time.cpp",
        "src/system/libroot/os/arch/x86_64/time.cpp",
        "headers/private/system/arch/x86_64/arch_real_time_data.h",
        "src/system/kernel/arch/x86/arch_real_time_clock.cpp",
        "src/add-ons/kernel/bus_managers/pci/pci.cpp",
        # R5: a bridge the firmware left unassigned is not walked again
        # (#5261, Thunderbolt in "BIOS Assist" mode: the IRQ routing walk
        # overflowed the kernel stack)
        "headers/private/kernel/r5_pci_bus_walk.h",
        # R5: such a bridge gets bus numbers and windows, as Linux gives it
        # (#5274, the Thunderbolt xHCI behind it)
        "headers/private/kernel/r5_pci_bus_number.h",
        "src/system/kernel/arch/generic/acpi_irq_routing_table.cpp",
        "src/system/kernel/arch/generic/acpi_irq_routing_table.h",
        "headers/private/kernel/boot/r5_acpi_nvs.h",
        "src/add-ons/kernel/bus_managers/acpi/r5_wake_power.h",
        # R5: moving an MSI or MSI-X vector reaches the device, every vector
        # of an allocation on its own (docs/KERNEL.md, "MSI moves")
        "headers/private/kernel/arch/x86/msi.h",
        "src/system/kernel/arch/x86/msi.cpp",
        # R5: the NVMe interrupt wakes only the threads of a queue with a
        # new completion (docs/KERNEL.md, "NVMe completions")
        "src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp",
        "src/add-ons/kernel/drivers/disk/nvme/r5_nvme_sleep.h",
        # R5: libnvme memory through the DMA layer, identify into DMA memory
        # (docs/KERNEL.md, "DMA mapping and the IOMMU", round 3)
        "src/add-ons/kernel/drivers/disk/nvme/compat/libnvme_haiku.cpp",
        "src/add-ons/kernel/drivers/disk/nvme/compat/nvme_mem.h",
        "src/add-ons/kernel/drivers/disk/nvme/libnvme/nvme_ctrlr.c",
        # R5: a failed raw SCSI command returns no old kernel memory
        "src/add-ons/kernel/generic/scsi_periph/io.cpp",
        "src/add-ons/kernel/bus_managers/scsi/emulation.cpp",
        "src/add-ons/kernel/drivers/disk/scsi/scsi_cd/scsi_cd.cpp",
        # R5: a VMBus request is not freed while it is being notified (#6068)
        "src/add-ons/kernel/bus_managers/hyperv/VMBus.cpp",
        # R5: the AC state is read at start and on every read (stick 74)
        "src/add-ons/kernel/drivers/power/acpi_ac/acpi_ac.cpp",
        "src/add-ons/kernel/busses/pci/ecam/ECAMPCIControllerACPI.cpp",
        "src/add-ons/kernel/busses/pci/x86/X86PCIController.cpp",
        "src/add-ons/kernel/busses/pci/x86/X86PCIController.h",
        "src/add-ons/kernel/busses/pci/x86/r5_pci_window.h",
        "src/add-ons/kernel/busses/pci/x86/kernel_interface.cpp",
        "src/system/kernel/vm/vm_page_writer.cpp",
        # R5: a page whose write failed is marked, tried again alone, and
        # does not hold up the others (#5808)
        "headers/private/kernel/file_cache.h",
        "headers/private/kernel/vm/PageWriteFailures.h",
        "headers/private/kernel/vm/vm_page.h",
        "headers/private/kernel/vm/vm_types.h",
        "src/system/kernel/vm/ModifiedPageQueue.h",
        "src/system/kernel/vm/PageWriteRetry.h",
        # R5: opt-in block_cache size stats (r5_bfs_cache_stats)
        "src/system/kernel/cache/block_cache.cpp",
        # R5: sequential read-ahead and a prefetch size that does not wrap
        "src/system/kernel/cache/file_cache.cpp",
        "headers/private/kernel/r5_speed_stats.h",
        # R5: forced unmount ignores fs_sync() errors when media is gone
        "src/system/kernel/fs/vfs.cpp",
        "src/system/kernel/fs/vfs_tracing.h",
        # R5: a failed entry cache add leaves no older answer (#5576)
        "src/system/kernel/fs/EntryCache.cpp",
        # R5: folders by reference: entry_refs, node_refs, queries, live
        # queries and node monitors follow the path walk's search
        # permission (docs/MULTIUSER.md, "Folders by reference")
        "headers/private/kernel/fs/r5_ref_access.h",
        "src/system/kernel/fs/node_monitor.cpp",
        "src/system/kernel/device_manager/FileDevice.cpp",
        "src/system/kernel/device_manager/IORequest.cpp",
        "src/system/kernel/device_manager/IORequest.h",
        "src/system/kernel/debug/user_debugger.cpp",
        "src/system/kernel/scheduler/scheduler.cpp",
        # air/OS: SMT topology on Zen, cores of several speeds, and the
        # scheduler placement that uses them (docs/KERNEL.md)
        "headers/private/kernel/cpu.h",
        "src/system/kernel/scheduler/low_latency.cpp",
        "src/system/kernel/scheduler/power_saving.cpp",
        "src/system/kernel/scheduler/scheduler_cpu.cpp",
        "src/system/kernel/scheduler/scheduler_cpu.h",
        "src/system/kernel/scheduler/scheduler_thread.cpp",
        "src/system/kernel/scheduler/scheduler_thread.h",
        # air/OS: deep idle through ACPI _CST, also on AMD, and the ACPI
        # processor ids it matches CPUs by (only enabled MADT entries)
        "src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/acpi_cpuidle.cpp",
        "src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/x86_mwait.h",
        "src/add-ons/kernel/power/cpuidle/x86_cstates/x86_cstates.cpp",
        "src/system/kernel/arch/x86/apic.cpp",
        "src/system/kernel/arch/x86/ioapic.cpp",
        # air/OS 3683cfbe47: choose the cpuidle module before using it
        "src/system/kernel/cpu.cpp",
        # R5: shutdown hooks, so radeon_hd stops the GPU before a restart
        "headers/private/kernel/r5_shutdown.h",
        "src/system/kernel/shutdown.cpp",
        # air/OS c6b9a44: the ICI watch ("ici_watch true", off by default)
        "headers/private/kernel/smp.h",
        "src/system/kernel/smp.cpp",
        # R5: va_copy in syslog() LOG_CONS fallback (fixes app_server crash at
        # shutdown after syslog_daemon exits) and EFI previous_syslog recovery
        "src/system/libroot/posix/syslog.cpp",
        # R5: strtod("NaN(123)") ends after the closing parenthesis
        # (Haiku ticket #20092, GitHub #3835)
        "src/system/libroot/posix/glibc/stdlib/strtod.c",
        "src/system/boot/platform/efi/efi_platform.h",
        "src/system/boot/platform/efi/mmu.cpp",
        "src/system/boot/platform/efi/debug.cpp",
        "src/system/boot/platform/efi/start.cpp",
        # R5: UEFI default screen mode = EDID preferred / firmware mode, the
        # firmware mode remembered before the console sets its text mode
        "src/system/boot/platform/efi/console.cpp",
        "src/system/boot/platform/efi/video.cpp",
        "src/system/boot/platform/efi/video.h",
        # R5: the load-options parser of the network check hung on stack
        # garbage when the options are missing or binary
        "src/system/boot/platform/efi/network.cpp",
        "src/system/kernel/debug/debug.cpp",
        # R5: on-screen boot output goes on without a PS/2 keyboard (#377)
        "headers/private/kernel/debug.h",
        "src/system/kernel/debug/blue_screen.cpp",
        # the debugger's text on a screen in HDR (docs/design/HDR.md)
        "headers/private/kernel/frame_buffer_console.h",
        "src/system/kernel/debug/frame_buffer_console.cpp",
        # the text console does not write to a picture that is gone (#6502)
        "src/add-ons/kernel/drivers/common/console.cpp",
        "src/add-ons/kernel/drivers/graphics/virtio/virtio_gpu.cpp",
        # R5: AHCI fast empty-port reset and 64-bit DMA when CAP.S64A is set
        "src/add-ons/kernel/busses/scsi/ahci/ahci.c",
        "src/add-ons/kernel/busses/scsi/ahci/ahci_port.cpp",
        # R5: a command that the disk refused or could not carry out is an
        # error, also a flush of its cache
        "src/add-ons/kernel/busses/scsi/ahci/sata_request.cpp",
        "src/add-ons/kernel/busses/scsi/ahci/ahci_flush.h",
        "src/add-ons/kernel/generic/scsi_periph/error_handling.cpp",
        "src/add-ons/kernel/generic/scsi_periph/scsi_periph_int.h",
        "src/add-ons/kernel/generic/scsi_periph/sync.cpp",
        # R5: no USB modules in the BIOS CD floppy archive (size limit)
        "build/jam/images/FloppyBootImage",
        # R5: the AMD CPPC values stay per CPU (no shared globals)
        "src/add-ons/kernel/power/cpufreq/amd_pstates/amd_pstates.cpp",
        # R5: processor profiles (docs/POWER.md, section 4): the profile
        # syscalls, the cpufreq interface version 2, AMD (CPPC MSR and the
        # ACPI _CPC registers) and Intel (HWP and the P-state ratio)
        "headers/os/drivers/cpufreq.h",
        "headers/private/system/syscalls.h",
        "headers/private/system/r5_power_profile.h",
        "src/add-ons/kernel/power/cpufreq/amd_pstates/amd_cppc_acpi.cpp",
        "src/add-ons/kernel/power/cpufreq/amd_pstates/amd_cppc_acpi.h",
        "src/add-ons/kernel/power/cpufreq/amd_pstates/Jamfile",
        "src/add-ons/kernel/power/cpufreq/intel_pstates/intel_pstates.cpp",
        "src/add-ons/kernel/power/cpufreq/intel_pstates/Jamfile",
        # air/OS 6178b691d2: memcpy leaves rep movsb under 4K aliasing
        "src/system/libroot/posix/string/arch/x86_64/memcpy.cpp",
        "src/system/libroot/posix/string/arch/x86_64/memset.cpp",
        "src/system/libroot/posix/musl/string/memmove.c",
        "src/system/libroot/posix/musl/string/strlen.c",
        "src/system/libroot/posix/musl/string/strchr.c",
        "src/system/libroot/posix/musl/string/strchrnul.c",
        "src/system/libroot/posix/musl/string/memchr.c",
        "src/system/libroot/posix/string/strcmp.c",
        "src/system/libroot/posix/string/memcmp.c",
        "headers/private/system/r5_string_x86.h",
        # The string scans need the private header. The Jamfiles are copies,
        # so apply does not patch them.
        "src/system/libroot/posix/musl/string/Jamfile",
        "src/system/libroot/posix/string/Jamfile",
        "src/system/kernel/lib/Jamfile",
        "src/system/boot/Jamfile",
        "src/bin/Jamfile",
        # R5: df prints bold only on a terminal (issue #3740)
        "src/bin/df.cpp",
        # R5: about: opens About R5 in Settings (issue #4720)
        "src/bin/urlwrapper.cpp",
        # R5: trash puts a symbolic link itself in the Trash (issue #3374)
        "src/bin/trash.cpp",
        # R5: heap pool count from the CPU count, adaptive heap mutexes
        "src/system/libroot/posix/malloc/openbsd/malloc.c",
        "src/system/libroot/posix/malloc/openbsd/wrapper.c",
        # R5: TSC-bounded pause before a mutex syscall, rwlock reader fast path
        "src/system/libroot/posix/pthread/pthread_mutex.cpp",
        # R5: setlocale(LC_ALL, ...) takes the "LC_COLLATE=...;..." string it
        # returns (Haiku ticket #18980, GitHub #3345)
        "src/system/libroot/posix/locale/setlocale.cpp",
        "src/system/libroot/posix/pthread/pthread_rwlock.cpp",
        "src/system/libroot/os/locks/mutex.cpp",
        # R5: one CPUID/XCR0 read for user-space dispatch
        "headers/private/system/r5_x86_cpu.h",
        "headers/private/system/r5_pstate_info.h",
        # R5: the futex, a wait on a memory word (docs/KERNEL.md, "Futex"):
        # the syscalls next to the user mutexes, the libroot calls and the
        # header. syscalls.h is in the list above.
        "src/system/kernel/locks/user_mutex.cpp",
        "headers/private/kernel/user_mutex.h",
        "headers/os/kernel/R5Futex.h",
        "src/system/libroot/os/Jamfile",
        "src/system/libroot/os/r5_futex.c",
        # R5: FMA3/FMA4 fma and SSE4.1 roundsd/roundss
        "src/system/libroot/posix/musl/math/x86_64/Jamfile",
        "src/system/libroot/posix/musl/math/x86_64/fma.c",
        "src/system/libroot/posix/musl/math/x86_64/fmaf.c",
        "src/system/libroot/posix/musl/math/x86_64/r5_round.c",
        "src/tests/system/libroot/posix/string/Jamfile",
        "src/tests/system/libroot/posix/string/memcpy_test.cpp",
        # air/OS: the FreeBSD network and wireless layers the MediaTek Wi-Fi
        # driver and wpa_supplicant need (THIRD_PARTY_NOTICES.md)
        "src/add-ons/kernel/drivers/network/wlan/realtekwifi8187/dev/usb/wlan/"
            "if_urtw.c",
        "src/add-ons/kernel/drivers/network/wlan/ralinkwifi/dev/usb/wlan/"
            "if_mtw.c",
        "src/libs/compat/freebsd_network/compat/net/if_media.h",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.h",
        "src/libs/compat/freebsd_network/bus.cpp",
        "src/libs/compat/freebsd_network/condvar.cpp",
        "src/libs/compat/freebsd_network/device_hooks.c",
        "src/libs/compat/freebsd_network/fbsd_if_media.c",
        "src/libs/compat/freebsd_network/if.c",
        "src/libs/compat/freebsd_network/taskqueue.c",
        "src/libs/compat/freebsd_network/usb.cpp",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_haiku.cpp",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_output.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_scan_sw.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_sta.c",
        # R5: Wi-Fi parsers drop a frame that does not fit (docs/WIFI.md step 1)
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_hostap.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_crypto_bip.c",
        "src/libs/compat/freebsd_wlan/net80211/Jamfile",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_ht.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_input.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_input.h",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_node.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_vht.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_he.c",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_he.h",
        "src/libs/compat/freebsd_wlan/net80211/ieee80211_node.h",
        "src/libs/compat/freebsd_wlan/net80211/_ieee80211.h",
        # air/OS: MediaTek Bluetooth firmware loader in h2generic
        "src/add-ons/kernel/bluetooth/hci/bluetooth.cpp",
        "src/add-ons/kernel/bluetooth/hci/hci_assemble.h",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/Jamfile",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2command.h",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2generic.cpp",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2mediatek.cpp",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2mediatek.h",
        # R5: Realtek firmware loader, docs/BLUETOOTH-2.md step B0
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2realtek.cpp",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2realtek.h",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2rtkfw.h",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2sco.h",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2transactions.cpp",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2voice.cpp",
        "src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2voice.h",
        # R5: L2CAP, docs/BLUETOOTH.md step 1b
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/Jamfile",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.h",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.cpp",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.h",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointLE.cpp",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_tx.cpp",
        # R5: LE links in btCoreData, docs/BLUETOOTH.md step 6
        "src/add-ons/kernel/bluetooth/btCoreData/BTCoreData.cpp",
        "src/add-ons/kernel/bluetooth/btCoreData/ConnectionInterface.cpp",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap.cpp",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_command.cpp",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_command.h",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_internal.h",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_peer.h",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_parse.h",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.cpp",
        "src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.h",
        "src/add-ons/kernel/file_systems/bfs/Volume.cpp",
        # R5: a volume whose log cannot be written becomes read-only (#5847)
        "src/add-ons/kernel/file_systems/bfs/Volume.h",
        # R5: a corrupt B+tree node size is rejected (GitHub #1719)
        "src/add-ons/kernel/file_systems/bfs/BPlusTree.cpp",
        "src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp",
        # R5: a USB disk goes to sleep (docs/POWER.md, section 6)
        "src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.h",
        "src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk_wake.h",
        # R5: a USB disk that lost a write says so once
        "src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk_flush.h",
        # R5: the icon of a USB floppy drive
        "src/add-ons/kernel/drivers/disk/usb/usb_disk/icons.h",
        "src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp",
        # R5: a failed folder removal keeps the real parent in the entry
        # cache (#5546)
        "src/add-ons/kernel/file_systems/ext2/kernel_interface.cpp",
        "src/add-ons/kernel/file_systems/btrfs/kernel_interface.cpp",
        # R5: a disk image a person opens belongs to that person (#4977)
        "headers/private/kernel/fs/r5_fs_owner.h",
        "src/add-ons/kernel/file_systems/iso9660/iso9660.h",
        "src/add-ons/kernel/file_systems/iso9660/kernel_interface.cpp",
        "src/add-ons/kernel/file_systems/udf/Volume.h",
        "src/add-ons/kernel/file_systems/udf/kernel_interface.cpp",
        "src/add-ons/kernel/drivers/input/i2c_hid/Driver.cpp",
        "src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.cpp",
        "src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.h",
        "src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.cpp",
        "src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.h",
        "src/add-ons/kernel/drivers/input/i2c_hid/Jamfile",
        "src/add-ons/kernel/drivers/input/i2c_hid/ProtocolHandler.cpp",
        "src/add-ons/kernel/drivers/input/i2c_hid/TouchpadProtocolHandler.cpp",
        "src/add-ons/kernel/drivers/input/i2c_hid/TouchpadProtocolHandler.h",
        # R5: a touchpad is set up again after a sleep (also i2c_elan)
        "src/add-ons/kernel/drivers/input/i2c_hid/WakeSetUp.h",
        "src/add-ons/kernel/drivers/input/hid_shared/HIDReportItem.h",
        "src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp",
        "src/add-ons/kernel/drivers/bus/usb/usb_raw.h",
        # R5: only root reaches disks and partitions (installer security
        # audit C1): devfs enforces node modes, the disk device manager's
        # changing calls need uid 0, the pty driver gives the slave itself
        "src/system/kernel/device_manager/devfs.cpp",
        # R5: every open file of a disk hears of a flush that failed
        "src/system/kernel/device_manager/flush_errors.h",
        "headers/private/kernel/fs/devfs.h",
        "src/system/kernel/disk_device_manager/ddm_userland_interface.cpp",
        # R5: a disk that is erased gets its own sector size back
        "src/system/kernel/disk_device_manager/KPartition.cpp",
        # R5 (#6127): a disk that is pulled out is unmounted without its lock
        "src/system/kernel/disk_device_manager/KDiskDeviceManager.cpp",
        "src/add-ons/kernel/busses/scsi/virtio/VirtioSCSIRequest.cpp",
        "src/system/kernel/disk_device_manager/KFileDiskDevice.cpp",
        "headers/private/kernel/disk_device_manager/KDiskDeviceManager.h",
        "headers/private/kernel/disk_device_manager/KFileDiskDevice.h",
        # R5: a partition that a program writes to by itself is held
        "headers/private/kernel/disk_device_manager/KPartition.h",
        "src/add-ons/kernel/drivers/pty/driver.cpp",
        "headers/private/system/r5_devfs_defs.h",
        "src/add-ons/kernel/drivers/input/i2c_elan/Driver.cpp",
        "src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp",
        "src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.h",
        "src/add-ons/kernel/drivers/input/i2c_elan/Jamfile",
        "src/add-ons/kernel/bus_managers/ps2/ps2_alps.cpp",
        "src/add-ons/kernel/bus_managers/ps2/ps2_dev.cpp",
        "src/add-ons/kernel/bus_managers/ps2/ps2_dev.h",
        "src/add-ons/kernel/bus_managers/ps2/ps2_service.cpp",
        "src/add-ons/kernel/bus_managers/ps2/ps2_service.h",
        "src/add-ons/kernel/bus_managers/ps2/ps2_standard_mouse.cpp",
        "src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.cpp",
        "src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.h",
        "src/add-ons/kernel/bus_managers/ps2/ps2_trackpoint.cpp",
    )
    for relative in files:
        install_file(
            root / "distro" / "kernel" / relative,
            HAIKU / relative,
            relative,
        )


def install_smp_boot() -> None:
    src = pathlib.Path(__file__).resolve().parents[1] / "distro/boot/bios_ia32/smp.cpp"
    dst = HAIKU / "src/system/boot/platform/bios_ia32/smp.cpp"
    if not src.is_file():
        raise SystemExit(f"missing {src}")
    if not dst.parent.is_dir():
        raise SystemExit(f"missing {dst.parent}")
    data = src.read_bytes().replace(b"\r\n", b"\n")
    if dst.is_file() and dst.read_bytes().replace(b"\r\n", b"\n") == data:
        print(f"already {dst.name} (smp boot timeout)")
        return
    dst.write_bytes(data)
    print(f"copied {dst} (smp boot timeout)")


def insert_once(path: pathlib.Path, old: str, new: str, marker: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if marker in text:
        print(f"already {path.name} ({tag})")
        return
    if old not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"patched {path} ({tag})")


def install_file(src: pathlib.Path, dst: pathlib.Path, tag: str) -> None:
    if not src.is_file():
        raise SystemExit(f"missing {src}")
    if not dst.parent.is_dir():
        raise SystemExit(f"missing {dst.parent}")
    data = src.read_bytes().replace(b"\r\n", b"\n")
    if dst.is_file() and dst.read_bytes().replace(b"\r\n", b"\n") == data:
        print(f"already {dst.name} ({tag})")
        return
    dst.write_bytes(data)
    print(f"copied {dst} ({tag})")


def install_pstate() -> None:
    root = pathlib.Path(__file__).resolve().parents[1]
    install_file(
        root / "distro/kernel/x86/r5_pstate.cpp",
        HAIKU / "src/system/kernel/arch/x86/r5_pstate.cpp",
        "cpu readout",
    )
    install_file(
        root / "distro/kernel/x86/r5_pstate.h",
        HAIKU / "src/system/kernel/arch/x86/r5_pstate.h",
        "cpu readout",
    )
    install_file(
        root / "distro/kernel/x86/r5_acpi_processor.cpp",
        HAIKU / "src/system/kernel/arch/x86/r5_acpi_processor.cpp",
        "ACPI processor handshake",
    )
    install_file(
        root / "distro/cpu/r5_pstate_log.cpp",
        HAIKU / "src/bin/r5_pstate_log.cpp",
        "cpu log",
    )
    install_file(
        root / "distro/cpu/r5_cpu_flags.cpp",
        HAIKU / "src/bin/r5_cpu_flags.cpp",
        "cpu flags",
    )
    install_file(
        root / "distro/cpu/r5_mem_fuzz.cpp",
        HAIKU / "src/bin/r5_mem_fuzz.cpp",
        "memory fuzz",
    )
    install_file(
        root / "distro/cpu/r5_string_fuzz.cpp",
        HAIKU / "src/bin/r5_string_fuzz.cpp",
        "string fuzz",
    )
    for test in ("r5_fpu_test", "r5_timer_test", "r5_usercopy_test", "r5_wc_gtt",
            "r5_sysret_test", "r5_msr_fault_test"):
        install_file(
            root / f"distro/cpu/{test}.cpp",
            HAIKU / f"src/bin/{test}.cpp",
            test,
        )
    install_file(
        root / "distro/cpu/r5_idle_pingpong.cpp",
        HAIKU / "src/bin/r5_idle_pingpong.cpp",
        "idle pingpong test",
    )

    insert_once(
        HAIKU / "src/system/kernel/arch/x86/Jamfile",
        "\tarch_timer.cpp\n",
        "\tr5_pstate.cpp\n\tarch_timer.cpp\n",
        "\tr5_pstate.cpp\n",
        "kernel Jamfile",
    )
    insert_once(
        HAIKU / "src/system/kernel/arch/x86/Jamfile",
        "\tr5_pstate.cpp\n",
        "\tr5_pstate.cpp\n\tr5_direct_map.cpp\n",
        "\tr5_direct_map.cpp\n",
        "kernel Jamfile direct map",
    )
    insert_once(
        HAIKU / "src/system/kernel/arch/x86/Jamfile",
        "\tr5_direct_map.cpp\n",
        "\tr5_direct_map.cpp\n\tr5_acpi_processor.cpp\n",
        "\tr5_acpi_processor.cpp\n",
        "kernel Jamfile ACPI processor",
    )
    insert_once(
        HAIKU / "src/bin/Jamfile",
        "\tsystem_time.cpp\n",
        "\tsystem_time.cpp\n\tr5_pstate_log.cpp\n",
        "\tr5_pstate_log.cpp\n",
        "bin Jamfile",
    )
    insert_once(
        HAIKU / "src/bin/Jamfile",
        "\tr5_pstate_log.cpp\n",
        "\tr5_pstate_log.cpp\n\tr5_cpu_flags.cpp\n",
        "\tr5_cpu_flags.cpp\n",
        "bin Jamfile cpu flags",
    )
    insert_once(
        HAIKU / "src/bin/Jamfile",
        "\tr5_cpu_flags.cpp\n",
        "\tr5_cpu_flags.cpp\n\tr5_mem_fuzz.cpp\n",
        "\tr5_mem_fuzz.cpp\n",
        "bin Jamfile memory fuzz",
    )
    insert_once(
        HAIKU / "src/bin/Jamfile",
        "\tr5_string_fuzz.cpp\n",
        "\tr5_string_fuzz.cpp\n\tr5_idle_pingpong.cpp\n",
        "\tr5_idle_pingpong.cpp\n",
        "bin Jamfile idle pingpong test",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\tsystem_time\n",
        "\tsystem_time\n\tr5_pstate_log\n",
        "\tr5_pstate_log\n",
        "image bins",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\tr5_pstate_log\n",
        "\tr5_pstate_log\n\tr5_cpu_flags\n",
        "\tr5_cpu_flags\n",
        "image bins cpu flags",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\tr5_cpu_flags\n",
        "\tr5_cpu_flags\n\tr5_mem_fuzz\n",
        "\tr5_mem_fuzz\n",
        "image bins memory fuzz",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\tr5_mem_fuzz\n",
        "\tr5_mem_fuzz\n\tr5_string_fuzz\n",
        "\tr5_string_fuzz\n",
        "image bins string fuzz",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\tr5_string_fuzz\n",
        "\tr5_string_fuzz\n\tr5_idle_pingpong\n",
        "\tr5_idle_pingpong\n",
        "image bins idle pingpong test",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\tr5_idle_pingpong\n",
        "\tr5_idle_pingpong\n\tr5_timer_test\n\tr5_usercopy_test\n"
        "\tx86_64 @{\n\t\tr5_fpu_test\n\t}@ # x86_64\n",
        "\tr5_usercopy_test\n",
        "image bins amd64 tests",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\t\tr5_fpu_test\n",
        "\t\tr5_fpu_test\n\t\tr5_sysret_test\n",
        "\t\tr5_sysret_test\n",
        "image bins sysret test",
    )
    insert_once(
        HAIKU / "src/bin/Jamfile",
        "\t\tr5_fpu_test.cpp\n",
        "\t\tr5_fpu_test.cpp\n\t\tr5_wc_gtt.cpp\n",
        "\tr5_wc_gtt.cpp\n",
        "bin Jamfile wc gtt",
    )
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\t\tr5_fpu_test\n",
        "\t\tr5_fpu_test\n\t\tr5_wc_gtt\n",
        "\tr5_wc_gtt\n",
        "image bins wc gtt",
    )
    # R5: the fault-safe MSR read, issue #5259 (AMD64 only; the bin Jamfile
    # is the copy in distro/kernel/src/bin)
    insert_once(
        HAIKU / "build/jam/images/definitions/minimum",
        "\t\tr5_wc_gtt\n",
        "\t\tr5_wc_gtt\n\t\tr5_msr_fault_test\n",
        "\tr5_msr_fault_test\n",
        "image bins msr fault test",
    )
    insert_once(
        HAIKU / "data/launch/system",
        """service x-vnd.Haiku-SystemLogger {
	launch /system/servers/syslog_daemon
	port logger {
		capacity 256
	}
}
""",
        """service x-vnd.Haiku-SystemLogger {
	launch /system/servers/syslog_daemon
	port logger {
		capacity 256
	}
}

job x-vnd.R5OS-cpu-log {
	launch /system/bin/r5_pstate_log
	on initial_volumes_mounted
}
""",
        "job x-vnd.R5OS-cpu-log",
        "cpu log job",
    )


def install_usb_stability() -> None:
    root = pathlib.Path(__file__).resolve().parents[1]
    source_root = root / "distro" / "kernel"
    files = (
        "src/add-ons/kernel/busses/usb/Jamfile",
        "src/add-ons/kernel/busses/usb/ehci.cpp",
        "src/add-ons/kernel/busses/usb/ohci.h",
        "src/add-ons/kernel/busses/usb/ehci_hardware.h",
        "src/add-ons/kernel/busses/usb/ehci.h",
        "src/add-ons/kernel/busses/usb/uhci.h",
        "src/add-ons/kernel/busses/usb/uhci.cpp",
        "src/add-ons/kernel/busses/usb/ohci.cpp",
        "src/add-ons/kernel/busses/usb/xhci.cpp",
        "src/add-ons/kernel/busses/usb/xhci.h",
        "src/add-ons/kernel/busses/usb/xhci_hardware.h",
        "src/add-ons/kernel/bus_managers/usb/Device.cpp",
        "src/add-ons/kernel/bus_managers/usb/Hub.cpp",
        "src/add-ons/kernel/bus_managers/usb/usb_private.h",
        "src/add-ons/kernel/bus_managers/usb/Object.cpp",
        "src/add-ons/kernel/bus_managers/usb/Pipe.cpp",
        "src/add-ons/kernel/bus_managers/usb/BusManager.cpp",
        "src/add-ons/kernel/bus_managers/usb/Stack.cpp",
        "src/add-ons/kernel/bus_managers/usb/usb.cpp",
        # R5: the chunk pool's range, for xhci's DMA mapping
        "src/add-ons/kernel/bus_managers/usb/PhysicalMemoryAllocator.h",
        "headers/os/drivers/usb/R5USBSpeed.h",
        "src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp",
        # R5: ethernet ioctl buffers through user_memcpy (SMAP)
        "src/add-ons/kernel/drivers/network/ether/usb_ncm/NCMDevice.cpp",
        "src/add-ons/kernel/drivers/network/ether/usb_ncm/NCMDevice.h",
        "src/add-ons/kernel/drivers/network/ether/usb_rndis/RNDISDevice.cpp",
        "src/add-ons/kernel/drivers/network/ether/usb_rndis/RNDISDevice.h",
        "src/add-ons/kernel/drivers/network/ether/usb_davicom/DavicomDevice.cpp",
        "src/add-ons/kernel/drivers/network/ether/intel22x/dev/igc/if_igc.c",
        "src/add-ons/kernel/drivers/network/ether/ipro1000/dev/e1000/if_em.c",
        "src/add-ons/kernel/drivers/network/ether/virtio/virtio_net.cpp",
        "src/add-ons/kernel/drivers/network/ether/etherpci/etherpci.c",
        "src/add-ons/kernel/drivers/network/ether/wb840/device.c",
    )
    for relative in files:
        source = source_root / relative
        if not source.is_file():
            raise SystemExit(f"missing {source}")
        destination = HAIKU / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
        print(f"copied {relative}")


def install_gpio() -> None:
    """The GPIO module (generic/gpio/v1, MIT, docs/GPIO.md) and its header.
    The package line is in distro/desktop/build/jam/packages/Haiku."""
    root = pathlib.Path(__file__).resolve().parents[1]
    (HAIKU / "src/add-ons/kernel/generic/gpio").mkdir(exist_ok=True)
    for relative in (
        "headers/os/drivers/GPIO.h",
        "src/add-ons/kernel/generic/gpio/Jamfile",
        "src/add-ons/kernel/generic/gpio/gpio.cpp",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "gpio")
    jam = HAIKU / "src/add-ons/kernel/generic/Jamfile"
    anchor = "SubInclude HAIKU_TOP src add-ons kernel generic dpc ;\n"
    line = "SubInclude HAIKU_TOP src add-ons kernel generic gpio ;\n"
    insert_once(jam, anchor, anchor + line, line, "gpio jam")
    if jam.read_text(encoding="utf-8").count(line) != 1:
        raise SystemExit(f"{jam}: gpio SubInclude is not there exactly once")


def install_boot_menu() -> None:
    """Boot menu (docs/design/INSTALLER.md, step 5 and section 14): the texts
    and layout of the menu, Space or Esc opens it, and the EFI loader starts
    Windows Boot Manager from an EFI system partition. The EFI Jamfile line
    is in the copy installed by install_efi_runtime()."""
    root = pathlib.Path(__file__).resolve().parents[1]
    for relative in (
        "headers/private/kernel/boot/platform/generic/text_menu.h",
        # the sector size of the start disk (installer audit, 23 Dec 2026)
        "headers/private/kernel/boot/vfs.h",
        "src/system/boot/loader/partitions.cpp",
        "src/system/boot/loader/menu.cpp",
        # the boot partition choice leaves every partition in gPartitions,
        # so the menu sees the recovery partition
        "src/system/boot/loader/vfs.cpp",
        "src/system/boot/platform/generic/text_menu.cpp",
        "src/system/boot/platform/efi/menu.cpp",
        "src/system/boot/platform/efi/r5_other_systems.cpp",
        "src/system/boot/platform/efi/r5_other_systems.h",
        # the disk the EFI loader was started from boots first
        "src/system/boot/platform/efi/devices.cpp",
        "src/system/boot/platform/bios_ia32/menu.cpp",
        "src/system/boot/platform/bios_ia32/keyboard.cpp",
        # the driver settings from /boot/system/settings/kernel/drivers
        # (home layout, 9 Dec 2026)
        "src/system/boot/loader/load_driver_settings.cpp",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "boot menu")


def install_boot_try() -> None:
    """Boot counter (docs/BOOT-TRY.md): the loader's main.cpp reads R5BootTry
    when it chose the volume by itself and falls back to the previous package
    state. The header and the EFI side are installed by install_efi_runtime();
    the boot menu (menu.cpp) by install_boot_menu()."""
    root = pathlib.Path(__file__).resolve().parents[1]
    relative = "src/system/boot/loader/main.cpp"
    install_file(root / "distro/kernel" / relative, HAIKU / relative,
        "boot counter")


def install_efi_runtime() -> None:
    """EFI runtime services (generic/efi/v1, MIT, docs/EFI-RUNTIME.md): the
    EFI.h header, the loader hand-over, the kernel boot item and the module.
    The package line is in distro/desktop/build/jam/packages/Haiku."""
    root = pathlib.Path(__file__).resolve().parents[1]
    (HAIKU / "src/add-ons/kernel/generic/efi").mkdir(exist_ok=True)
    for relative in (
        "headers/os/drivers/EFI.h",
        "headers/private/drivers/r5_efi_vars.h",
        # the boot counter R5BootTry (docs/BOOT-TRY.md): loader, efi_vars,
        # sudo_server
        "headers/private/drivers/r5_boot_try.h",
        # the boot menu settings R5BootMenu (docs/design/INSTALLER.md, 18)
        "headers/private/drivers/r5_boot_menu.h",
        "headers/private/kernel/boot/r5_efi_runtime.h",
        "src/system/boot/platform/efi/Jamfile",
        "src/system/boot/platform/efi/cpu.cpp",
        "src/system/boot/platform/efi/r5_efi_runtime.cpp",
        "src/system/boot/platform/efi/r5_efi_runtime.h",
        "src/system/boot/platform/efi/arch/x86_64/arch_start.cpp",
        "src/system/boot/platform/efi/arch/x86_64/arch_mmu.cpp",
        "src/system/kernel/arch/x86/arch_platform.cpp",
        "src/system/kernel/arch/x86/arch_int.cpp",
        "src/add-ons/kernel/generic/efi/Jamfile",
        "src/add-ons/kernel/generic/efi/efi.cpp",
        "src/add-ons/kernel/generic/efi/efi_arch.h",
        "src/add-ons/kernel/generic/efi/arch_x86_64.cpp",
        "src/add-ons/kernel/generic/efi/efi_call_x86_64.S",
        "src/add-ons/kernel/generic/efi/arch_none.cpp",
        "src/add-ons/kernel/generic/efi/efi_test.cpp",
        "src/add-ons/kernel/generic/efi/efi_vars.cpp",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "efi")
    jam = HAIKU / "src/add-ons/kernel/generic/Jamfile"
    anchor = "SubInclude HAIKU_TOP src add-ons kernel generic dpc ;\n"
    line = "SubInclude HAIKU_TOP src add-ons kernel generic efi ;\n"
    insert_once(jam, anchor, anchor + line, line, "efi jam")
    if jam.read_text(encoding="utf-8").count(line) != 1:
        raise SystemExit(f"{jam}: efi SubInclude is not there exactly once")


def install_rtsx() -> None:
    """Realtek card readers (busses/mmc/rtsx: OpenBSD rtsx ISC, RTS5228 MIT,
    docs/RTSX.md) and the device_manager path for PCI class 0xff. The
    package lines are in distro/desktop/build/jam/packages/Haiku."""
    root = pathlib.Path(__file__).resolve().parents[1]
    (HAIKU / "src/add-ons/kernel/busses/mmc/rtsx").mkdir(exist_ok=True)
    for relative in (
        "src/system/kernel/device_manager/device_manager.cpp",
        # mmc_bus: a bounded card scan that waits for the next card
        "src/add-ons/kernel/bus_managers/mmc/mmc_bus.cpp",
        # mmc_bus.h: the published card node, removed at the next scan
        "src/add-ons/kernel/bus_managers/mmc/mmc_bus.h",
        # mmc_disk: the last block of a trim, no I/O after its node is removed
        "src/add-ons/kernel/drivers/disk/mmc/mmc_disk.cpp",
        # sdhci: a card that does not answer, errors during a transfer, and a
        # quiet log (#3542, #3730)
        "src/add-ons/kernel/busses/mmc/sdhci.cpp",
        "src/add-ons/kernel/busses/mmc/sdhci.h",
        "src/add-ons/kernel/busses/mmc/rtsx/Jamfile",
        "src/add-ons/kernel/busses/mmc/rtsx/rtsx.cpp",
        "src/add-ons/kernel/busses/mmc/rtsx/rtsx.h",
        "src/add-ons/kernel/busses/mmc/rtsx/rtsx_5228.cpp",
        "src/add-ons/kernel/busses/mmc/rtsx/rtsx_5228.h",
        "src/add-ons/kernel/busses/mmc/rtsx/rtsx_haiku.cpp",
        "src/add-ons/kernel/busses/mmc/rtsx/rtsxreg.h",
        "src/add-ons/kernel/busses/mmc/rtsx/rtsxvar.h",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "rtsx")
    jam = HAIKU / "src/add-ons/kernel/busses/mmc/Jamfile"
    anchor = "\tsdhci_pci.cpp\n;\n"
    line = "SubInclude HAIKU_TOP src add-ons kernel busses mmc rtsx ;\n"
    insert_once(jam, anchor, anchor + "\n" + line, line, "rtsx jam")
    if jam.read_text(encoding="utf-8").count(line) != 1:
        raise SystemExit(f"{jam}: rtsx SubInclude is not there exactly once")


def install_bfs_sticky() -> None:
    """Enforce POSIX S_ISVTX (sticky bit) on BFS unlink, rmdir, and rename
    for the shared folder, /boot/home/users/Shared (mode 1777)."""
    root = pathlib.Path(__file__).resolve().parents[1]
    # kernel_interface.cpp (the rename check) is already in the list of
    # install_kernel_sources().
    relative = "src/add-ons/kernel/file_systems/bfs/Inode.cpp"
    install_file(root / "distro/kernel" / relative, HAIKU / relative,
        "bfs sticky")


def install_bfs_phase0() -> None:
    """BFS NeXTgen phase 0, round A (docs/design/BFS-NEXTGEN.md): checks on
    links and duplicate arrays read from disk, leaves merged after deletes,
    checkfs compares the indices with the files and checks the attributes
    in the inode, and an unmounted volume can be renamed. The other BFS
    files of this round (BPlusTree.cpp, Inode.cpp, kernel_interface.cpp)
    are already in the lists above."""
    root = pathlib.Path(__file__).resolve().parents[1]
    for relative in (
        "headers/private/fs_shell/Stack.h",
        "headers/private/util/Stack.h",
        "src/add-ons/kernel/file_systems/bfs/BlockAllocator.cpp",
        "src/add-ons/kernel/file_systems/bfs/BlockAllocator.h",
        "src/add-ons/kernel/file_systems/bfs/BPlusTree.h",
        "src/add-ons/kernel/file_systems/bfs/bfs.h",
        "src/add-ons/kernel/file_systems/bfs/bfs_control.h",
        "src/add-ons/kernel/file_systems/bfs/CheckVisitor.cpp",
        "src/add-ons/kernel/file_systems/bfs/CheckVisitor.h",
        "src/add-ons/kernel/file_systems/bfs/FileSystemVisitor.cpp",
        "src/add-ons/kernel/file_systems/bfs/FileSystemVisitor.h",
        # R5: a damaged index does not stop the work on the volume (#6093)
        "src/add-ons/kernel/file_systems/bfs/CachedBlock.h",
        "src/add-ons/kernel/file_systems/bfs/Index.cpp",
        "src/add-ons/kernel/file_systems/bfs/Index.h",
        "src/add-ons/kernel/file_systems/bfs/Query.cpp",
        "src/add-ons/kernel/file_systems/bfs/Query.h",
        "src/add-ons/disk_systems/bfs/BFSAddOn.cpp",
        "src/add-ons/disk_systems/bfs/BFSAddOn.h",
        "src/tools/bfs_shell/command_checkfs.cpp",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "bfs phase 0")


def install_kit_crypt() -> None:
    """Accounts step 5: crypt() hands an Argon2id PHC setting to the
    Security Kit (libr5security.so), so su, login and sshd accept the
    sign-in hashes R5 now writes. Older scrypt and DES settings are
    unchanged."""
    root = pathlib.Path(__file__).resolve().parents[1]
    relative = "src/system/libroot/posix/crypt/crypt.cpp"
    install_file(root / "distro/kernel" / relative, HAIKU / relative,
        "kit crypt")


def install_fat() -> None:
    """Haiku's FAT label handling, copied as upstream left it.

    The files are Haiku's after f5a64ce619 (Jim906, review 13186). That
    tree already has 6778d8b7c85b (Matt Lacey, review 13087), so the
    identify buffers are SHORT_TO_UTF8_SIZE. Nothing here is an R5 edit.
    """
    root = pathlib.Path(__file__).resolve().parents[1]
    files = (
        "src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/direntry.h",
        "src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_conv.c",
        # R5: an entry that could not be written stays marked as modified
        "src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_denode.c",
        # R5 (#4950): the lookup also gives the name as it is stored, so the
        # entry cache only holds that name.
        "src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_lookup.c",
        # R5 (#6127): a block that cannot be read gives the others back
        "src/add-ons/kernel/file_systems/fat/bsd/kern/vfs_bio.c",
        # R5: a lock per file for changes of its size
        "src/add-ons/kernel/file_systems/fat/bsd/kern/vfs_subr.c",
        "src/add-ons/kernel/file_systems/fat/bsd/sys/vnode.h",
        "src/add-ons/kernel/file_systems/fat/debug.h",
        # an entry of the inode map moves without new memory (#6578)
        "src/add-ons/kernel/file_systems/fat/vcache.cpp",
        # a damaged volume refuses changes, no panic (#6066, from RenkuOS)
        "src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_vfsops.c",
        "src/add-ons/kernel/file_systems/fat/bsd/sys/mount.h",
        "src/add-ons/kernel/file_systems/fat/dosfs.h",
        "src/add-ons/kernel/file_systems/fat/encodings.cpp",
        "src/add-ons/kernel/file_systems/fat/encodings.h",
        "src/add-ons/kernel/file_systems/fat/encodings_bsd.cpp",
        "src/add-ons/kernel/file_systems/fat/kernel_interface.cpp",
        "src/add-ons/kernel/file_systems/fat/mkdos.cpp",
        "src/add-ons/kernel/file_systems/fat/support.cpp",
        "src/add-ons/kernel/file_systems/fat/support.h",
        "src/tests/add-ons/kernel/file_systems/fat/Jamfile",
        "src/tests/add-ons/kernel/file_systems/fat/fat_label.cpp",
    )
    for relative in files:
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "fat label")


def install_exfat() -> None:
    """Haiku's exFAT add-on, copied so R5 can write it. The host test stays
    out of the tree that jam compiles."""
    root = pathlib.Path(__file__).resolve().parents[1]
    source = root / "distro/kernel/src/add-ons/kernel/file_systems/exfat"
    dest = HAIKU / "src/add-ons/kernel/file_systems/exfat"
    dest.mkdir(parents=True, exist_ok=True)
    for path in sorted(source.iterdir()):
        if path.name == "exfat_host.cpp":
            continue
        if path.suffix in {".cpp", ".h"} or path.name == "Jamfile":
            install_file(path, dest / path.name, "exfat")


def install_recovery() -> None:
    """The recovery partition (docs/design/INSTALLER.md, section 16): its GPT
    type, the read-only boot mount with write_overlay, and the shared header
    that mount_server, Tracker, DriveSetup, the installer and the recovery
    app read. The loader item is in menu.cpp (install_boot_menu())."""
    root = pathlib.Path(__file__).resolve().parents[1]
    for relative in (
        "headers/private/storage/R5RecoveryPartition.h",
        "src/add-ons/kernel/partitioning_systems/gpt/gpt_known_guids.h",
        "src/system/kernel/fs/vfs_boot.cpp",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "recovery")

    # The Recovery app (distro/rest/src/apps/recovery, copied by
    # apply-rest-native.py): built, and in the system package of both
    # images, where it runs only on the recovery partition.
    insert_once(HAIKU / "src/apps/Jamfile",
        "HaikuSubInclude installer ;\n",
        "HaikuSubInclude installer ;\nHaikuSubInclude recovery ;\n",
        "HaikuSubInclude recovery ;", "recovery app")
    minimum = HAIKU / "build/jam/images/definitions/minimum"
    insert_once(minimum,
        "\tInstaller\n\tNetworkStatus\n",
        "\tInstaller\n\tNetworkStatus\n\tRecovery\n",
        "\tRecovery\n", "recovery app in SYSTEM_APPS")
    for path, line in ((HAIKU / "src/apps/Jamfile",
            "HaikuSubInclude recovery ;\n"), (minimum, "\tRecovery\n")):
        count = path.read_text(encoding="utf-8").count(line)
        if count != 1:
            raise SystemExit(f"{path}: {line.strip()!r} appears {count} "
                "times")


def install_iommu() -> None:
    """IOMMU round 1 (#4719, docs/KERNEL.md "DMA mapping and the IOMMU"):
    the DMA layer (generic/dma/v1, MIT), the AMD-Vi module (iommu/amd_vi/v1,
    MIT), DMAResource and compat bus_dma routed through it, the "iommu"
    kernel setting and the "Disable IOMMU" boot-menu item. The package and
    boot-module lines are in distro/desktop/build/jam/packages/Haiku."""
    root = pathlib.Path(__file__).resolve().parents[1]
    (HAIKU / "src/add-ons/kernel/generic/dma").mkdir(exist_ok=True)
    (HAIKU / "src/add-ons/kernel/iommu/amd_vi").mkdir(parents=True,
        exist_ok=True)
    for relative in (
        "headers/os/drivers/DMA.h",
        "headers/private/kernel/r5_iommu.h",
        "headers/private/system/safemode_defs.h",
        "src/add-ons/kernel/generic/dma/Jamfile",
        "src/add-ons/kernel/generic/dma/dma.cpp",
        "src/add-ons/kernel/iommu/Jamfile",
        "src/add-ons/kernel/iommu/amd_vi/Jamfile",
        "src/add-ons/kernel/iommu/amd_vi/amd_vi.cpp",
        "src/system/kernel/main.cpp",
        "src/system/kernel/device_manager/dma_resources.h",
        "src/system/kernel/device_manager/dma_resources.cpp",
        "src/system/boot/loader/menu.cpp",
        "src/libs/compat/freebsd_network/bus_dma.cpp",
        "src/libs/compat/freebsd_network/device.c",
        "src/libs/compat/freebsd_network/compat/sys/bus.h",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "iommu")
    jam = HAIKU / "src/add-ons/kernel/generic/Jamfile"
    anchor = "SubInclude HAIKU_TOP src add-ons kernel generic dpc ;\n"
    line = "SubInclude HAIKU_TOP src add-ons kernel generic dma ;\n"
    insert_once(jam, anchor, anchor + line, line, "dma jam")
    if jam.read_text(encoding="utf-8").count(line) != 1:
        raise SystemExit(f"{jam}: dma SubInclude is not there exactly once")
    jam = HAIKU / "src/add-ons/kernel/Jamfile"
    anchor = "SubInclude HAIKU_TOP src add-ons kernel interrupt_controllers ;\n"
    line = "SubInclude HAIKU_TOP src add-ons kernel iommu ;\n"
    insert_once(jam, anchor, anchor + line, line, "iommu jam")
    if jam.read_text(encoding="utf-8").count(line) != 1:
        raise SystemExit(f"{jam}: iommu SubInclude is not there exactly once")


def install_airos_storage() -> None:
    """Storage fixes from air/OS (airos-works/haiku, jmgasper, MIT) in
    Haiku files R5 had no copy of yet. THIRD_PARTY_NOTICES.md, "Storage
    fixes from air/OS", names the commits. Journal.cpp and
    IOSchedulerSimple.cpp carry these fixes too; install_renku_driver_fixes()
    copies them."""
    root = pathlib.Path(__file__).resolve().parents[1]
    files = (
        "src/add-ons/kernel/file_systems/layers/write_overlay/write_overlay.cpp",
        # R5: sync() of a volume with nothing to write is no error
        "src/add-ons/kernel/file_systems/layers/attribute_overlay/attribute_overlay.cpp",
        "src/add-ons/kernel/file_systems/layers/log_overlay/log_overlay.cpp",
        "headers/private/fs_shell/fssh_api_wrapper.h",
        # R5: the wait for removed pages, for the host tests
        "headers/private/fs_shell/fssh_fs_cache.h",
        "src/tools/fs_shell/fd.cpp",
        "src/tools/fs_shell/fd.h",
        "src/tools/fs_shell/file_cache.cpp",
        # R5: a cut attribute waits for its removed pages
        "src/add-ons/kernel/file_systems/bfs/Attribute.cpp",
        "src/add-ons/kernel/file_systems/bfs/Inode.h",
        "src/add-ons/kernel/file_systems/bfs/Journal.h",
        # R5: a resize that fails stops the volume
        "src/add-ons/kernel/file_systems/bfs/ResizeVisitor.cpp",
        "src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_fat.c",
        "src/add-ons/kernel/partitioning_systems/gpt/Header.cpp",
        "src/add-ons/kernel/partitioning_systems/gpt/Header.h",
        "src/add-ons/kernel/partitioning_systems/gpt/gpt.cpp",
        "src/add-ons/kernel/partitioning_systems/intel/PartitionMap.cpp",
        "src/add-ons/kernel/partitioning_systems/intel/PartitionMapWriter.cpp",
        "src/tools/fs_shell/block_cache.cpp",
        # R5: the target of a symlink that does not fit
        "src/tools/fs_shell/command_cp.cpp",
        "src/tools/fs_shell/fssh.cpp",
        "src/tools/fs_shell/fuse.cpp",
        # R5: removing an entry while walking the table lost others (#5847)
        "src/tools/fs_shell/hash.cpp",
        # R5: a part of a disk has its own size, and an end (#6234)
        "src/tools/fs_shell/partition_support.cpp",
        "src/tools/fs_shell/partition_support.h",
        "src/tools/fs_shell/uio.cpp",
        "src/tools/fs_shell/unistd.cpp",
        "src/add-ons/kernel/file_systems/packagefs/indices/LastModifiedIndex.cpp",
        "src/add-ons/kernel/file_systems/packagefs/kernel_interface.cpp",
        "src/add-ons/kernel/file_systems/packagefs/util/TwoKeyAVLTree.h",
        "src/add-ons/kernel/file_systems/packagefs/volume/Volume.cpp",
        "src/add-ons/kernel/file_systems/ramfs/Attribute.h",
        "src/add-ons/kernel/file_systems/ramfs/AttributeIndexImpl.cpp",
        "src/add-ons/kernel/file_systems/ramfs/AttributeIndexImpl.h",
        "src/add-ons/kernel/file_systems/ramfs/LastModifiedIndex.cpp",
        "src/add-ons/kernel/file_systems/ramfs/SizeIndex.cpp",
        # R5: a search moves on when its file goes away (#6269, #6261, #6259)
        "src/add-ons/kernel/file_systems/ramfs/Attribute.cpp",
        "src/add-ons/kernel/drivers/disk/virtual/ram_disk/cache_support.h",
        "src/add-ons/kernel/file_systems/ramfs/Directory.cpp",
        "src/add-ons/kernel/file_systems/ramfs/Index.cpp",
        "src/add-ons/kernel/file_systems/ramfs/Index.h",
        "src/add-ons/kernel/file_systems/ramfs/IndexDirectory.cpp",
        "src/add-ons/kernel/file_systems/ramfs/IndexDirectory.h",
        "src/add-ons/kernel/file_systems/ramfs/IndexImpl.h",
        "src/add-ons/kernel/file_systems/ramfs/LastModifiedIndex.h",
        "src/add-ons/kernel/file_systems/ramfs/NameIndex.cpp",
        "src/add-ons/kernel/file_systems/ramfs/NameIndex.h",
        "src/add-ons/kernel/file_systems/ramfs/Node.cpp",
        "src/add-ons/kernel/file_systems/ramfs/SizeIndex.h",
        "src/add-ons/kernel/file_systems/ramfs/TwoKeyAVLTree.h",
        "src/add-ons/kernel/file_systems/ramfs/kernel_interface.cpp",
        # R5: no old memory in an attribute that gets longer (#6253)
        "src/add-ons/kernel/file_systems/cdda/kernel_interface.cpp",
        "src/add-ons/kernel/file_systems/ramfs/DataContainer.cpp",
        "src/system/kernel/device_manager/IOSchedulerSimple.h",
        # AIROS-STORAGE-FILES
    )
    for relative in files:
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "air/OS storage")


def install_fs_shell_unmount() -> None:
    """fs_shell's unmount frees the volume fs_mount() allocated (#5526).
    fs_shell is only in the host tools (bfs_shell, the image build)."""
    root = pathlib.Path(__file__).resolve().parents[1]
    relative = "src/tools/fs_shell/vfs.cpp"
    install_file(root / "distro/kernel" / relative, HAIKU / relative,
        "fs_shell unmount")


def install_port_rights_test() -> None:
    """port_rights_test (accounts audit P2, docs/KERNEL.md "Ports"): the
    lead's check of the port rules, in /bin of the regular image like the
    Bluetooth tests."""
    root = pathlib.Path(__file__).resolve().parents[1]
    (HAIKU / "src/bin/port_rights_test").mkdir(exist_ok=True)
    for name in ("Jamfile", "port_rights_test.cpp"):
        relative = "src/bin/port_rights_test/" + name
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "port_rights_test")
    jam = HAIKU / "src/bin/Jamfile"
    jam_line = "SubInclude HAIKU_TOP src bin port_rights_test ;\n"
    anchor = "SubInclude HAIKU_TOP src bin writembr ;\n"
    insert_once(jam, anchor, anchor + jam_line, jam_line,
        "port_rights_test jam")
    image = HAIKU / "build/jam/images/definitions/regular"
    image_line = "SYSTEM_BIN += port_rights_test ;\n"
    anchor = "SYSTEM_BIN += userguide quicktour welcome ;\n"
    insert_once(image, anchor, anchor + image_line, image_line,
        "port_rights_test image")
    for path, line in ((jam, jam_line), (image, image_line)):
        count = path.read_text(encoding="utf-8").count(line)
        if count != 1:
            raise SystemExit(f"{path}: {line.strip()!r} appears {count} "
                "times")


def install_airos_kernel() -> None:
    """Kernel and VM fixes from air/OS (airos-works/haiku, jmgasper, MIT) in
    Haiku files R5 had no copy of yet. THIRD_PARTY_NOTICES.md, "Kernel and
    VM fixes from air/OS", names the commits."""
    root = pathlib.Path(__file__).resolve().parents[1]
    files = (
        "headers/private/kernel/arch/arm64/arm_registers.h",
        "headers/private/kernel/arch/x86/arch_thread.h",
        "headers/private/kernel/condition_variable.h",
        "headers/private/kernel/low_resource_manager.h",
        "headers/private/kernel/vm/VMArea.h",
        "headers/private/kernel/vm/VMCache.h",
        "src/system/boot/platform/efi/arch/x86/arch_smp.cpp",
        "src/system/boot/platform/efi/arch/x86/smp_trampoline.S",
        "src/system/boot/platform/efi/arch/x86_64/long_smp_trampoline.S",
        "src/system/kernel/arch/arm64/arch_int.cpp",
        "src/system/kernel/arch/arm64/arch_thread.cpp",
        "src/system/kernel/arch/riscv64/arch_thread.cpp",
        # R5: a barrier for the branch predictors between accounts
        "src/system/kernel/arch/x86/arch_thread.cpp",
        # R5: that barrier for a program that changes its account
        "src/system/kernel/usergroup.cpp",
        "src/system/kernel/arch/x86/arch_user_debugger.cpp",
        # R5: a cancelled callback waits with a condition that is initialized
        "src/system/kernel/DPC.cpp",
        "src/system/kernel/condition_variable.cpp",
        "src/system/kernel/device_manager/legacy_drivers.cpp",
        "src/system/kernel/events/event_queue.cpp",
        "src/system/kernel/events/wait_for_objects.cpp",
        "src/system/kernel/fs/fifo.cpp",
        "src/system/kernel/fs/vfs_request_io.cpp",
        "src/system/kernel/locks/lock.cpp",
        "src/system/kernel/low_resource_manager.cpp",
        "src/system/kernel/sem.cpp",
        "src/system/kernel/vm/VMAnonymousCache.cpp",
        "src/system/kernel/vm/VMAnonymousNoSwapCache.cpp",
        "src/system/kernel/vm/VMArea.cpp",
        "src/system/kernel/vm/VMCache.cpp",
        "src/tests/system/kernel/Jamfile",
        "src/tests/system/kernel/fragmented_image_test.cpp",
        "src/tests/system/kernel/fragmented_mmap_test.cpp",
        "src/tests/system/kernel/fragmented_read_test.cpp",
        "src/tests/add-ons/kernel/kernelland_emu/low_resource_manager.cpp",
    )
    for relative in files:
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "air/OS kernel")


def install_futex_test() -> None:
    """futex_test (docs/KERNEL.md, "Futex"): the lead's check of
    r5_futex_wait() and r5_futex_wake(), in /bin of the regular image like
    port_rights_test."""
    root = pathlib.Path(__file__).resolve().parents[1]
    (HAIKU / "src/bin/futex_test").mkdir(exist_ok=True)
    for name in ("Jamfile", "futex_test.cpp"):
        relative = "src/bin/futex_test/" + name
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "futex_test")
    jam = HAIKU / "src/bin/Jamfile"
    jam_line = "SubInclude HAIKU_TOP src bin futex_test ;\n"
    anchor = "SubInclude HAIKU_TOP src bin writembr ;\n"
    insert_once(jam, anchor, anchor + jam_line, jam_line, "futex_test jam")
    image = HAIKU / "build/jam/images/definitions/regular"
    image_line = "SYSTEM_BIN += futex_test ;\n"
    anchor = "SYSTEM_BIN += userguide quicktour welcome ;\n"
    insert_once(image, anchor, anchor + image_line, image_line,
        "futex_test image")
    for path, line in ((jam, jam_line), (image, image_line)):
        count = path.read_text(encoding="utf-8").count(line)
        if count != 1:
            raise SystemExit(f"{path}: {line.strip()!r} appears {count} "
                "times")


def install_renku_driver_fixes() -> None:
    """Haiku files that only carry driver and storage fixes ported from
    RenkuOS (RenkuOS/Source, MIT), 14 Dec 2026. The fixed lines are SPDX
    snippets with the author's copyright; THIRD_PARTY_NOTICES.md lists the
    commits."""
    root = pathlib.Path(__file__).resolve().parents[1]
    for relative in (
        "src/add-ons/kernel/bus_managers/usb/Transfer.cpp",
        "src/add-ons/kernel/busses/usb/xhci_isochronous.h",
        "src/add-ons/kernel/bus_managers/virtio/VirtioQueue.cpp",
        "src/add-ons/kernel/busses/virtio/virtio_pci/virtio_pci.cpp",
        "src/add-ons/kernel/drivers/disk/nvme/libnvme/nvme_internal.h",
        "src/add-ons/kernel/drivers/disk/nvme/libnvme/nvme_quirks.c",
        "src/add-ons/kernel/file_systems/bfs/Journal.cpp",
        "src/add-ons/kernel/file_systems/shared/QueryParserUtils.cpp",
        "src/add-ons/kernel/file_systems/udf/Recognition.cpp",
        "src/add-ons/kernel/file_systems/udf/Volume.cpp",
        "src/system/kernel/device_manager/IOSchedulerSimple.cpp",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "RenkuOS driver fixes")


def install_hotkeys() -> None:
    """Keys the firmware reports instead of the keyboard (air/OS group 6,
    docs/design/AIROS-G6-KEYS.md): acpi_video in drivers/display (ported
    from air/OS), acpi_thinkpad in drivers/power, and the HP part of the wmi
    driver, with the shared r5_hotkeys.h. The package lines are in
    distro/desktop/build/jam/packages/Haiku."""
    root = pathlib.Path(__file__).resolve().parents[1]
    for folder in ("src/add-ons/kernel/drivers/display/acpi_video",
            "src/add-ons/kernel/drivers/power/acpi_thinkpad"):
        (HAIKU / folder).mkdir(exist_ok=True)
    for relative in (
        "headers/private/drivers/r5_hotkeys.h",
        "headers/private/drivers/r5_keyboard_light.h",
        "src/add-ons/kernel/drivers/display/acpi_video/Jamfile",
        "src/add-ons/kernel/drivers/display/acpi_video/acpi_video.cpp",
        "src/add-ons/kernel/drivers/power/acpi_thinkpad/Jamfile",
        "src/add-ons/kernel/drivers/power/acpi_thinkpad/acpi_thinkpad.cpp",
        "src/add-ons/kernel/drivers/wmi/Jamfile",
        "src/add-ons/kernel/drivers/wmi/WMIACPI.cpp",
        "src/add-ons/kernel/drivers/wmi/WMIHP.cpp",
        "src/add-ons/kernel/drivers/wmi/WMIPrivate.h",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "hotkeys")
    for jam, anchor, line in (
        (HAIKU / "src/add-ons/kernel/drivers/display/Jamfile",
            "#Depends display_adapter : acpi ;\n",
            "SubInclude HAIKU_TOP src add-ons kernel drivers display "
                "acpi_video ;\n"),
        (HAIKU / "src/add-ons/kernel/drivers/power/Jamfile",
            "SubInclude HAIKU_TOP src add-ons kernel drivers power acpi_lid ;\n",
            "SubInclude HAIKU_TOP src add-ons kernel drivers power "
                "acpi_thinkpad ;\n"),
    ):
        insert_once(jam, anchor, anchor + line, line, "hotkeys jam")
        if jam.read_text(encoding="utf-8").count(line) != 1:
            raise SystemExit(f"{jam}: hotkeys SubInclude is not there exactly once")


def install_sensors() -> None:
    """The accelerometer behind the AMD Sensor Fusion Hub (drivers/sensor/
    amd_sfh, docs/design/TOUCH.md 4.4), its headers, and r5accel, which shows
    what it measures. The package line of the driver is in
    distro/desktop/build/jam/packages/Haiku."""
    root = pathlib.Path(__file__).resolve().parents[1]
    driver = "src/add-ons/kernel/drivers/sensor/amd_sfh"
    for folder in (driver, "src/bin/r5accel"):
        (HAIKU / folder).mkdir(exist_ok=True)
    for relative in (
        "headers/private/drivers/accelerometer.h",
        "headers/private/drivers/r5_accelerometer.h",
        driver + "/Jamfile",
        driver + "/AmdSfhHub.h",
        driver + "/amd_sfh.cpp",
        "src/bin/r5accel/Jamfile",
        "src/bin/r5accel/r5accel.cpp",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "sensors")
    for path, anchor, line in (
        (HAIKU / "src/add-ons/kernel/drivers/sensor/Jamfile",
            "SubInclude HAIKU_TOP src add-ons kernel drivers sensor "
                "acpi_als ;\n",
            "SubInclude HAIKU_TOP src add-ons kernel drivers sensor "
                "amd_sfh ;\n"),
        (HAIKU / "src/bin/Jamfile",
            "SubInclude HAIKU_TOP src bin writembr ;\n",
            "SubInclude HAIKU_TOP src bin r5accel ;\n"),
        (HAIKU / "build/jam/images/definitions/regular",
            "SYSTEM_BIN += userguide quicktour welcome ;\n",
            "SYSTEM_BIN += r5accel ;\n"),
    ):
        insert_once(path, anchor, anchor + line, line, "sensors")
        if path.read_text(encoding="utf-8").count(line) != 1:
            raise SystemExit(f"{path}: {line.strip()} is not there once")


def install_sleep() -> None:
    """Sleep (docs/POWER.md, section 6): the kernel's part and the devices
    QEMU has. The S3 core and the PCI, ACPI, NVMe and xHCI parts come from
    air/OS (airos-works/haiku, jmgasper, MIT); THIRD_PARTY_NOTICES.md,
    "Sleep and wake from air/OS", names the commits."""
    root = pathlib.Path(__file__).resolve().parents[1]
    for relative in (
        "headers/private/kernel/r5_sleep.h",
        "headers/private/kernel/r5_sleep_drivers.h",
        "headers/private/kernel/r5_sleep_gate.h",
        "headers/private/kernel/r5_sleep_idle.h",
        "headers/private/kernel/r5_sleep_mark.h",
        "headers/private/kernel/r5_usb.h",
        "headers/private/kernel/r5_amd_pmc.h",
        "headers/private/kernel/r5_sleep_tables.h",
        "headers/private/kernel/r5_sleep_order.h",
        "headers/private/kernel/r5_sleep_worker.h",
        "headers/private/kernel/r5_rtc.h",
        "src/add-ons/kernel/drivers/power/acpi_button/acpi_button.cpp",
        "src/add-ons/kernel/drivers/power/acpi_lid/acpi_lid.cpp",
        "headers/private/kernel/kdevice_manager.h",
        "headers/private/kernel/real_time_clock.h",
        "headers/private/kernel/arch/x86/arch_kernel_args.h",
        "headers/private/kernel/arch/x86/descriptors.h",
        "headers/private/kernel/arch/x86/ioapic.h",
        "headers/private/kernel/arch/x86/r5_amd_smn.h",
        "src/add-ons/kernel/drivers/power/amd_thermal/amd_thermal.cpp",
        "src/add-ons/kernel/drivers/power/acpi_thermal/acpi_thermal.c",
        "src/add-ons/kernel/drivers/power/pch_thermal/pch_thermal.cpp",
        "headers/private/system/r5_sleep_request.h",
        "headers/os/drivers/ACPI.h",
        "src/system/boot/platform/bios_ia32/mmu.cpp",
        "src/system/kernel/r5_sleep.cpp",
        "src/system/kernel/messaging/MessagingService.cpp",
        "src/system/kernel/messaging/MessagingService.h",
        "src/add-ons/kernel/drivers/graphics/common/r5_bochs_sleep.h",
        "src/add-ons/kernel/drivers/graphics/common/r5_bochs_sleep.cpp",
        "src/add-ons/kernel/drivers/graphics/framebuffer/Jamfile",
        "src/add-ons/kernel/drivers/graphics/framebuffer/driver.cpp",
        "src/add-ons/kernel/drivers/graphics/vesa/Jamfile",
        "src/add-ons/kernel/drivers/graphics/vesa/driver.cpp",
        "src/add-ons/kernel/bus_managers/virtio/VirtioModule.cpp",
        "src/add-ons/kernel/bus_managers/virtio/VirtioDevice.cpp",
        "src/add-ons/kernel/bus_managers/virtio/VirtioPrivate.h",
        "src/add-ons/kernel/drivers/disk/virtual/virtio_block/virtio_block.cpp",
        "src/add-ons/kernel/bus_managers/ps2/ps2_common.cpp",
        "src/add-ons/kernel/bus_managers/ps2/ps2_keyboard.cpp",
        "src/libs/compat/freebsd_network/driver.c",
        "src/add-ons/kernel/drivers/disk/nvme/libnvme/nvme.h",
        "src/add-ons/kernel/busses/scsi/ahci/ahci_controller.cpp",
        "src/add-ons/kernel/busses/scsi/ahci/ahci_controller.h",
        "src/add-ons/kernel/busses/scsi/ahci/ahci_port.h",
        "src/add-ons/kernel/busses/scsi/ahci/ahci_sim.cpp",
        "src/add-ons/kernel/bus_managers/pci/pci_module.cpp",
        "src/add-ons/kernel/bus_managers/pci/pci_root.cpp",
        "src/system/kernel/arch/x86/r5_rtc_alarm.h",
        "src/system/kernel/arch/x86/r5_s0ix_vendor.cpp",
        "src/system/kernel/arch/x86/r5_s0ix_vendor.h",
        "src/system/kernel/arch/x86/r5_s2idle.cpp",
        "src/system/kernel/arch/x86/r5_suspend.cpp",
        "src/system/kernel/arch/x86/64/r5_suspend_asm.S",
        "src/add-ons/kernel/bus_managers/acpi/ACPICAHaiku.cpp",
        "src/add-ons/kernel/bus_managers/acpi/ACPIPrivate.h",
        "src/add-ons/kernel/bus_managers/acpi/BusManager.cpp",
        "src/add-ons/kernel/bus_managers/acpi/r5_device_power.h",
        "headers/private/kernel/r5_pci_extended.h",
        "headers/private/kernel/r5_sleep_power.h",
    ):
        install_file(root / "distro/kernel" / relative, HAIKU / relative,
            "sleep")
    jam = HAIKU / "src/system/kernel/arch/x86/Jamfile"
    for anchor, line in (
        ("\t\tstubs.S\n", "\t\tr5_suspend.cpp\n"),
        ("\t\tr5_suspend.cpp\n", "\t\tr5_suspend_asm.S\n"),
        ("\t\tr5_suspend_asm.S\n", "\t\tr5_s2idle.cpp\n"),
        ("\t\tr5_s2idle.cpp\n", "\t\tr5_s0ix_vendor.cpp\n"),
    ):
        insert_once(jam, anchor, anchor + line, line, "sleep jam")
    insert_once(HAIKU / "src/system/kernel/Jamfile", "\tshutdown.cpp\n",
        "\tr5_sleep.cpp\n\tshutdown.cpp\n", "\tr5_sleep.cpp\n",
        "sleep jam")


def main() -> int:
    install_smp_boot()
    install_kernel_sources()
    install_pstate()
    install_usb_stability()
    install_gpio()
    install_efi_runtime()
    install_boot_menu()
    install_recovery()
    install_boot_try()
    install_rtsx()
    install_bfs_sticky()
    install_bfs_phase0()
    install_kit_crypt()
    install_fat()
    install_exfat()
    install_iommu()
    install_airos_storage()
    install_fs_shell_unmount()
    install_port_rights_test()
    install_futex_test()
    install_airos_kernel()
    install_renku_driver_fixes()
    install_hotkeys()
    install_sensors()
    install_sleep()
    # i2c_hid (RenkuOS b37a078925) and x86_acpi_cstates (air/OS 2c48d1ae0)
    # are listed in the native build/jam/packages/Haiku in distro/desktop.
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
