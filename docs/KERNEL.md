# Kernel and CPU

Audit of the AMD64 kernel and boot loader that R5 actually builds. Source of the limits is the Haiku tree at `/home/nickr/r5os/haiku`. `scripts/apply-kernel-bugs.py` copies `distro/boot/bios_ia32/smp.cpp`, `distro/kernel/src/system/kernel/arch/x86/arch_timer.cpp`, and `arch_cpu.cpp` over that tree. Those two kernel files keep the Haiku MIT header and the NewOS notice. The R5 edits are MIT `SPDX-Snippet` blocks: TSC divide guards (Haiku #20400), the `r5_pstate` publish call, and the microcode match on `installed_cpu`. A successful boot logs `R5 kernel: arch_timer TSC guards active` and `R5 kernel: arch_cpu from distro, microcode match uses installed_cpu`. Haiku, Inc. and the original authors keep the credit on the unmodified portions. This is source inspection and the boots already recorded in `CHANGELOG.md` and `docs/vbox.md`. It is not a 64-CPU test, a 128-CPU test, or a bare-metal boot of the Ryzen 5 5625U.

No kernel source was changed for this audit. The read-only snapshot
further down was added later. It does not write a P-state.

## What already works

R5 AMD64 defaults to the BIOS boot platform and also builds the EFI loader.

`build/jam/ArchitectureRules` (x86_64 case): `HAIKU_KERNEL_PLATFORM ?= bios_ia32`, and boot targets `bios_ia32`, `efi`, `pxe_ia32`. The kernel sources live under `src/system/kernel/arch/x86`.

`scripts/run-qemu-r5.sh` starts QEMU with `-machine pc` (SeaBIOS), `-smp 2`, and `-cpu host` when KVM is available, otherwise `-cpu Nehalem,+smap,+smep` (x86-64-v2). `qemu64` is below that baseline and stops in the loader. `scripts/run-vbox-r5.ps1` defaults to `--cpus 2` and `--firmware bios`. Those two scripts never reach the EFI loader.

CPU identification in `src/system/kernel/arch/x86/arch_cpu.cpp` reads the vendor string, family, extended family, model, extended model, and stepping from leaf 1, then the brand string from leaves `0x80000002`–`0x80000004` (around lines 1215–1297). Named feature bits include x2APIC (`FEATURE_EXT` / `EXT_X2APIC`, line 445), Intel HWP (lines 471–483), hybrid (`FEATURE_7_EDX` / `HYBRID_CPU`, line 530), AMD hardware P-states, and invariant TSC (lines 541–542). A per-CPU feature mismatch with the boot CPU is detected only inside the optional feature dump (`sameAsBoot`, around line 388). That dump does not change scheduling.

Topology:

- AMD: `detect_amd_cpu_topology()` (line 591) uses leaf 1 for the logical-ID width and leaf `0x80000008` for the core-ID width, then builds SMT / core / package masks.
- Intel: `detect_intel_cpu_topology_x2apic()` (line 668) prefers leaf `0x1F`, then leaf `0xB`. It records level type 1 (SMT) and type 2 (core). The initial x2APIC ID comes from leaf 11 `EDX` (`get_intel_cpu_initial_x2apic_id`, line 659).

The kernel local-APIC code (`src/system/kernel/arch/x86/apic.cpp`) can run in x2APIC mode. `apic_init()` (line 285) sets that mode when leaf 1 reports x2APIC and either the hypervisor bit is set or `IA32_APIC_BASE` already has the x2APIC enable bit. Inter-processor interrupts then write the full 32-bit destination through the MSR (`apic_set_interrupt_command`, line 159, destination in bits 63:32). Unicast IPI uses the physical APIC ID stored at boot (`arch_smp.cpp` `arch_smp_send_ici`, line 317). With x2APIC off, the same function shifts that ID by 24 into the legacy ICR, so only the low 8 bits are delivered.

The EFI loader (`src/system/boot/platform/efi/arch/x86/arch_smp.cpp`) parses both MADT local-APIC entries and `ACPI_MADT_PROCESSOR_LOCAL_X2_APIC` (line 224), stores the 32-bit `x2apic_id`, and sends startup IPIs through the same MSR path when x2APIC is already enabled.

`cpu_ent gCPU[SMP_MAX_CPUS]` is the scheduler-facing CPU table (`src/system/kernel/cpu.cpp` line 30). `CPUSet` is a bitmap of `SMP_MAX_CPUS` bits (`headers/private/kernel/smp.h`, `kArraySize`). At 64 CPUs that is two `uint32` words. There is no separate public `B_MAX_CPU_COUNT`.

## Three different limits

These are not the same capability.

| Limit | Where it is enforced | What it allows |
| --- | --- | --- |
| 64 logical CPUs | `SMP_MAX_CPUS` in the BIOS and EFI platform headers | At most 64 entries in `gCPU`, `cpu_kstack`, and `cpu_apic_id` |
| 8-bit APIC ID | BIOS loader MADT parse and legacy ICR `<< 24` | IDs 0–255. CPU 64 can still have ID 0–255 |
| x2APIC / ID above 255 | EFI loader and the kernel MSR path, not the BIOS loader | 32-bit IDs, only if that path is the one that boots |

A 6-core / 12-thread Ryzen 5 5625U sits inside all three, if its firmware leaves xAPIC mode on and lists ordinary local-APIC MADT entries. That machine has not been booted for this audit. A 128-vCPU QEMU guest does not.

## Findings

### 1. BIOS SMP startup could wait forever — fixed in the R5 loader, seen on 2 vCPUs

Severity: was a boot hang. The current distro copy bounds it. User impact on the old loader: cold start with 2 CPUs stays on gray splash icons. Implementation risk of the existing fix: low. It is already in tree.

`distro/boot/bios_ia32/smp.cpp` `smp_boot_other_cpus()` (line 496) tries each CPU three times. `start_application_cpu()` waits about a second (`cpu_relax` loop at line 480) instead of spinning with no timeout. If that CPU never answers, `num_cpus` is cut to the CPUs that did start (line 537) so the kernel does not wait on a hole. `scripts/apply-kernel-bugs.py` `install_smp_boot()` copies this file over the Haiku BIOS loader.

Seen: VirtualBox, firmware BIOS, 2 CPUs, 2026-10-30 13:18 Europe/Amsterdam, image `generated/r5-os-smpfix.vdi`. Serial showed `smp: booting 1 other cpu`, then kernel `CPU 1` and `scheduler_init: found 2 logical cpus`. The give-up path did not run. The daily VDI was not that image. Details: `CHANGELOG.md`, `docs/vbox.md`.

Not seen: the retry under load, a CPU that fails and is dropped, reboot/shutdown stress, or more than 2 CPUs.

### 2. `SMP_MAX_CPUS` is 64 on both AMD64 boot platforms

Severity: hard cap. No effect on the reference laptop or the current 2-vCPU VM. Breaks any machine or VM with 65 or more logical processors. Risk of raising it: medium. Every array sized from the macro, and the boot loader and kernel, must move together.

Authoritative defines:

- `headers/private/kernel/boot/platform/bios_ia32/platform_kernel_args.h` line 18: `#define SMP_MAX_CPUS 64`
- `headers/private/kernel/boot/platform/efi/platform_kernel_args.h` line 21: `#define SMP_MAX_CPUS 64`
- amiga, atari, open firmware, u-boot, and routerboard headers: `1` (those platforms are not R5 targets)

Consumers that grow with the constant (39 files under `src/` and `headers/` reference the macro):

- `kernel_args.h` line 67: `addr_range cpu_kstack[SMP_MAX_CPUS]`
- `arch_kernel_args.h` lines 36–37: `uint32 cpu_apic_id[SMP_MAX_CPUS]` and `cpu_apic_version[SMP_MAX_CPUS]`
- `cpu.cpp` line 30: `cpu_ent gCPU[SMP_MAX_CPUS]`
- `arch_smp.cpp` lines 46–47: `sCPUAPICIds` and `sAPICVersions`
- `CPUSet::kArraySize` in `smp.h`
- `scheduler_profiler.h` lines 78–79: per-CPU profiler stacks

The BIOS MADT walk (`distro/boot/bios_ia32/smp.cpp` line 278) stops storing CPUs at 64. The message is a `TRACE`, so a normal boot is silent. Further MADT entries are skipped, not started. The EFI walk does the same check (line 186).

`CPUSet::SetBit` does not check the index. A CPU number past the bitmap writes off the end. Today the cap at enumeration keeps `num_cpus` inside the array. Raising the constant without rebuilding both sides of `kernel_args` would desynchronize the boot loader and the kernel.

Minimal fix, after a test, not before: one new constant used by the BIOS and EFI headers, rebuild loader and kernel together, and `dprintf` when a processor entry is dropped. Do not treat “64” as “APIC IDs above 255 work”.

### 3. The BIOS loader cannot see x2APIC processors or APIC IDs above 255

Severity: high on hardware that only publishes x2APIC MADT entries, or whose firmware has already turned x2APIC on. Low on the 5625U and on today’s QEMU and VirtualBox scripts, which use BIOS and a small CPU count. Risk: medium. The EFI loader already has the MSR path to copy. The BIOS trampoline and the “current CPU” lookup have to agree with it.

`distro/boot/bios_ia32/smp.cpp` MADT switch (line 276) handles `ACPI_MADT_LOCAL_APIC` and `ACPI_MADT_IO_APIC` only. The local APIC id stored at line 292 is the 8-bit MADT field. There is no `ACPI_MADT_PROCESSOR_LOCAL_X2_APIC` case. Unknown entry types fall through `default` and are ignored.

Startup IPIs (lines 443, 452, 469) write `cpu_apic_id[cpu] << 24` through the MMIO ICR. Bits above 7 are shifted out of the 32-bit register. `smp_get_current_cpu()` (line 329) reads the id as `uint8`. Two CPUs that differ only above bit 7 look like the same CPU, and the function returns 0 when nothing matches.

The file still has a safemode item “Disable X2APIC” (line 567) when CPUID says the feature exists. That flag is for the kernel. The loader itself never programs x2APIC.

The kernel will turn x2APIC on later if the hypervisor bit is set (`apic.cpp` line 285), which QEMU and VirtualBox do. That happens after the BIOS loader has already started application processors with MMIO. It works when every ID fit in 8 bits and the firmware left xAPIC mode on. It does not recover processors the loader never stored.

Intel SDM: once `IA32_APIC_BASE` x2APIC is enabled, the MMIO register block is gone. A firmware that enables x2APIC before the OS would make these MMIO INIT/SIPI writes miss. That case is not reproduced here.

Minimal fix: in the BIOS loader, mirror the EFI loader. If the enable bit is set, parse type-9 MADT entries, keep the 32-bit id, and send INIT/SIPI with the MSR ICR. If the bit is clear, keep today’s MMIO path for IDs 0–255. Print a line when an entry is skipped because the id does not fit the mode in use.

### 4. Logical destination is programmed only for CPUs 0–7 in xAPIC mode

Severity: low for inter-processor interrupts. Possible for anything that still uses the logical destination register. Not reproduced.

`apic_per_cpu_init()` (`apic.cpp` line 327) writes the flat logical id `1 << cpu` only when x2APIC is off and `cpu < 8`. CPUs 8–63 keep whatever the firmware left in the LDR.

Kernel multicast IPI does not use that register in xAPIC mode. `arch_smp_send_multicast_ici()` (`arch_smp.cpp` line 258) calls `send_multicast_ici_physical()` unless x2APIC is on. Physical mode uses `sCPUAPICIds[i]` and the 8-bit ICR. So 9–64 CPUs with IDs that fit in 8 bits can still take an IPI.

In x2APIC mode the same function sends one logical-mode IPI per CPU, using `gCPU[i].arch.logical_apic_id` from the LDR MSR (`apic_logical_apic_id`, line 115). That path is not exercised by the 2-vCPU boots.

Minimal fix: leave this alone until a >8 CPU xAPIC boot shows a lost interrupt. If it does, send those IPIs in physical mode only, which is already what xAPIC multicast does.

### 5. AMD core-count fallback reads the wrong register — possible, dormant on Zen

**Status (build 10059):** on Zen and later the topology now comes from CPUID `0x8000001E` (air/OS `49eda6ac00`), so this fallback no longer runs there. The wrong result on Zen was the CmpLegacy override, not this line (`docs/reviews/KERNEL-AMD64-REVIEW.md`, finding 1). The legacy path for older AMD is unchanged. A syslog line `R5 CPU topology:` prints the raw words. Not yet booted on the 5625U.

Severity: possible wrong SMT/core masks. Not reproduced. The 5625U is Zen 3; if leaf `0x80000008` ECX bits 15:12 are non-zero, this line never runs.

`detect_amd_cpu_topology()` (`arch_cpu.cpp` around lines 602–607): when the 4-bit `ApicIdCoreIdSize` field is 0, the core count is `next_power_of_2((cpuid.regs.edx & 0xf) + 1)`. AMD documents that count in ECX bits 7:0 of the same leaf (`NC`), not in the low nibble of EDX. EDX on that leaf is a feature word on current AMD. The fallback would then see at most 16 cores and would often see 1.

There is no read of leaf `0x8000001E` (extended APIC id / threads per core / cores per compute unit). Zen topology is whatever `0x80000008` plus the leaf-1 logical count produce.

Minimal fix: use ECX bits 7:0 for the legacy count, and prefer leaf `0x8000001E` when the extended leaf allows it. Confirm on the 5625U by printing the masks before changing them. This belongs in the kernel topology code, not in a driver.

### 6. Intel hybrid CPUs are named and then ignored

**Status (build 10059):** each CPU now has a speed, `cpu_ent::capacity`, and the scheduler prefers the faster cores (air/OS `7abf76e985` and the scheduler commits after it). On x86 a performance core gets 1024 and an efficiency core 600; a Zen 5c core gets 768. Not tested on R5: there is no hybrid machine. The leaf `0x1F` levels below are unchanged.

Severity: none on the 5625U (one core type). On Alder Lake and newer, thread placement can prefer an efficiency core with no policy saying otherwise. Not reproduced. R5 has no hybrid test machine in the logs.

`get_hybrid_cpu_type()` (line 1170) returns 0 when the hybrid feature bit is clear. Otherwise it shifts CPUID leaf `0x1A` EAX by 24. `get_hybrid_cpu_type_string()` maps that to a name such as `"Atom"`. `cpu->arch.hybrid_type` is stored and printed (lines 1357–1366). A tree search finds `hybrid` only in `arch_cpu.cpp`. The scheduler does not read it.

Leaf `0x1F` level types other than SMT and core (module, tile, die) are ignored by the switch in `detect_intel_cpu_topology_x2apic()`. The loop stops when both SMT and core have been seen, or when the level type is 0, so a die-only leaf does not spin forever. The package mask can still be wrong. Not reproduced.

Where a later change belongs: scheduler (which core receives a thread). Reporting the type to userspace is a small kernel export plus a tool. No userspace program can see `hybrid_type` today.

### 7. No NUMA

Severity: none on a single-CCX laptop. Real on multi-socket or multi-CCD parts, where every allocation is treated as local. Not reproduced.

Search of `src/system` for `SRAT`, `SLIT`, and `numa` found no parser and no node map. Earlier hits on similar names (`kNumAsids`, `numArgs`) were unrelated. Memory and the scheduler are UMA.

Where it belongs: kernel (ACPI SRAT/SLIT, per-node free lists, scheduler domain). A userspace tool can only print what the kernel exports.

### 8. Power and frequency are detected more than they are controlled

Severity: laptops run at firmware-chosen P-states. No confirmed bug. Not a scalability bug.

`r5_pstate.cpp` reads AMD hardware P-states and CPPC, and Intel HWP capabilities, when those CPUID bits are set and the hypervisor bit is clear. It does not write an MSR. The write hook on `/dev/misc/r5_pstate` returns `B_NOT_ALLOWED`. Nothing in this tree programs `IA32_PM_ENABLE`. `arch_timer.cpp` reads AMD `MSR_F10H_PSTATEDEF(0)` to estimate TSC frequency. `apply-kernel-bugs.py` `patch_tsc_div0()` guards the CPUID TSC conversion against a zero divisor (Haiku #20400). That is a panic fix in the timer, not a power driver.

Invariant TSC is a named feature bit. A userspace power preference is not in this tree as an R5 component.

Idle (build 10059): `x86_cstates` takes its states from CPUID leaf 5, which on AMD lists C1 only. The image now also has `x86_acpi_cstates` (air/OS `2c48d1ae0c`, `32a4200329`, `e24004dc25`), which reads ACPI `_CST`, works on AMD, and is used instead of `x86_cstates` when the firmware has a state deeper than C1. The syslog says which module was found. A driver cannot yet keep the CPUs out of deep idle (RenkuOS `cpu_block_deep_idle()` is the candidate).

Where it belongs: MSRs and idle (kernel). A “balanced / performance” control, if one is added later, is a preference program talking to the kernel, not a new APIC path.

### 9. This pass did not certify the kernel free of races

The SMP boot stall in finding 1 is the CPU bug reproduced on R5. The TSC divisor guard is in the apply script so a zero CPUID frequency does not divide. No other race, deadlock, leak, or bad error path was executed for this audit. Absence from this document is not a clean bill of health.

## Test record

Executed:

- VirtualBox, BIOS firmware, 2 CPUs, SMP loader timeout in place, 2026-10-30 13:18 Europe/Amsterdam. Both logical CPUs entered the kernel. Serial only. Screen not watched. Give-up path not hit. Daily VDI not updated in that run.
- QEMU script remains `-smp 2`. No serial from a QEMU SMP run is cited here.

Not executed, and not claimed:

- QEMU `-smp` 8, 16, 64, or 128
- APIC IDs above 255, x2APIC left on by firmware, MADT type 9 only
- Topology printout on the Ryzen 5 5625U
- Intel hybrid, NUMA, HWP
- Parallel stress, reboot, and shutdown across those CPU counts
- EFI boot of an R5 image (the scripts force BIOS)

Proposed, in order, before any constant change:

1. QEMU KVM, `-smp 8`, BIOS, serial captured. Expect `scheduler_init: found 8 logical cpus`, eight `CPU n` lines, and a reboot that reaches the same count.
2. Same with `-smp 64`. Expect 64. Watch for a silent stop at 64 if the guest has more.
3. `-smp 128`. Expect the current loader to keep 64 and ignore the rest. Record the APIC ids QEMU chose. If they are all below 256, this tests the cap, not x2APIC.
4. QEMU `-device intel-iommu` is unnecessary. For IDs above 255 use a CPU model and topology that QEMU places in x2APIC (often `sockets`/`cores`/`threads` high enough, or a host with those ids). Boot once with the BIOS loader and once with an EFI firmware (`OVMF`) so the two loaders are compared on the same topology.
5. VirtualBox stays at 2 CPUs until QEMU 8 and 64 are boring. Then raise that VM’s CPU count only on a throwaway VDI. Do not attach `generated/r5-os.vdi`.
6. On the 5625U, after a normal boot: serial lines for vendor, brand, family, model, stepping, `found N logical cpus` with N = 12, and one IPI-heavy workload (build). That is the first hardware claim this document would accept.

## Roadmap

Correctness, already in the tree or small and local:

1. Keep the BIOS SMP timeout. Do not put the unbounded wait back.
2. Keep the TSC zero check.
3. When a CPU entry is dropped, print it at `dprintf` level (count, APIC id, reason). That is the whole change until a >64 or x2APIC boot exists.

Scalability and hardware, after the QEMU steps above:

4. BIOS loader: x2APIC MADT entries and MSR startup IPIs, matching the EFI loader. Still cap at 64 until step 5.
5. Raise `SMP_MAX_CPUS` from 64 to 128 in the BIOS and EFI headers together. Rebuild loader and kernel. Re-run QEMU 64 and 128. Stop if `kernel_args` layout or a `CPUSet` user assumes 64 by a private array.
6. AMD topology: ECX `NC` and leaf `0x8000001E`, checked on the 5625U before it is trusted.

Later modernization, not required for the reference machine:

7. Scheduler input from `hybrid_type` (Intel only; no R5 machine yet).
8. SRAT/SLIT and a scheduler domain, for multi-CCD and multi-socket.
9. HWP or AMD P-state requests. The frequency readout is the snapshot below. Requests are still not written. Safemode must leave the registers alone.

Do not start that work until this report has been reviewed. Do not import a Linux CPU driver to get there.

## Read-only frequency snapshot

This is the readout for GitHub issue 86. It does not change a P-state. The Ryzen 5 5625U was booted from USB on 3 Nov 2026. The kernel enumerated CPUs 0 through 11. `/home/r5-cpu.txt` on that volume says family `0x19`, model `0x50`, name `AMD Ryzen 5 5625U with Radeon Graphics`, `tsc_hz` 2295732986. Hardware P-state and CPPC are present. The three enabled P-states are 2300, 1800 and 1600 MHz, and the current index stayed 0. The log ends with `no msr write`. The same boot did not find a FAT boot sector, so that file is on the BeFS volume, not on the EFI partition. The logger now scans again later in boot. On the next stick, written at 14:48 Europe/Amsterdam, it preferred the FAT32 Windows EFI partition (`/dev/disk/nvme/0/0`) over the FAT12 USB partition and wrote the three log files there. Those three files were removed from Windows after the boot. That version skipped `/dev/disk/nvme` and then mounted the stick's own EFI partition. The boots at 16:14 and 16:23 Europe/Amsterdam stayed on the rocket after that mount. The logger no longer mounts a FAT partition. That program is `distro/cpu/r5_pstate_log.cpp`, MIT, copied by `scripts/apply-kernel-bugs.py`. The Radeon kernel files `driver.cpp` and `radeon_hd.cpp` are copied from `distro/graphics` with the Haiku MIT header kept and the R5 edits marked MIT. See `docs/GRAPHICS.md`. Windows can also read the BeFS file with `tools/r5-befs/r5_befs.py` without waiting for that copy.

`distro/kernel/x86/r5_pstate.cpp` runs from `arch_cpu_init_post_modules()`. It prints the vendor, family, model, brand string, and `gCPUClockSpeed`, then publishes the same text at `/dev/misc/r5_pstate`. Opening that device takes a new sample on the CPU that handles the open. The read hook copies it out with `user_memcpy`. A plain `memcpy` into that user buffer panics when SMAP is on (Ryzen 5 5625U, 3 Nov 2026, thread `r5_pstate_log`). The write hook returns `B_NOT_ALLOWED`.

AMD and Hygon, only when the matching CPUID bit is set:

- Hardware P-state: current index from MSR `0xC0010063`, and definitions `0xC0010064`–`0xC001006B`. Family `0x17` and `0x19` report MHz as `200 * fid / did`, with the same divisor limits as `init_tsc_with_msr()` in `arch_timer.cpp`. Other families print the raw register and `mhz n/a`.
- CPPC: capability `0xC00102B0`, enable `0xC00102B1`, request `0xC00102B3`, and status `0xC00102B4`.

Intel, only when HWP is enumerated: enable `0x770` first. Capabilities `0x771` and request `0x774` are read only when the enable bit is already 1, as Linux does (`intel_pstate_hwp_is_enabled()`): the Intel SDM allows the other HWP registers only after HWP is enabled. Until 11 Dec 2026 the report read `0x771` first, and that stopped the boot of a 12th-gen Intel laptop (issue #5259).

Every MSR read in the report goes through `x86_read_msr_safe()` (`<arch/x86/r5_msr.h>`). A register the CPU refuses shows as `not readable` instead of stopping the machine. The same call and `x86_write_msr_safe()` are used by `intel_pstates` and `amd_pstates`, which leave themselves out when a CPU refuses one of their registers. They work from `main2()` on, through the thread's fault handler; not in early per-CPU init. `/system/bin/r5_msr_fault_test` (root, AMD64) reads `0x771` through that path and prints `refused` or `readable` (`R5_PSTATE_MSR_FAULT_TEST`).

If CPUID says the machine is a hypervisor, none of those MSRs are read. QEMU sets that bit. A guest that is handed the feature bit without the register would otherwise take a general-protection fault on `rdmsr`.

`IA32_APERF` and `IA32_MPERF` are included when that feature bit is set and the hypervisor bit is clear. The kernel already reads those during CPU init.

`/system/bin/r5_pstate_log` is a job on `initial_volumes_mounted`. It waits briefly, reads the device, spends one second in a loop on that thread, reads again, and writes three files on the BeFS boot volume: `/boot/home/r5-cpu.txt`, `/boot/home/r5-hardware.txt` (`listdev`, kernel images, and syslog lines about PCI and the display), and `/boot/home/r5-syslog.txt` (the newest 1.2 MB of the syslog). It writes them again after 15 seconds, 45 seconds, and two minutes. It does not mount a FAT partition. `tools/r5-befs/r5_befs.py` reads those files from Windows. A hang before `initial_volumes_mounted` does not run this job.

QEMU, 2026-10-31 about 16:00 Europe/Amsterdam. TCG, `-cpu qemu64`, `-display none`, serial to a file. `/dev/kvm` was not readable from this shell. The kernel line was `R5 CPU: cpu 1 vendor amd family 0xf model 0x6b name QEMU Virtual CPU version 2.5+`. `tsc_hz` was 2297152544. The next lines were `hypervisor bit set, hardware MSRs not read` and `no msr write`. Publish status was 0. `bfs_shell` then showed both samples in `/boot/home/r5-cpu.txt`, plus `FAT: no FAT partition found under /dev/disk`. No panic. `jam -q @r5-anyboot` exited 0 at 16:03 Europe/Amsterdam and wrote `generated.x86_64/r5-os-anyboot.iso`. `fdisk` shows a 2G BeFS partition and a 2.8M EFI partition, type `ef`. That file was not booted.

Still open: boot the 5625U and record the idle and busy samples. Write one P-state only after that, with safemode leaving the registers alone. Intel HWP on hardware was not executed.

## Microcode

R5 loads CPU microcode at every boot, for each processor it supports (x86-64-v2):

| Vendor | Families | Files |
|---|---|---|
| AMD | 15h (Bulldozer to Excavator), 16h (Jaguar, Puma), 17h (Zen 1, Zen 2), 19h (Zen 3, Zen 4), 1Ah (Zen 5) | `amd-ucode/microcode_amd_fam15h.bin` … `microcode_amd_fam1ah.bin` |
| Intel | family 06 from model 0x1A (Nehalem) up; Atom from Silvermont (0x37) | `intel-ucode/<family>-<model>-<stepping>`, 97 files |

Not shipped: AMD `microcode_amd.bin` (10h to 14h) and Intel family 0F or family 06 below 0x1A, all below x86-64-v2, and the Atoms before Silvermont (0x1C, 0x26). Intel's `06-4f-01` is in Intel's folder with caveats and is not shipped.

Where: `distro/firmware/amd-ucode` and `distro/firmware/intel-ucode`, installed unmodified with their licenses in `system/non-packaged/data/firmware/` of the regular and the minimum image (`scripts/apply-amd-ucode.py`). The boot loader (`distro/boot/arch/x86/arch_cpu.cpp`, `ucode_load()`) reads the one file for the boot CPU before packagefs exists, into a 16-byte aligned buffer in the kernel args. The kernel (`arch_cpu.cpp`, `load_microcode()`) applies it on every CPU in `arch_cpu_init_percpu()`, before the second CPU detection. Under a hypervisor nothing is applied; QEMU and VirtualBox only show `ucode_load:` lines.

Log lines: `CPU n: updated from revision 0x… to 0x…`, `CPU n: already at revision 0x…` (the second thread of a core, or a BIOS at the file's level), `CPU n: no update found` (Intel adds the current revision, so a newer BIOS shows), `CPU n: update failed`. An Intel update counts as loaded only when IA32_BIOS_SIGN_ID reports the patch's own revision (SDM Vol. 3A, "Microcode Update Facilities").

Parser rules: the Intel walk stops on a total size below the header and data or not in whole dwords, reads the extended signature table only when all of it lies inside `total_size`, and moves a patch that is not 16-byte aligned to the aligned start of the buffer. The AMD path copies an unaligned patch to a 16 KiB aligned buffer (Zen 5 patches are 14368 bytes). `scripts/fuzz-microcode.sh [seconds]` checks that every shipped file is found for its own signature and fuzzes both parsers under AddressSanitizer, 60 s each by default.

Update: copy the newer files unmodified (AMD from a linux-firmware tag, Intel from a `microcode-YYYYMMDD` release, the same selection), record the tag or release (and the AMD hashes) in `docs/LICENSING.md` and `THIRD_PARTY_NOTICES.md`, run `scripts/fuzz-microcode.sh`, and build. A file that the check cannot find for its own signature fails the check.

## Kernel entry, MSI moves and NVMe completions

Small fixes from the December 2026 kernel audit (IDs V4, A8, A4, A5, I1, D1, I2). AMD64 only, except V4's check in `vm_init`, which every architecture runs.

- **Paging start (V4).** `X86PagingMethod64Bit::Init` returned `B_ERROR` after it had done its work, and `vm_init` threw the value away. It returns `B_OK` now, and `vm_init` (`distro/kernel/src/system/kernel/vm/vm.cpp`) panics with the step's name when `arch_vm_translation_map_init` or `arch_vm_init` fails. Every other paging method and architecture already returned `B_OK`.
- **The clock on every entry and exit (A8).** The kernel calls `system_time()` twice per system call and interrupt to account user and kernel time. In the kernel it no longer jumps through a function pointer: it reads the TSC with `lfence; rdtsc`, and `arch_cpu_init_post_vm` patches that to `rdtscp` when the CPU has it (`ALTCODEPATCH_TAG_RDTSCP`, the same mechanism as the SMAP patch, before interrupts are on). Both instructions are valid before the patch, so an early call is still right. User space keeps the pointer (`system_time.cpp`, `#ifndef _KERNEL_MODE`). The thread-time seqlock is unchanged.
- **swapgs (A4).** An interrupt from kernel mode takes the branch without `swapgs`; an `lfence` after that branch stops the CPU from running ahead with the user's GS base (CVE-2019-1125). The user branch already had one. The system-call entry has one after its `swapgs` too.
- **Return to user mode with a bad RIP (A5).** `sysretq` on Intel raises `#GP` in kernel mode, with the user stack already loaded, when RCX is not canonical. Before `sysretq` the kernel checks the RIP (48-bit canonical) and leaves through `iretq` when it is not. In R5 the fast path cannot see such a RIP today (user space ends 2 MiB below the boundary), so this is a guard. The real case was `iretq` itself: a signal handler or a debugger can set any RIP, and `iretq` to a non-canonical RIP also faults in kernel mode, after `swapgs`, which the kernel cannot handle. Every `iretq` to user mode (`interrupts.S`, `GUARD_USER_RETURN_IP()`) now replaces a non-canonical RIP with 0. Address 0 is never mapped, so the thread takes an ordinary page fault in user mode and gets `SIGSEGV`; the fault address it sees is 0, not the bad value. `r5_sysret_test` checks this.
- **MSI moves (I1, D1).** The scheduler moves busy interrupts between CPUs. For MSI and MSI-X, Haiku only changed a copy of the address in memory, so the device kept sending to the CPU it got at configure time. The kernel (`distro/kernel/src/system/kernel/arch/x86/msi.cpp`) now keeps an address per vector and, on a move, calls a hook that the PCI bus manager sets after configure (`msi_set_retarget_hook()`): for MSI-X it masks the table entry of that vector (`start + index`), writes the new address and unmasks it; an interrupt in between waits in the pending bits. For single-vector MSI it writes the address register (masked first when the device has per-vector masking). The vectors of one multi-message MSI share one address, so none of them moves alone: the move is refused and `arch_int_assign_to_cpu()` reports the CPU the vector really stays on. A move before configure is kept and written by configure. Before, a move of the second vector of an allocation read a pointer that was never set.
- **NVMe completions (I2, step 1).** The NVMe interrupt woke every waiting thread of the disk on one shared condition variable. Now each queue has its own, and the handler only wakes a queue whose completion queue has an entry nobody took (a lock-free look at the head and phase bit; polling takes the queue's mutex, which is not allowed in an interrupt). A thread that takes completions of other requests while it polls wakes the others on that queue. Still one MSI-X vector for all queues; a vector per queue is a later step.

## Memory types

AMD64 turns PAT on unless safemode disables it or the CPU is one of the Pentium parts whose PAT is left off. The boot line is `using PAT for memory type configuration`. A write-combined page then uses the PAT bit in the page table. Uncached is PCD and PWT. Write-back leaves those bits clear.

`vm_set_area_memory_type()` still records an MTRR for device memory. With PAT, a write-combined RAM range is left out of the MTRRs, because the page table carries that type. Other types keep the previous rule: an overlap with the boot RAM MTRR is refused unless the type is write-combined.

`vm_set_area_page_memory_type()` changes the page-table type and does not program an MTRR. It takes the address-space write lock. It follows Linux `set_pages_array_wc()` (`__change_page_attr_set_clr()` then `cpa_flush()` in `arch/x86/mm/pat/set_memory.c`): the area is unmapped first, the physical map changes, every CPU drops that TLB entry, and `clflush` runs after that shootdown. Only then is the area mapped again with the new type. A flush before the type change is not enough, because a prefetch through the old write-back entry can fill the line again. The flush uses the physical map, not the area's own address, so a user clone does not touch a user pointer under SMAP. The line size is CPUID leaf 1, EBX bits 15:8, times 8. Without PAT the call returns `B_NOT_SUPPORTED` and changes nothing. A missing page is skipped: `Query()` returns success and physical address 0 when the entry is not present. `vm_clone_area()` copies the memory type for a device area, and also for a fully locked or contiguous RAM area that is already write-combined. That RAM clone is mapped with the same type and takes its own direct-map count, so deleting one side does not restore write-back while the other remains. The clone notes the source pages and takes that count before it stores any entry of the new area, and maps only when that worked. If the source became write-combined after the clone first looked, the clone drops its locks, prepares, and locks again, so it never maps write-back over a write-combined physical map. Deleting such an area finds no MTRR range and prints nothing: `arch_vm_unset_memory_type()` reports a missing range only for a device area. A RAM area that a driver typed with `vm_set_area_memory_type()` still has its range removed. The graphics driver still sets the type on its own user clone.

On AMD64 a write-combined RAM page must not keep a write-back translation in the kernel physical map. Two memory types for one physical page are not allowed (Intel SDM vol. 3, memory-type aliasing; AMD APM vol. 2), and the failure can show up late. The physical map is built from 2 MiB pages (the EFI loader, `boot/platform/efi/arch/x86_64/arch_mmu.cpp`, and `KERNEL_PMAP_BASE`). `arch_vm_direct_map_apply()` does what Linux `set_pages_array_wc()` does, in one batch per call, in this order. (1) Every 2 MiB direct-map entry that holds one of the RAM pages (`vm_lookup_page`) is split into 512 4 KiB entries with the same frames and the same attributes; no memory type changes yet. (2) One global shootdown (`SMP_MSG_GLOBAL_INVALIDATE_PAGES`), so no CPU keeps the 2 MiB translation. (3) Each page's 4 KiB entry gets the new type (the PAT bit). (4) One more global shootdown; then the caller runs `clflush` and maps the area. (5) Only a release, or an add that failed, turns a table this code allocated back into a 2 MiB entry, and only after step 4; one more shootdown runs before that table is freed. A call that promotes nothing sends no third shootdown. So a CPU never holds a 2 MiB and a 4 KiB translation of one address with different types, the case the Linux `__split_large_page()` comment calls undefined (AMD and Intel TLB notes). There is no shootdown per page or per 2 MiB piece: a 64 MiB buffer is two shootdowns. Linux flushes inside each split; R5 batches the splits, then flushes once. From 26 Nov to 4 Dec 2026 (`6605980bd38`) this path stored the write-combined entry before the only shootdown, which was #4646. A count per physical page keeps the direct map write-combined while both the kernel area and the user clone are. Releasing unmaps the write-combined entries first (`delete_area()`, and `unmap_pages()` for a shrink, a cut, or `vm_unmap_address_range`; `vm_delete_areas()` calls `delete_area()`). Every CPU then executes `sfence`. Only then does the physical map return to write-back. That release runs only for a RAM or file area whose type is not write-back. A framebuffer or MMIO area is device memory and is not in the physical map, so it is not drained. `unmap_page()` and `unmap_pages()` always call the translation map afterwards. On AMD64 that second call finds the write-combined RAM entries already gone. On ARM64, RISC-V and 32-bit x86 the release is the empty stub in `vm.cpp`, and the translation map (`UnmapPage` / `UnmapPages` on that architecture) unmaps every area, including one that is not write-back. A failed clone sets the type back before `delete_area()`, and the apply path has already dropped the counts it added. The hash still reserves a slot per in-flight page, grows without holding its lock across `malloc`, and reuses a freed slot. A pool of pages that stay write-combined, as Linux TTM does (`drivers/gpu/drm/ttm/ttm_pool.c`), was not used: filling the pool is the same page-table change, and a page must not return to the general allocator while its direct map is still write-combined.

The split reserves one page-table page per 2 MiB region the buffer's pages actually fall in, before the address-space lock. A 64 MiB run is 32 regions, not 64 MiB of reserved pages. If that allocation fails, the call returns an error and the area is mapped again with its old type. The graphics driver then clears `R5_GPU_BO_WC` and keeps the cached snooped path. A page that is not RAM (`vm_lookup_page` is NULL, a BAR) is left unchanged. A 1 GiB direct-map page is refused and logged once. It is not walked as a page directory. The hooks are empty on the other architectures, which still report the page type as unsupported. ARM64 and RISC-V are not this path. 32-bit x86 is not this path either.

`gfx9_wc_gtt` uses `r5_gpu_switch_named`. On a release-supported GPU it is on unless the setting says `false`. Every other GPU stays off unless the setting says `true`. `gpu false` turns it off with the other switches. The GPU page-table entry stays `MTYPE_NC` and snooped. The check does not run on every boot. `gfx9_wc_gtt` and `gpu_debug` are graphics-driver settings, read after `arch_vm_init_post_modules()`, and the check would split physical-map pages on every AMD64 machine, including VirtualBox, QEMU, and the X1. The kernel setting `r5_wc_direct_map_test true` runs the 32-area check at boot. `/system/bin/r5_wc_gtt` runs it for 48 areas, and that is what the stick boots run. The line is `R5 VM: wc direct map ok`. Since 4 Dec 2026 the check also switches one 64 MiB area, and one reader thread per other CPU keeps loading every page under test through the physical map while the types change; a wrong value fails the check. During the check every apply and release logs `R5 VM: wc direct map ... pages, N shootdowns`, and more than 3 shootdowns in one call fails it. The line before `ok` gives the readers, their passes, the wrong reads and the most shootdowns in one call. The 5625U has not run this change. VirtualBox reached the desktop after a reboot on 10 Nov 2026, before it.

## Release and debug kernel profiles

`distro/kernel/build/config_headers/kernel_debug_config.h` sets the default `KDEBUG_LEVEL` to `0` (`#ifndef KDEBUG_LEVEL` / `#define KDEBUG_LEVEL 0`). The release image built by `scripts/build-locked.sh` (`@r5-raw`) compiles the kernel and kernel add-ons with `KDEBUG_LEVEL 0`, disabling paranoid kernel heap fills (`PARANOID_KERNEL_MALLOC`, `PARANOID_KERNEL_FREE`), spinlock caller tracking (`DEBUG_SPINLOCKS`), block-cache dirty checks (`BLOCK_CACHE_DEBUG_CHANGED`), and debug mutex wrappers (`KDEBUG`), so uncontended `mutex_lock()` / `mutex_unlock()` use the inline fast path in `headers/private/kernel/lock.h`.

For QEMU and test runs that need kernel assertions and lock/heap debugging, the `@r5-debug` profile in `distro/UserBuildConfig` (`scripts/build-locked.sh --debug`, or `R5_KERNEL_DEBUG=1 scripts/build-locked.sh`) builds `r5-os.image` with `KDEBUG_LEVEL 2`.

## `/dev/misc/r5_pstate` kernel info (`R5_PSTATE_GET_KERNEL_INFO`)

`distro/kernel/x86/r5_pstate.cpp` keeps its existing `read()` text report unchanged and adds one read-only `ioctl` request (`R5_PSTATE_GET_KERNEL_INFO` in `headers/private/system/r5_pstate_info.h`, `struct r5_pstate_kernel_info`). It reads kernel variables, `CR4`, and `XCR0` without writing any MSR, checks `IS_USER_ADDRESS(data)`, and copies out via `user_memcpy()`.

It reports whether the kernel is `release` (`KDEBUG_LEVEL == 0`) or `debug`, and whether SMEP, SMAP, NX, PAT, x2APIC, INVPCID, CLFLUSHOPT, PCID, 2 MB pages (`amd64_large_pages`), CPPC, HWP, TSC-deadline vs APIC timer, and a `cpuidle` module (for MWAIT idle) are active, together with the active XSAVE variant (`FXSAVE`, `XSAVE`, or `XSAVEC`) and `XCR0`. `CPUInfo` (`distro/apps/cpuinfo`) reads this request for the "Enabled features" kernel line and falls back to `"Not reported"` when the request or device is absent.



## Time in user space

Checked 27 Nov 2026 (performance phase 3, item 1). On x86_64 the clocks in libroot already need no system call, as in Haiku:

- `system_time()` and `system_time_nsecs()` (`src/system/libroot/os/arch/x86_64/system_time.cpp`) read the TSC with `RDTSCP`, or `LFENCE; RDTSC` without RDTSCP, times the conversion factor. The kernel computes that factor once at boot (`x86_init_tsc`: CPUID leaf 0x15, the AMD/Intel MSRs, the hypervisor leaf, else the PIT) and publishes it in the commpage (`COMMPAGE_ENTRY_REAL_TIME_DATA`, `arch_rtc_init`); libroot reads it once at start (`__arch_init_time`). The factor never changes after boot, so no lock is needed for it.
- `real_time_clock()`, `real_time_clock_usecs()`, `gettimeofday()`, `time()` and `clock_gettime(CLOCK_REALTIME)` add `system_time_offset` from the commpage. That is one aligned 64-bit word. `set_real_time_clock()`, the time zone (`_user_set_timezone`) and the GMT switch replace it with `atomic_set64`, so a reader sees the old or the new value, never half of each; a seqlock would protect nothing more. There is no NTP slewing (`adjtime`) and no suspend to RAM in R5, so nothing else moves the clocks.
- The kernel's own `system_time()` is the same TSC with the same factor, read without the function pointer (section "Kernel entry, MSI moves and NVMe completions"), so a system-call fallback for a machine without an invariant, synchronised TSC would read that same TSC: there is none, and the order across CPUs is fixed at its source instead (next paragraph).
- ARM64 reads `CNTVCT_EL0` and RISC-V `rdtime` in user space as well (`os/arch/arm64/system_time.c`, `os/arch/riscv64/system_time.cpp`); neither makes a system call. Not tested on those architectures in this round.

What R5 changes (x86_64 only):

- **TSC order across CPUs** (`distro/kernel/src/system/kernel/arch/x86/arch_cpu.cpp`). Haiku wrote 0 into every CPU's TSC after a rendezvous at boot. Each CPU's TSC then starts when its own write lands, and in QEMU/KVM that left one CPU 145 to 864 ns behind the others: a thread that moved to it could read an earlier time than another thread had read before (`time_test load`: 361 to 759 million of about 1 billion reads stepped back; `time_test skew` showed the same pattern for the kernel's own clock through the system call). Now every CPU first runs a warp check, the method of Linux's `check_tsc_warp`: under a lock each CPU reads its TSC and compares it with the last read of any CPU, 2000 times per CPU. When no step back is seen, the TSCs the firmware (or the hypervisor) left stay as they are, and `system_time()` counts from the TSC that CPU 0 read at that moment (`gX86TscBase`, published as `system_time_tsc_base` in the commpage; `system_time.cpp` subtracts it in the kernel and in libroot), so it still starts at kernel start. The check only sees an offset larger than the time the lock takes to move from one CPU to another (roughly 100 ns, a few hundred cycles); a smaller offset between two TSCs is not seen and stays, as with Linux. The `time_test skew` matrix then shows it per CPU pair. When a step back is seen, the old reset to 0 runs, base 0. The keep path is x86_64 only: 32-bit x86 has no base in its `system_time()` and still resets on SMP. The TSC read in the check is `mfence; lfence; rdtsc`, because it runs before `init_percpu` makes LFENCE serialising on AMD (DE_CFG). One CPU: base only, no write (before, a single CPU counted from power-on). The kernel log says which: `R5 kernel: tsc warp <n> cycles at boot, kept the firmware TSCs` or `... reset the TSCs to 0`. A TSC that drifts later (one that stops in deep C-states, without invariant TSC) is not fixed by either; R5 has no other clock source.
- **Nanoseconds** (`distro/kernel/src/system/libroot/posix/time/clock_support.cpp`): `clock_gettime(CLOCK_MONOTONIC)` and `clock_gettime(CLOCK_REALTIME)` return nanoseconds from `system_time_nsecs()` instead of microseconds from `system_time()`, and `clock_getres()` reports 1 ns for those two clocks. Truncated to microseconds the value is exactly the `system_time()` of the same TSC reading (both are `floor(tsc × factor / 2^32)`, in different units), so the kernel's timeouts and the older clock agree. The CPU-time clocks still use `_kern_get_clock`.

Test: `distro/tests/libroot/time_test.cpp` (`bench`, `load <seconds>`, `rtc`), built by `scripts/build-stability-tests.sh` and run in QEMU by `scripts/qemu-stability-tests.py` with `STAB_GUEST=scripts/perf3-guest.sh` and `STAB_ROOT=scripts/perf3-root.sh` (the real-time step needs root).

Results, 27 Nov 2026, QEMU/KVM, `-cpu host -smp 4`, private image copy (run 3, with every change above):

| Test | Result |
|---|---|
| cycles per call (best of 5 × 2,000,000) | `system_time` 43.9, `clock_gettime(MONOTONIC)` 54.8 (ns; the old µs code 50.2), `CLOCK_REALTIME` 56.6, `gettimeofday` 55.5, `time` 49.6; the same clocks through a system call: `_kern_system_time` 199.7, `_kern_get_clock(MONOTONIC)` 238.7, so 4.4× |
| `time_test load 20`, 8 threads on 4 CPUs | 773,825,943 reads, 0 back within a thread, **0 back across CPUs** (before the TSC change: 361,580,712 and 759,389,840 in two boots, worst 212 and 864 ns), 7 migrations seen |
| agreement, 14,630,000 checks during that load | the kernel's monotonic and real-time clock always between two user reads around the system call; `gettimeofday()` and `time()` always within `CLOCK_REALTIME` |
| `time_test skew 5` | 0 steps back for `system_time()`, `_kern_system_time()` and `CLOCK_MONOTONIC`, on every CPU pair (before: CPU 1 behind by 114 to 202 ns, the same for the system call) |
| `time_test rtc` as root, one hour forward and back | `CLOCK_REALTIME` +3,600,000 ms, monotonic +598 µs (the calls themselves), `gettimeofday()`, `time()` and the kernel's clock follow, back again |
| kernel log | `tsc warp 0 cycles at boot, kept the firmware TSCs`; `start splash 36269 ms` (before: 38181 ms), so `system_time()` still counts from kernel start |

Not tested: the 5625U and the X1 (the warp check on real firmware; the result is in the kernel log of the next stick), a machine whose TSCs are out of sync (the old reset path; unchanged code), ARM64 and RISC-V.

## Out of memory

Added 6 Dec 2026, after a QEMU run of `app_quit_stress` filled the guest's memory and the kernel stopped with `vm_soft_fault: failed to allocate mapping object`. R5 differs from Haiku here on purpose.

**Why Haiku panics.** Haiku added that panic in `f554fbe3e6e` (19 Feb 2025). A page fault maps a page with a mapping object from the slab, allocated without waiting. When that fails, the fault reserves one object with waiting; if even that fails, Haiku treats it as an accounting error: the memory should have been reserved earlier, so the kernel stops. Haiku `master` still does this.

**The accounting gap.** The mapping objects (`vm_page_mapping`, 48 bytes, one per mapped page) come from the slab at system priority, also for user memory. User allocations stop 2 MB (`VM_MEMORY_RESERVE_USER`) above the end; the system reserve below that is 512 KB (`VM_MEMORY_RESERVE_SYSTEM`). Mapping 1 GB of user memory takes about 12 MB of mapping objects, which nobody reserved. So a team that commits all user memory and touches it drives the system reserve to zero, and the next fault in any team (in the QEMU run a Lavapipe thread of app_server) panics. That is a real gap, not an impossible state.

**What R5 does** (`distro/kernel/src/system/kernel/vm/vm.cpp`, `vm/vm_page.cpp`, `system_info.cpp`, `headers/private/kernel/r5_oom.h`, `vm/VMAddressSpace.h`):

- **The reserve.** User allocations also leave room for one mapping object per physical page (`sR5MappingReserve`, set in `vm_init()`; boot line `vm_init: … KB kept from user memory for page mappings`). About 1.2 % of memory. A page mapped into several areas needs one object per area; that rest is covered by the wait below.
- **Wait and try again.** When the mapping object or the memory for a page still cannot be had, the fault returns `B_NO_MEMORY` instead of panicking. `vm_page_fault()` then waits, with no locks held, at most 10 s in total: it calls the low resource manager (the handlers free caches), asks the out-of-memory killer to act, and tries the fault again. This holds for user and kernel faults. A kernel fault without a fault handler panics only after those 10 s, because that code cannot go on without the page. A caller that wires pages (`lock_memory`) calls `vm_soft_fault()` directly and waits there instead, with its own single 10 s deadline; it never reaches the wait in `vm_page_fault()`, so no fault waits twice.
- **Reservations wait too.** A program's reservation of memory that may wait (an area created or grown, so `malloc()`, and `fork()`) waits in Haiku about 1 s for the low resource manager and then fails with `B_NO_MEMORY`. In R5 a reservation at user priority then asks the out-of-memory killer and waits like a fault, at most 10 s more (`vm_try_reserve_internal()`); a thread that is being killed stops waiting. Without this, a program asking for memory while another fills it got the error before the killer acted: in a QEMU run app_server's Lavapipe aborted on a failed `malloc()`, and a shell quit on a failed `fork()`. A reservation larger than all the killer could ever free (free memory plus the committed memory of every team it may close, the asking team itself not counted) fails at once, without waiting and without closing anything, with one syslog line `R5 out of memory: <n> KB asked for, more than could ever be freed …: refused at once`; so a program that asks for a huge amount never gets another team closed. Protected teams wait like any program, and are never closed. Each reservation that waited logs one line: `R5 out of memory: a reservation of <n> KB waited <ms> ms (team list <ms> ms): granted` (or the error); the team list is the walk over the teams that may be closed. Reservations that may not wait (timeout 0, such as the commit of one page in a fault) still fail at once; the fault wait covers those. Such a reservation can hold the cache lock or the address-space lock of the waiting program while it waits; another thread that needs that lock waits as well, at most those 10 s.
- **A closed team can exit.** A fault in a team's address space that can give up (a user fault, a caught user copy with a fault handler, a caller that wires pages) reserves its pages with `r5_vm_page_reserve_pages_killable()`: the wait for free pages ends when the thread is being killed, nothing stays reserved, and the fault returns `B_INTERRUPTED`. A user thread then returns to user space, where the kill takes it; it gets no SIGSEGV, so the kill is not reported as a crash. A caught user copy fails, so the system call returns an error and the thread dies on its way out. The wiring callers already clean up on any error. Every other caller of `vm_page_reserve_pages()` keeps the uninterruptible wait: they hold locks or cannot undo their work, and none of them sees a failed reservation.
- **The out-of-memory killer** (kernel thread `r5 out-of-memory killer`). It acts when a fault or a reservation has waited 1 s for memory, or when reservable memory (the commit, `B_KERNEL_RESOURCE_MEMORY`) stayed critical for 3 s. Few free pages alone do not count: during a large file copy the page daemon frees pages from the cache, so that state passes by itself. It closes the team with the most committed anonymous memory. For each area it walks the cache chain; each RAM cache counts with its commitment divided by its users (areas and consumer caches), so memory shared after `fork()` is split between parent and child. Caches are only try-locked, and a team's address-space lock is taken with a 100 ms timeout; when that lock is busy (its owner may itself wait for memory), the team's mapped size counts instead. The killer never blocks. After a close it waits until that team and its address space are gone (a team leaves the team table before its areas are deleted, so the team alone is not enough), at most 10 s. Requests made before the memory came back are then dropped; a fault that still waits asks again, and that request must age 1 s before another team is closed. One syslog line per close (reason "a program waits for memory" or "memory stays critical"): `R5 out of memory: <reason>; closed team <id> "<name>" with <n> KB committed anonymous memory`.
- **Who holds the memory.** The walk that picks the team to close measures protected teams too. The first time the killer acts in an episode (an episode ends after 10 s without a request and without critical memory) it writes the three largest teams, protected ones included: `R5 out of memory: <reason>; largest teams: "<name>" (team <id>) <n> MB[ protected], …; <n> MB in teams that may be closed, <n> MB in all teams, <n> MB committed that cannot go to swap (kernel, locked)`. The last number is what is committed from the memory that cannot go to swap: the kernel's heap and slabs, and locked areas. Teams' ordinary memory is committed from the memory-or-swap pool and does not show in it.
- **When closing cannot help.** Added 7 Dec 2026, after a QEMU run in which the killer closed 86 teams of at most 34 MB while about 3.2 GB stayed in use. The killer decides on evidence, never on size alone: a large protected team that does not grow (app_server) is no reason to fail other programs. About 1 s after a closed team's address space is gone, it measures what the close gave back: the change of the memory pool plus everything reserved from it since, by anyone (`vm_try_reserve_internal()` counts every reservation it grants), so memory other programs take at once still counts. From that it subtracts what the largest protected team grew by. Log: `R5 out of memory: closing "<name>" gave back <n> MB[; protected team <id> "<name>" grew by <n> MB[, so it helped no one else]]`. A close that leaves less than 1 % of RAM for anyone else did not help. The killer stops closing teams in an episode in three cases:
  1. **A protected team took what the close gave back.** That team becomes "the holder". In this and later episodes, while it is still the largest team, nothing is closed. Log, once per episode: `R5 out of memory: memory is held by protected team <id> "<name>" (<n> MB; <n> MB in all teams that may be closed); no team is closed, …`.
  2. **A close did not help while a protected team is the largest.**
  3. **Three closes in a row did not help.** This holds for any holder, also memory the walk does not see (the kernel's own); a team that does not exit within 10 s counts as such a close.

  Log, once: `R5 out of memory: closing teams does not give memory back (…); no more teams are closed until memory is no longer short, …`. Until 7 Dec 2026 (same day) a first rule held the memory whenever the largest protected team held more than all closable teams together, and the measure counted only programs that had waited. In the protected-hog run that read app_server's 837 MB as holding the memory and a close as giving back 0 MB (other small teams had taken it at once), so every small team that touched a new page got SIGSEGV; that rule is gone.

  The memory then counts as held: the finding is valid for 2 s and is renewed while programs still wait. The episode ends after 10 s without a request and without critical memory.
- **What a waiting program gets while memory is held**, per caller:
  - **A reservation** (an area created or grown, so `malloc()`, `mmap()` and `fork()`; `vm_try_reserve_internal()`) fails with `B_NO_MEMORY` at once. The program gets `ENOMEM` or `NULL`, as in Haiku. The "refused at once" check counts no closable teams then. This is the case for nearly all memory: Haiku commits an area's memory when the area is made.
  - **A page fault on memory the program did not reserve** (a thread stack, or `mmap()` with `MAP_NORESERVE`, `B_OVERCOMMITTING_AREA`; `VMAnonymousCache::Fault()` commits one page at a time) gets `B_NO_MEMORY` and the thread gets SIGSEGV, as in Haiku after its short wait. A fault has no error to return; the program chose not to reserve the memory, and the only alternative is closing another team, which cannot free it. A program can catch the SIGSEGV (`oom_hog` does, and leaves with status 3).
  - **A page fault short of a page-mapping object** (`vm_soft_fault()`; the objects come from the reserve kept out of user memory, so this is the system's accounting, not the program's) keeps waiting its 10 s and does not fail early. A caller that wires pages (`lock_memory()`) also keeps its wait.
  - **The wait for free pages** (`r5_vm_page_reserve_pages_killable()`) is unchanged: pages of committed memory come back through the page daemon.
  - **Kernel waits** (not killable) keep their 10 s.
  - **A protected team** does not fail early: it keeps its bounded 10 s wait. In the speed2 run of 7 Dec 2026 the registrar, given the early error, crashed on its failed allocation and took the session with it; programs that quit may still give memory back within the wait.

  **Test setting** (off by default, for `oom-measure.py --protected-hog`): `r5_oom_test_protect <name>` in the kernel settings file protects teams of that name for any uid. The killer logs it at start (`test setting: teams named "<name>" are protected`).
- **Protected teams.** Never closed: the kernel team, and `app_server`, `registrar`, `launch_daemon`, `Login`, `input_server` and `debug_server` when they run as root (real and effective uid 0). The system launch_daemon starts all of them as root; a person's program cannot get uid 0, so naming a program `app_server` does not protect it. The path of the main image is not used: the image list is filled from user space (`_kern_register_image()`), and its lock is held across allocations (`copy_images()`), so the killer could block on it. Tracker and Deskbar may be closed; launch_daemon starts them again.
- **Locks of the waiting fault.** A kernel fault with a fault handler (a user copy in a system call) may wait while the system call holds locks. The killer's path takes none that such a caller can hold: the team list and `kill_team()` (`kill_thread()` → `send_signal_to_thread()`) use spinlocks only; the address-space lock is taken with a timeout, the cache locks with `TryLock()`; the killer's own record lock is held by no fault. It needs no team lock, no vnode lock and no address-space write lock.
- **Telling the person.** The kernel only records the closed team (the last 8). `system_info.cpp` adds `r5:out_of_memory`, `r5:name` and `r5:memory` to the `B_TEAM_DELETED` message of that team (`B_WATCH_SYSTEM_TEAM_DELETION`, the path the registrar and the launch_daemon already watch). The registrar adds the application's file (`be:ref`) and passes the message to the notification server on a thread of its own. The notification server shows "*Name* was closed because the computer ran out of memory." with `B_TRANSLATE`, the localized application name and its icon. It is started on demand, so it does not have to be running already. Its catalog folder `distro/catalogs/servers/notification` is made from the build (`catalogs.py export --add`), with Haiku's Dutch, German and French texts taken over.

**Test.** `scripts/oom-measure.py` boots a private image copy in QEMU and runs `oom_hog` (`distro/tests/kernel/oom_hog.cpp`, planted with `scripts/oom-guest.sh`) until memory runs out. Options: `--hogs N` (N hogs at once), `--swap off`, `--language nl` (sets the language; the texts come from the catalog the build makes), `--huge <MB>` (one request for more than could ever be freed; expected: refused within 2 s, no team closed), `--protected-hog N:MB` (N small teams `oom_small` that keep N MB each, then one `oom_hog` protected by the test setting; expected: at most 3 small teams closed, the killer stops, the hog gets the error and leaves with status 3, the other small teams stay). It fails on any crash (a program that entered the debugger). It passes when exactly the hogs were closed, there was no panic, and app_server and the registrar kept their team; it saves a screenshot every second after the notice (`generated/oom/<label>/notify-*.png`). The registrar and the notification server each log one line (`R5 out of memory notice: …`) with the result of their step.

**Limits.** With swap on (the default: automatic), the killer acts only once RAM and swap are both full, so the desktop can be slow for minutes first while pages go to swap (QEMU run 8, two programs filling memory: about 3 minutes); issue #4948. A thread of a closed team that waits for pages in another kernel path (an area created fully locked, a file read through the file cache) still waits until the page daemon has freed pages, as in Haiku.

## Writes that fail

Added 23 Dec 2026 (#5808). A program's `write()` fills the file cache; the page writer or `fsync()` brings the pages to the disk later. What happens when the disk refuses:

- **The page is kept.** It stays modified and in its queue, because it is the only copy. `vm_page::write_failed` marks it, and its `ModifiedPageQueue` counts the marked pages. The mark goes away when the page is written, or when its file is cut or deleted.
- **One bad block does not fail its neighbours.** The write of up to 256 pages fails as a whole. `finish_transfer()` then writes each of those pages alone, until 16 in a row fail. A run of the page writer stops that for all its groups when nothing could be written for 30 s, so a disk that fails each write after 30 s holds a run for about 90 s. A marked page is always written alone. A write that fails because there is no memory (`B_NO_MEMORY`) marks nothing.
- **The page writer pauses** (`vm/PageWriteRetry.h`). It tries the marked pages again in rounds. The first round begins at once; after it comes a pause of 0.5 s, and the pauses get longer up to 5 s. A round ends early when 128 tries in a row fail, and a run of 256 pages has only 4 marked ones, or 32 after one of them was written. A page that is written makes the next pause 0.5 s again. The search through the queue ends after the unmarked pages when it is not the time for the marked ones. One line in 10 seconds is logged for all of them: `page writer: <n> writes failed (<error>), <n> pages wait to be tried again`.
- **`write()` does not wait for them.** Marked pages do not count for the quota of modified pages. A run in which a write failed does not count for the average time of a write, also when its pages were written after all: the time a disk takes to fail is not its speed. And a program never waits when the queue has no page that can be written.
- **When more than 128 MB of one disk is marked** (or 1/32 of the memory, if that is less), `write()` to that disk returns an I/O error. This is a gate for new writes and not a cap: pages that were modified already can still fail, and changes through `mmap()` do not pass the quota at all, so there can be more. File systems without a disk of their own, such as network file systems, share one queue and so one limit.
- **The error is reported.** `fsync()`, `msync(MS_SYNC)` and an unmount return it, every time, as long as the page cannot be written. They also wait for pages the page writer is writing at that time, and for modified pages that a program is reading (`vm_page_write_back_range()`), and then look at the page again. That wait is in the VFS and not in `file_cache_sync()`, because file systems call the latter with their own locks held, which the write may need. `fsync()` calls the hook of the file system after that: exFAT flushes the write cache of the drive in it, and that must come after the last page. The hook is also called when a page could not be written, so on a disk that takes long to fail `fsync()` can take twice as long as one write-back. `fsync()` and `msync()` return the error of the disk.
- **A write-back gives up** (`vm/PageWriteFailures.h`), so that `fsync()`, `sync()` and a shutdown end. It leaves a file after 16 failures in a row. `sync()` and an unmount leave the whole disk when nothing could be written for 30 s. The marked pages of a file come last, so that a known bad part does not stop the others. What was not tried stays modified.
- **An unmount** that is not forced is refused. A forced unmount goes on, and the data is lost; the log says so. It does not try the pages again that its own sync could not write (`VMCache::GiveUpWriting()`).
- **Low memory** does not free a file with pages that are modified or being written, and does not try the marked ones.
- **exFAT** makes a file shorter without writing the part that goes away, so a file with a bad page can be cut or emptied. A page that cannot be written stops only its own file: `sync()` goes on with the other open files and returns the first error, and the volume stays writable. It becomes read-only when the disk is gone, or when the FAT, the bitmap or a folder cannot be written; from then on `close()`, `fsync()` and `sync()` return an error as long as there are changes that are not on the disk. `sync()` leaves the other open files when nothing could be written for 30 s, for all of them together; that comes after the 30 s of the VFS pass over the pages.

**For a file system** (`file_cache.h`, `vm/VMCache.h`, 24 Dec 2026):

- **After it made a file shorter**, it calls `file_cache_wait_for_removed_pages()`, before the file can grow again. `file_cache_set_size()` takes a page out of the cache while the page writer still has it, and nobody waits for that write: it can come after a new `write()` at the same place. A file system without an `io()` hook writes the pages of a run one after the other, so the last one can be seconds behind. With an `io()` hook the gap is smaller, but it is there: the page writer marks all pages of a run (up to 256, of several files) as busy, and then calls `io()` for one part after the other, or for each page alone after an error. exFAT, ext2, NTFS, FAT and BFS call it; nfs4 does not (see below).
- **Before it writes metadata that says that data is there**, it calls `VMCache::WriteBack()`, or `vm_page_write_back_range()` for a part of the file, as exFAT does. `file_cache_sync()` skips pages that are busy, and returns `B_OK`.
- **`VM_PAGE_WRITTEN_IN_PART`** from `write_pages()` means: a part of the work before this page is done, call again. The page stays modified and is not marked as failed, the page writer goes on with other pages in between, and the write speed it measures does not change. `fsync()` and `msync()` go on until the end or a signal (`B_INTERRUPTED`), `sync()` and an unmount spend 30 s on such pages (`B_TIMED_OUT`). That also holds for who waits while the page writer has the page: `PAGE_EVENT_WRITTEN_IN_PART` tells it from a page that is finished, so a signal or the limit never ends the wait for an ordinary page. The page writer leaves such a page alone for 1 ms, so that a thread that waits gets it, and then goes on at once, for one round (`PageWriterSleep`).
- Both waits only with locks that `write_pages()`, `read_pages()` and `io()` do not need. In exFAT that is `WriteLock()`; the hooks take `ReadLock()`, `MetaLock()` and `AllocLock()`.
- **What keeps the file from growing during the wait**, and why that cannot deadlock:

  | File system | Held during the wait | What the page hooks need |
  |---|---|---|
  | ext2 | `Inode::SizeLock()` of the file, taken before the transaction, which is done | the lock of the inode, for reading |
  | BFS, `ftruncate()` and `open()` with `O_TRUNC` | `fGapLock` of the file, after the transaction is done | `fLock` of the inode, for reading |
  | BFS, a write to a file that is taken back | `fGapLock` of the file, after the transaction is done | the same |
  | BFS, attributes | nothing: the next write to the attribute waits before it starts, and looks again with its transaction started (`Inode::StartAttributeWrite()`) | the same |
  | NTFS | `vnode::size_lock` of the file, taken before `volume::lock` | `volume::lock` |
  | FAT | `vnode::v_size_lock` of the file, taken before the lock of the node | the lock of the node and the FAT lock |

  In ext2 and BFS nobody waits for the transaction while holding the lock of an inode with pages: `Inode::WriteAt()` of BFS only tries to get the journal then. In NTFS a write takes the size lock too, and lets it go before it copies the data. In ext2 a write keeps it until its transaction is done. In FAT a write or a `truncate()` that makes the file larger keeps it until the data and the zeros are there or the size is taken back, so nobody else can change that part of the file meanwhile.

  FAT takes a size back with `undo_growth()`. It sets `v_resizing`, as every change of the size that is not a whole number of clusters has to: `detrunc()` otherwise reads and writes the end of the last cluster through the file cache, with the node and the FAT lock held. `detrunc()` and `deextend()` can return an error with the new size in place, so the file cache always gets the size from the node (`update_cache_size()`).

  **A run has pages of several files.** So nobody may wait with a lock held that the pages of *any* file of the volume need, not only the file that was cut. That is why a BFS attribute is not waited for in its transaction: the first attribute of a file makes the attribute folder, and that locks the file itself until the transaction ends.

  **Copying data waits for the page writer too**, in `file_cache_write()`, when too much modified data waits for the disk. That wait has no time limit. So the same rule holds: no lock that the pages of any file need. A BFS transaction that writes data after it made something (a first attribute, an attribute file, a long symbolic link, a rename that moves an attribute) has locked inodes with pages. `Transaction::ReleaseForPageWriter()` unlocks those while the data is copied, and `RegainFromPageWriter()` locks them again. The journal and the folders stay locked, so nobody can change or find what was made (#5929).

  **`file_cache_set_size()` can wait as well**, for a page that a program is reading or writing. When the memory of that program is a mapped file, the page of that file is read first. NTFS therefore changes the size of the cache after `volume::lock` is free, as FAT does with the lock of the node.

  **`create()` with `O_TRUNC` for a file that is there** cannot happen in R5: the VFS always passes `O_EXCL` to the hook, and opens the file itself. That code of ext2, FAT and BFS only runs in fs_shell. ext2 and BFS wait inside the transaction there, with the folder locked, which has no pages, and the lock of the file let go. `O_TRUNC` for an attribute does happen.
- **The page writer keeps a vnode reference for each page of a run**, until the whole run is done, also when the file was cut meanwhile. So when BFS makes an inode and the transaction is aborted, the vnode can stay, although its block is free. The number of a BFS vnode is its block, and `new_vnode()` panics when the number is in use (#5970). `Inode::TransactionDone()` therefore puts such an inode in a list of the volume, `InodeAllocator::New()` does not take a block in that list, and the inode leaves it when the last reference goes. Its map is emptied before the journal is unlocked, so no page of it can be written to a block that is free now. `bfs_remove_vnode()` starts no transaction for it: `new_vnode()` waits for a vnode that is being removed, with the journal locked.
- **Somebody else can have such an inode open.** `bfs_create()` puts the name in the entry cache before its transaction ends. An inode that was undone therefore never gets blocks again: `WriteAt()`, `SetFileSize()`, `TrimPreallocation()` and `bfs_write_stat()` return `B_ENTRY_NOT_FOUND`, and closing it starts no transaction. `IsAborted()` only gives a lasting answer with `fLock` held, and not while the creator lets go of that lock for the page writer. Nobody else can get blocks then, because the creator keeps the journal. A new function that changes the data stream, or writes the inode or its indices, has to ask it too. If a later transaction with such an inode fails, `TransactionDone()` empties the inode again.
- **`sync()` of a file system writes no file pages**, and `fsync()` writes them before it takes a lock that writing a page needs. `fs_sync()` of the VFS writes the pages of all files first and calls the file system then, so data comes before metadata. FAT did both the wrong way until 24 Dec 2026: `dosfs_sync()` wrote all files again with the FAT lock held, while `open()` with `O_TRUNC` had the lock of a file and waited for the FAT lock. A lock that a thread has for reading is no exception: once another thread waits to write to it, nobody gets it for reading any more, not even for a page of the thread that has it. The order in FAT is `v_size_lock`, the lock of the node, the FAT lock.
- **nfs4** has the gap and does not wait. Its page writes need `VnodeToInode` for reading, and the thread that cuts the file holds that lock for reading as well. When a third thread waits to write to it (`Unlink()`, `Replace()`), the page writer has to wait behind that one, so waiting here could deadlock. A page write behind the new end is refused (`WorkQueue::JobIO()`); before 24 Dec 2026 its length wrapped around.
- **exFAT** fills the part between the valid length and new data with zeros. `write()` does that itself, in parts, and a signal or deleting the file ends it. The page writer does it only for data written through `mmap()`, 1 MiB for each page write. `close()` waits for a few such parts at most and then returns `B_OK`; it commits the file up to the valid length whose data is on the disk, and no more.

- **The log of ext2.** A small transaction stays open in memory, and the next one joins it, until it is large enough or nothing happened for 2 seconds. So whoever needs the changes on the disk has to write it: `Journal::FlushLogAndBlocks()`, called by `sync()`, the unmount and `fsync()`. It writes the open transaction to the log, writes all blocks to their places, waits for blocks that somebody else is writing, and marks the log clean when no entry is left. Then the log is stopped, and the next transaction starts it again. "Stopped" says nothing about what waits in memory; until 24 Dec 2026 `sync()` and the unmount took it that way and lost changes (#5943). `fsync()` with `dataOnly` can be `fdatasync()` or `free_vnode()`, which calls it for every node it throws out. ext2 tells them apart by whether anybody has the file open (`Inode::IsOpen()`). For `free_vnode()` it does not write the log. For `fdatasync()` it does when the size has changed since the last sync (`Inode::SizeChanges()`), and otherwise only flushes the cache of the drive. A volume without a journal uses the same path, without a log.
- **Where ext2 flushes the cache of the drive** (`Volume::FlushDriveCache()`): before the commit block, because `e2fsck` and Linux replay what is before it; after the commit block and the superblock of the log, before the blocks can go to their place; between the blocks and moving the start of the log, or marking it clean; and at the end of `sync()` and `fsync()`. The result is ignored, as in BFS: not every drive knows the request.
- **When a transaction of ext2 is aborted**, the block cache gives the blocks their old contents. What the driver has in memory goes back too: `Journal::Unlock()` calls `Volume::TransactionDone()`, which loads the superblock and the group descriptors again, and the block groups and the inodes do it as listeners. So `Inode::Resize()` does not undo anything after an error. The file cache and the map are not part of the transaction: whoever called `Resize()` takes them back with `Inode::RestoreCacheSize()`, before the abort, because after it another file can get the blocks.
- **The size of an ext2 file does not tell where its blocks are.** Linux makes holes, also at the end, and can reserve blocks behind the end. `ExtentStream::_FreeFrom()` and `DataStream` go by the extents and the block numbers, and count what they really free.
- **An error while the log of ext2 is written** takes back only the last change (a sub-transaction of the block cache). The ones before it have returned already, and stay for the next try. fs_shell needed the kernel's `cache_abort_sub_transaction()` for this, which takes the blocks of the last change out of the transaction.
- **`ExtentStream::Enlarge()` frees the old extent blocks last.** They were changed in the same transaction, so they go to the log, and the block cache only leaves out a discarded block when there is a sub-transaction.
- **A new block of ext2 leaves the block cache first** (`block_cache_discard()` in `Volume::AllocateBlocks()`). It can have been an extent or indirect block, and the block cache may still want to write that over the new data of a file.
- **A file system returns the length of a symlink's target** from `read_symlink`, without a null, and that of the whole target when it does not fit in the buffer. What it copied is good too, when that fills the buffer. 1024 or more (`B_PATH_NAME_LENGTH`) is `B_NAME_TOO_LONG` in the VFS (`read_link_target()`). One that cuts the target and returns less than that hides it, and a part of a path can be another file. Who calls `_kern_read_link()` gets that same length, so compare it with the size of the buffer before ending the string there.
- **`get_file_map()` can be asked from the middle of a block on.** After a file got a size that is not a whole block, the file map ends there and asks for the rest from that offset. The answer starts at that byte, not at the start of the block. BFS, FAT and exFAT did that; ext2 does since 24 Dec 2026.

**Limits.** This is about the contents of files. Metadata goes through the block cache: a disk that refuses it can still end in a kernel panic on BFS (#5847), and `sync()` has no time limit for it. `fsync()` on BFS writes the pages and not the journal, as before.

The rules have a host test, `scripts/test-page-write-retry.cpp`.

## Ports

Accounts audit P2 (December 2026, `docs/reviews/AUDIT-ACCOUNTS-PRIVILEGE-2026-12.md` on the audit branch). Until then any program could read the messages of any port, close or delete it, or give it to another team. A standard account could read a password from the port of Login, take down a system server, or take a uid 0 request off an admin port in the moment between the service looking at the sender and reading the message.

**Who may do what.** Writing to a port stays open to every team, and so does information about a port (`get_port_info()`, `get_next_port_info()`, `port_count()`, `select_port()`): Haiku programs and the BeOS ABI depend on both. Reading a message, looking at the next message (`port_buffer_size_etc()`, `get_port_message_info_etc()`), `close_port()`, `delete_port()` and `set_port_owner()` are for these teams only, checked in the system call (`may_use_port()` in `port.cpp`):

- the team that owns the port now;
- the team that made the port, also after it gave the port away;
- uid 0.

Any other team gets `B_NOT_ALLOWED`. The kernel's own calls are not checked. The check is made again after a read has waited, right before the message is taken, so a team that held a port for one reply cannot wait on it for the next.

The team that made a port keeps its rights because Haiku gives ports away and keeps reading them. `BMessage::SendMessage()` with a reply gives its reply port to the team it waits on, so that the port is deleted when that team dies, reads the reply itself and takes the port back (`set_port_owner()`); `KMessage::SendTo()` does the same. The app_server gives the port it reads a client from to the client. The registrar and launch_daemon make a program's looper port and give it to the program before it starts; launch_daemon deletes those ports again. A port can be given to any team, also of another account: a program waits on the registrar (uid 0) through its own reply port. Only a port the caller may use can be given away, so nobody can take another team's port or make it look like a uid 0 team's. The app_server reads the input_server's event port as uid 0.

**Message and sender in one step.** `_kern_r5_read_port_with_info_etc(port, &code, buffer, size, &info, sizeof(info), flags, timeout)` (private, `<syscalls.h>`) reads a message and fills `port_message_info` (size, uid, group, team) from that same message, under the port's lock. A message larger than `size` stays in the port: the call returns `B_BUFFER_OVERFLOW` with its size and sender in `info`, and the caller makes room and reads again. The same rights apply as for `read_port_etc()`. Every R5 reader that decides by the sender uses it: the Admin Kit (`r5_admin_port_start()`, so sudo_server, Login and the other admin ports), the port proxies of the registrar, the app_server and the key store, the app_server's client links (`SenderLinkReceiver`), and `KMessage::ReceiveFrom()` in user space (the registrar's account requests). A service of another developer uses the Admin Kit.

**What changes for programs.** A program that read, closed, deleted or gave away a port it neither made nor owns, without being uid 0, now gets `B_NOT_ALLOWED`. No program in the R5 tree does that; a third-party tool that drained or deleted other programs' ports (to clean up after a crash, say) must run as uid 0. Writing, `find_port()` and port information are unchanged, so a program that only links `libbe` works as before. A child after `fork()` is a new team: it cannot read a port its parent made before the fork, unless the parent gives it the port.

**Also in this change.** A message written from fewer bytes than its size no longer hands the reader leftover kernel memory (the fix of an outside contributor that sat in an unused copy of `port.cpp`; the unused copy is gone).

## Futex

Added 12 Dec 2026 (owner's go the same day). A futex is a wait on a memory word: a thread sleeps while an `int32` still holds the value it saw, and another thread changes the word and wakes it. Mesa's `util/futex` needs one; without it `simple_mtx`, the `util_queue` fences and ANV's pools fall back to slower paths. Haiku has no futex, but its pthread mutexes already wait by address (`_kern_mutex_lock()` and friends, `user_mutex.cpp`). The futex is built on that, the Haiku way, and adds no second table.

| C call (`<R5Futex.h>`, libroot) | What it does |
|---|---|
| `status_t r5_futex_wait(int32* address, int32 value, uint32 flags, bigtime_t timeout)` | Sleeps while `*address == value`. `B_OK` after a wake; a spurious return is possible after a signal handler that restarts the call, so the caller reads the word again, as with every futex. `B_WOULD_BLOCK` at once when the word holds another value. `B_TIMED_OUT`, also for a relative timeout of 0 or less, because `B_WOULD_BLOCK` already says the word changed. `B_INTERRUPTED` after a signal without `SA_RESTART`; with it, the call is restarted with the rest of its timeout, as `_kern_mutex_lock()`. `B_BAD_ADDRESS` for `NULL`, a kernel address, an address not 4-byte aligned, or memory that is not mapped. `B_BAD_VALUE` for an unknown flag, a relative and an absolute timeout together, or `B_TIMEOUT_REAL_TIME_BASE` without `B_ABSOLUTE_TIMEOUT`. `flags`: 0 (no timeout), `B_RELATIVE_TIMEOUT`, `B_ABSOLUTE_TIMEOUT` (on the `system_time()` base, which is `CLOCK_MONOTONIC`) or `B_ABSOLUTE_REAL_TIME_TIMEOUT`, optionally with `R5_FUTEX_SHARED`. The wait can always be interrupted, so `B_CAN_INTERRUPT` is not a flag here |
| `int32 r5_futex_wake(int32* address, int32 count, uint32 flags)` | Wakes up to `count` threads waiting on `address` (`INT32_MAX` wakes all) and returns how many it woke, 0 when nobody waits. `B_BAD_VALUE` for a `count` below 1 or a flag other than `R5_FUTEX_SHARED`. `B_BAD_ADDRESS` as for the wait; a wake without `R5_FUTEX_SHARED` does not touch the word, so it returns 0 for unmapped memory, as Linux does |

`R5_FUTEX_SHARED`: the word is in an area that more teams map (`clone_area()`, `B_SHARED_AREA`). The wait and the wake are then matched by the physical page, through the shared table of the user mutexes, and the page is wired while the call runs; every team passes the flag. As for Haiku's shared mutexes, the page is wired writable: the word must be in writable memory (else the wiring's error, such as `B_PERMISSION_DENIED`), and `delete_area()` of that page waits until the waiters have returned. Without the flag the address only means something inside the calling team, and a wake through a second mapping of the same memory does not reach the waiter.

**How it works.** The system calls are `_kern_r5_futex_wait()` and `_kern_r5_futex_wake()`, at the end of `<syscalls.h>` so the numbers already in use do not move. They sit in R5's copy of `user_mutex.cpp` and use its per-address entries: the same team table (or the shared one by physical address), `UserMutexContextFetcher` for the wiring, the same `UserMutexEntry`, and its `rw_lock` in the same roles. A waiter takes the entry's read lock, reads the word with the `user_access()` fault handler (SMAP stays on; a fault is `B_BAD_ADDRESS`, since every value of the word is valid), and adds itself to the condition variable before it lets the lock go. A waker takes the write lock and notifies. The caller changes the word before it wakes, so either the waiter was already added and is woken, or it reads the new value and does not sleep: the race between the check and the sleep is closed. A wake that finds no entry returns 0 at once: a waiter inserts the entry before it reads the word. A thread of a team that is killed while it waits is interrupted, drops its entry on the way out of the call, and unwires a shared page; the team's table is empty when it is deleted, as before. The word is not interpreted otherwise: the `B_USER_MUTEX_*` bits do not apply to it. Do not use the same word as a futex and as a Haiku mutex or `pthread_mutex_t`.

**Mesa.** `distro/mesa/patches/haiku-futex.patch` adds Haiku to `UTIL_FUTEX_SUPPORTED` and a Haiku branch in `util/futex.c` that calls these. The ANV stand-in of the Intel build (`haiku-anv-futex.patch`) is gone. A Mesa built with it needs a libroot with `r5_futex_wait()`.

**Test.** `futex_test` in `/bin` of the regular image (`distro/kernel/src/bin/futex_test`): a word that differs, timeouts, wait and wake between two threads, 3 of 8 waiters, all waiters, a shared word through a second mapping, every bad argument, a signal, and a team killed while it waits (private and shared). Every check prints PASS or FAIL; the exit status is the number of FAILs.

## BFS on a disk that refuses writes

Added 23 Dec 2026 (#5847). BFS writes a change to its log first (`Journal::_WriteTransactionToLog()`), then moves the end of the log in the superblock, and writes the blocks to their real place later.

- **The end of the log only moves when the entry is on the disk.** Every write to the log has to be complete; a short write counts as failed. Until the superblock is written too, the transaction stays open, so its owner can undo it.
- **The journal stops** (`Journal::_Abort()`) when the log or the superblock cannot be written, when the block cache cannot end a transaction, or when the log is full and older blocks cannot be written to their real place. There is no panic. The volume is read-only from then on, and one line in the log says why. A bad metadata block does not stop the journal at once: its contents are in the log, and the volume works until the log needs that room. Before it gives up, the journal writes everything older that can be written, and looks again (`Journal::_MakeSpaceInLog()`).
- **After that, nothing goes to the log or the superblock.** What is in the log stays valid, and the next mount replays it. `BFS_IOCTL_UPDATE_BOOT_BLOCK` is refused too, because it writes the superblock. The file system's sync and `fsync()` return the error every time, also for a file that was written completely: its folder entry may be lost.
- **A transaction can still be started, but fails when it is done** (`B_READ_ONLY_DEVICE`), and its changes are undone. It is not refused at the start, because most callers do not check that and would use a journal that is not there.
- **Transactions that finished before, but were not in the log yet**, stay visible until the volume is unmounted, and are lost then.
- **A file or folder whose transaction failed goes away.** Others may already have its vnode. `Inode::TransactionDone()` marks it removed, and the last reference does not free any blocks. A removal that failed is taken back in the same place.
- **An unmount works without force** when the volume was read-only before it started (`fs_unmount()`): what is left cannot be written later either. When the journal stops during the unmount's own sync, that unmount returns the error, and the next one works.
- **At an unmount** the journal takes its listeners back from the block cache (`Journal::_LetGoOfCache()`), because the cache is deleted later than the journal. The cache frees what it still has of changes that could not be written, also for a volume that became read-only.

**Limits.** While a metadata block cannot be written and the volume is not read-only yet, an unmount without force is refused, because its sync fails. One bad block also fails the write of the blocks next to it, and nothing tries those one by one (#5877). When the bad block is still bad at the next mount, the replay fails and the volume is mounted read-only. An error of the drive's own write cache (`B_FLUSH_DRIVE_CACHE`) is still ignored. `fsync()` on BFS does not write the log, and `sync()` and `close()` do not pass errors on (#5864). A bad block keeps the start of the log in place, and a replay from there can write an old metadata block over a file that uses the block now (#5863). A batch that is split can log an unfinished change (#5862).

The host test (`scripts/quality/host-tests.py --only bfs`) runs `bfs_shell` on a disk that refuses writes to the log, the superblock and one metadata block, and mounts the volume again.

## DMA mapping and the IOMMU

Round 1 of #4719 (December 2026). Design and the register-by-register comparison with Linux: `docs/design/IOMMU-RESEARCH.md`, sections 7 and 8. For driver writers: the R5Book page "DMA for drivers" (`docs/r5book/dma-for-drivers.html`).

**Off by default.** The IOMMU is turned on only by a line in the kernel settings file, `/boot/system/settings/kernel/drivers/kernel` (the boot loader reads it before the boot volume is mounted; a line in `/boot/system/settings/kernel/drivers/kernel` does nothing):

```
iommu true
```

"Disable IOMMU" in the boot menu's safe-mode options (`disable_iommu`, `B_SAFEMODE_DISABLE_IOMMU`) and plain Safe mode (`safemode`) always win over that line. Without the line, in Safe mode, or with the boot-menu item, nothing changes: every driver uses physical addresses, as in Haiku.

**The DMA mapping layer** is the kernel module `generic/dma/v1` (`B_DMA_MODULE_NAME`, header `headers/os/drivers/DMA.h`, MIT, source `distro/kernel/src/add-ons/kernel/generic/dma`). It is the same on every architecture and for every IOMMU vendor. A driver asks it for a device (`get_pci_device()` or `get_node_device()`, given back with `put_device()`), then for the address to give that device: `map_buffer()` is `get_memory_map_etc()` with the device added, and its `dma_segment` has the same fields as a `physical_entry`; `map_physical()` is for memory whose physical address the driver already has. The flags are those of `lock_memory()`: `B_READ_DEVICE` when the device writes the memory. `unmap_buffer()` and `unmap_physical()` give the addresses back. `get_memory_map()` and `get_memory_map_etc()` are unchanged. Calls are only added at the end of `dma_module_info`.

Every device starts in pass-through: the address the layer hands out is the physical address, with or without an IOMMU (`B_DMA_NO_IOMMU`, `B_DMA_PASS_THROUGH`). An id the firmware's IVRS does not list is blocked by the IOMMU (`B_DMA_TRANSLATED` with no domain): its map calls fail with `B_NOT_ALLOWED`, never an address that would fault.

**Translation (round 2, opt-in).** A second line names the drivers whose devices are translated, comma-separated, no spaces:

```
iommu true
iommu_translate mt7922wifi
```

A device is translated only when its DMA path calls `request_translation(device, driverName)` (added at the end of `dma_module_info`), which promises that every address comes from the layer, and the line names that driver. Who calls it: the FreeBSD compat `bus_dma` (compat network and Wi-Fi drivers, round 2) and, since round 3, `nvme_disk`, `xhci`, `hda` and `rtsx` (with `mmc_disk` behind it). `DMAResource` on its own never asks; a driver behind it asks for its device (NVMe, the card reader). Drivers that call `get_memory_map()` themselves stay in pass-through whatever the line says. Round 3 on one line: `iommu_translate rtsx,nvme_disk,xhci,hda,mt7922wifi` (at most 8 names). Do not name a compat driver that still uses `vtophys()` for DMA (`pcnet`, #5076). **QEMU:** the emulated AMD IOMMU (QEMU 10) translates only with `-device amd-iommu,dma-remap=on`; without it every device keeps using its addresses as physical ones even after the switch, so a translated device sends from and writes into the wrong memory and no fault is logged. Never test translation in QEMU without `dma-remap=on`. The translated device gets a domain of its own: an AMD-Vi v1 page table of 3 levels, device addresses in `[1 MiB, 2 GiB)`, each run aligned to its size rounded up to a power of two pages with the page offset kept, the IVMD ranges for it mapped one to one. Invalidation is strict: `map_physical()` and `unmap_physical()` wait for `INVALIDATE_IOMMU_PAGES` and `COMPLETION_WAIT` before they return, and a range is reused only after that; they take a mutex, so not with interrupts disabled (`B_NOT_ALLOWED`). A requester with an IVRS alias is not translated. At shutdown the bus-master bit of every translated device goes off before the unit does. Log lines: `dma: translation asked for driver mt7922wifi`, `amd_vi: 01:00.0 translated: domain 2, page table ..., device addresses 0x100000-0x7fffffff`, `dma: 01:00.0 (mt7922wifi) translated`, or `dma: ... stays in pass-through: <error>`; at shutdown `amd_vi: 01:00.0 (domain 2): bus master off before the IOMMU, N mappings left`. A fault is `amd_vi: IO_PAGE_FAULT device bb:dd.f (translated, domain N): write to address ...: not mapped; ...`. Design and the comparison with Linux: `docs/design/IOMMU-RESEARCH.md`, section 9.

**Start.** The kernel loads the layer right after the device manager and `interrupts_init_post_device_manager()` (`distro/kernel/src/system/kernel/main.cpp`): after ACPI and PCI, before the boot volume, the graphics driver and user space. A disk driver may load it a moment earlier through `DMAResource`. Its module init reads the setting and the boot-menu item and starts the vendor module (`r5_iommu.h`, private): on x86_64 `iommu/amd_vi/v1`. Both are boot modules. Log lines:

- `dma: IOMMU off (no "iommu true" in the kernel settings)`, `dma: IOMMU off ("Disable IOMMU" in the boot menu)` or `dma: IOMMU off (Safe mode)`
- `dma: IOMMU on (amd_vi), every device in pass-through`
- `dma: no IOMMU found; physical addresses` (no IVRS, for example on Intel)
- `dma: amd_vi did not start: <error>; IOMMU off` (the unit is put back as the firmware left it)

**AMD-Vi (`distro/kernel/src/add-ons/kernel/iommu/amd_vi`).** One unit per IOMMU device id from the IVRS (the highest IVHD type of 40h, 11h, 10h). One 2 MiB device table for PCI segment 0: every id an IVHD entry names (select, range, alias, extended, ACPI HID) is pass-through (V, TV, IR, IW, mode 0, domain 1) with the entry's DTE setting byte; every other id is blocked for DMA, as in Linux. IV stays 0, so interrupts are not remapped. The start follows the Linux order register by register (section 8.2): every enable bit off, the IVHD flags, Coherent from the IVHD flag as in Linux (since round 2; QEMU's emulated unit does not set it and round 1 refused it), a 1 s invalidation time-out, the device table (it replaces the base the firmware left), the command buffer and the event log (512 entries each), GTEn when the unit has GT, IommuEn, then `INVALIDATE_IOMMU_ALL` and `COMPLETION_WAIT`. Before that it turns off what the firmware may have left on and R5 does not set up (PPREn, GAEn, GAMEn, the SMI filter, XTEn, IntCapXTEn, and GTEn without GT), and clears a stale event-log overflow. A register base in the IVHD that is zero or not 16 KiB aligned stops the unit before anything is mapped. The unit then logs `amd_vi: unit 00:00.2 on: control 0x220000011485 status 0x18, ...` on the reference machine. The event log is read once a second by a kernel daemon (`amd_vi: event log poller started, once a second`); every entry is a line `amd_vi: <EVENT> (<code>) device bb:dd.f address ... flags ...`, at most 32 per second. A shutdown hook reads it once more and turns every unit off (`amd_vi: unit ... off at shutdown: control ... status ..., N events`, trail `amd_vi stop`). Radeon's hook was registered later, so it runs first.

**Who goes through the layer.**

- `DMAResource` (kernel, `distro/kernel/src/system/kernel/device_manager/dma_resources.cpp`): `Init(node, ...)` and the new `Init(node, restrictions, ...)` look up the PCI function above the node (log `DMAResource@...: DMA device bb:dd.f, pass-through`). `TranslateNext()` maps every vec of the buffer and `RecycleBuffer()` gives it back. The vecs stay physical, because `IOOperation` copies bounce buffers by physical address. Since round 3 the `DMABuffer` keeps each mapping (physical run, length, device address) and the driver asks for the device addresses with `DMABuffer::DeviceAddress()` or `DeviceVecs()`; without a mapping they return the physical address. The mappings are unmapped as they were made, not by the vecs, which an `IOOperation` may have cut. NVMe now passes its node; `mmc_disk`, `scsi_disk` and the other users of `Init(node, ...)` already did. `DMAResource` and `DMABuffer` grew fields: kernel-private, every driver in the image is rebuilt with them.
- `TranslateNext()` gives the `DMABuffer` and its bounce buffer back on every error, also the ones Haiku already had: its callers only put the `IOOperation` back.
- The FreeBSD compat layer (`bus_get_dma_tag()` in `bus.cpp`, `bus_dma.cpp`, `device.c`): a PCI device behind an IOMMU gets the root tag of its root device, the same tag on every call, which carries its DMA device. The root device owns it, as the bus does in FreeBSD, and `device_delete_child()` drops it. `bus_dmamap_load()` and `bus_dmamap_load_mbuf_sg()` first give back what the map had, then map the new segments; `bus_dmamap_unload()` and `bus_dmamap_destroy()` give them back. With the IOMMU off the root tag is NULL, as before.
- The compat layer also asks for translation when it makes a root tag (`request_translation()` with the driver's name), and checks every translated address against the tag's low address, alignment and boundary; a load that would break them fails and is logged.
- **Round 3: NVMe, USB, sound and the card reader** (#5069, #5071, #5072, #5073). Each asks for translation under its own name before its first mapping, and every address it gives the device comes from the layer:
  - `nvme_disk`: libnvme's memory (queues, identify and log pages, the PRP lists, the APST table, the trim ranges) comes from `nvme_mem_alloc_node()`, which maps each area for the controller being opened (a window held by one thread while `nvme_ctrlr_open()` runs) and `nvme_free()` unmaps it first. With translation on, `nvme_mem_vtophys()` of memory that is not one of those areas fails instead of returning a physical address. Identify-controller now goes into such a buffer and is copied to `ctrlr->cdata`, which lives on the heap. The data path: bounced transfers through `DMABuffer::DeviceVecs()`, direct ones mapped and unmapped around the request. The controller memory buffer stays off.
  - `xhci`: the USB stack's chunk pool (one 32-bit contiguous area per stack: TRBs and transfer buffers) is mapped once per controller (`Stack::GetChunkPool()`), so a chunk's device address is its offset into that mapping. The DCBA, scratchpads, ERST, device contexts and endpoint rings are their own areas, mapped when made and unmapped before they are freed. Physical transfers from drivers (`queue_*_physical`, `usb_disk`) are mapped per vec when the TD is made and unmapped when it is freed. At teardown the controller is halted first.
  - `hda`: CORB, RIRB, the position buffer, every stream buffer and BDL are mapped; the controller gets device addresses, `vm_set_area_memory_type()` still the physical one.
  - `rtsx`: the host command and ADMA buffer is mapped at attach; `do_io()` gives the chip `DeviceVecs()` of `mmc_disk`'s `DMAResource`, which maps into the same domain because the reader asked for translation first.
- Drivers that call `get_memory_map()` themselves are unchanged; in pass-through that is correct. Each moves to `map_buffer()` in its own issue before it can be translated: graphics #5068 (last), SATA and the SCSI bus manager #5070, virtio #5074, Hyper-V #5075, `pcnet` #5076, older drivers #5077. The other USB host controllers (EHCI, OHCI, UHCI) do not ask.

**Stick test (round 3, three boots).** `scripts/plant-iommu-stick.sh` (WSL, after the anyboot jam) plants boot 1 into the stick image: `iommu true` with time stamps and a 4 MiB syslog; `--translate` plants boot 2, `--all` boot 3. Boot 1: every device in pass-through. Boot 2: `iommu_translate rtsx`. Boot 3: `iommu_translate rtsx,nvme_disk,xhci,hda,mt7922wifi`. On the machine, with an SD card in the reader (mounted) and after the Wi-Fi network is joined and a page has loaded, `iommu-check` writes PASS or FAIL per line to `~/iommu-stick/boot<k>/` with the boot's syslog, its IOMMU lines, the domains and `ifconfig`. It checks the IOMMU start, no `IO_PAGE_FAULT`, that the card reader found its chip and a card, which drivers are translated (and the others not), and that every translated device has a domain of its own. Then the data: 16 MiB to the boot volume and the SD card that the next boot reads back from the device, 32 MiB raw reads of the NVMe disk, the USB disk and the SD card twice with the same sum, and a beep that the tester confirms. The NVMe disk is written only when R5 runs from it. `iommu-next` writes the next boot (after boot 3 the IOMMU lines are removed) and restarts. The other lines of the settings file stay. In QEMU, `IOMMU_BOOT2`, `IOMMU_BOOT3` and `IOMMU_DEVICES` replace the driver lists (no card reader and no Wi-Fi there), `IOMMU_NO_ASK=1` skips the beep question. `read-stick-logs.py` copies `~/iommu-stick`.

**Limits.** AMD64 only; ARM64 and RISC-V have no IOMMU module yet. PCI segment 0 only. No interrupt remapping, no PPR log, no ATS. Translation: compat `bus_dma` devices, NVMe, xHCI, HD Audio and the Realtek card reader only, at most 32 translated devices, 2 GiB of device addresses each, strict invalidation. A translated xHCI controller can reach the whole USB chunk pool, which all USB controllers share, not only its own chunks. With two NVMe controllers each is translated in its own domain only for the memory libnvme allocates while it opens that controller; queues made later for it (none today) would need the window again. The compat layer passes domain 0 and its own bus number, which is the real bus on x86; it holds root tags for at most 8 devices per driver, the compat layer's own limit.
