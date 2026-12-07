# IOMMU for R5: research and the owner's choices

Issue [#4719](https://github.com/r5-operating-system/r5os/issues/4719). Research round, 7 Dec 2026. No code, no build, no boot in this round. Nothing here is built until the owner says so.

An IOMMU sits between a device and memory. A device that does DMA then uses an address the IOMMU translates, and the IOMMU can refuse addresses the device was never given. AMD calls theirs AMD-Vi (ACPI table `IVRS`), Intel calls theirs VT-d (ACPI table `DMAR`).

Sources are R5 and Haiku files in this repository (`file:line`), R5 boot logs from the 5625U stick (`generated/boot-5625u-59/syslog`, local, not in git), FreeBSD `sys/x86/iommu` and `sys/dev/iommu` (BSD-2-Clause, read on GitHub), and Linux v7.2.11 (GPL-2.0, read only as a reference, nothing copied).

## Rules that apply (AGENTS.md)

- **Licensing.** Linux `drivers/iommu` and amdgpu are GPL-2.0: read for facts (register order, table layout), never copied. FreeBSD's IOMMU code is BSD-2-Clause (`sys/x86/iommu/amd_drv.c`: "Copyright (c) 2024 The FreeBSD Foundation"); it may be ported with its notice kept. New R5 code is MIT. ACPICA in the tree is already there with its own license.
- **Hardware: reference first, whole diff, one round.** Before any hardware test, capture what Linux does on the same machine (IVRS bytes, dmesg, an mmiotrace of the IOMMU start), compare the whole R5 path, fix all differences in one change.
- **GPU.** The GART contract in `docs/GRAPHICS.md` ("GFX9 kernel on GC 9.3 (fixed)") fixes the PTE format and the page-table base. A translated GPU would change what goes into those PTEs, which needs the owner and a K2 fence boot. The opt-in → default rule ("From opt-in to default", `docs/GPU-ARCHITECTURE.md:95`) is the model for the IOMMU switch too.
- **Architectures.** AMD64 first. ARM64 (SMMU) and RISC-V (RISC-V IOMMU) come later; the driver-facing interface must not be x86-only.
- **Compatibility.** Haiku drivers keep their API and ABI. A driver that is not changed must keep working.
- **Overlays and native source.** All of this lives in `distro/kernel`, as copied and marked Haiku files or new MIT files. No `apply-*.py` string patches.

## 1. What exists today

### No IOMMU code anywhere

A search of `haiku/src/system`, `haiku/src/add-ons/kernel`, `haiku/headers`, `distro/` and the RenkuOS and air/OS forks finds no IOMMU driver and no reader of `IVRS` or `DMAR`. `docs/reviews/KERNEL-AMD64-REVIEW.md:149` already records this ("DMA from a device is not isolated"). `docs/reviews/LAPTOP-DRIVERS-CPU-REVIEW.md:22` lists the AMD IOMMU `1022:1631` as "No driver".

### ACPI table parsing

| What | Where |
|---|---|
| Any table by signature, from a module | `acpi_module_info::get_table()`, `haiku/headers/os/drivers/ACPI.h:294`, implemented with `AcpiGetTable` in `haiku/src/add-ons/kernel/bus_managers/acpi/BusManager.cpp:856` |
| Existing users of that call | `VFCT` in `radeon_hd.cpp:61`, `PCCT` in `distro/kernel/.../amd_pstates/amd_cppc_acpi.cpp:358`, `FACP` in `distro/kernel/src/system/kernel/cpu.cpp:440` |
| IVRS structures | ACPICA `actbl2.h:71` (`ACPI_SIG_IVRS`), `:1114` (`acpi_table_ivrs`), `:1174` and `:1187` (IVHD types 10h and 11h) |
| DMAR structures | ACPICA `actbl1.h:74` (`ACPI_SIG_DMAR`), `:991`, `:1071` (DRHD) |
| Early (boot loader) table reader | `acpi_find_table()`, used for HPET in `haiku/src/system/boot/arch/x86/arch_hpet.cpp:38` |

So reading IVRS needs no new parser: the structures and the lookup call exist. FreeBSD walks the same ACPICA structures (`amd_drv.c:88`, `amdiommu_ivrs_iterate_tbl_typed`).

### How drivers get DMA addresses now

Every driver hands the device a CPU **physical** address. There are three paths, and no shared mapping layer covers all drivers:

1. **`get_memory_map()` / `get_memory_map_etc()`** (`haiku/headers/os/drivers/KernelExport.h:193`, `physical_entry` at `:112`), usually after `create_area(... B_CONTIGUOUS)` or `lock_memory()`. Used directly by most drivers.
2. **`DMAResource`** (`haiku/src/system/kernel/device_manager/dma_resources.h:87`, `dma_restrictions` at `:24`), kernel-private, fed by `IORequest`/`IOOperation`. It reads limits from node attributes (`B_DMA_LOW_ADDRESS` … `B_DMA_MAX_SEGMENT_COUNT`, `haiku/headers/os/drivers/device_manager.h:161`), splits requests into physical vectors and bounces what falls outside the limits (`dma_resources.cpp:410`, `TranslateNext`). It is tied to a `device_node`, so it knows which device it serves.
3. **FreeBSD compat `bus_dma`** (`haiku/src/libs/compat/freebsd_network/bus_dma.cpp:402`, `bus_dmamap_load`), which turns virtual addresses into physical ones with `vtophys()` (`compat/vm/vm.h:20`). One file serves every FreeBSD-compat network and Wi-Fi driver.

### Which drivers on the reference machine do DMA, and how

Devices from `generated/boot-5625u-59/syslog` (PCI scan).

| Device (PCI) | R5 driver | How it gets the address | Source |
|---|---|---|---|
| GPU `1002:15e7` at 04:00.0 | `radeon_hd` + `r5gpu` | `get_memory_map_etc` per page, written into GPU page tables (GART) | `distro/graphics/.../radeon_hd/gfx9_k12.cpp:1560`, `r5_gpu.cpp:712`, `r5gpu/r5_gpu_core.cpp:1885` |
| Display (DCN, part of the GPU) | Display Core | through the GPU's own VM; the rIOMMU path is off today | `distro/display/amd/host/dc_in_a_box.c:114` |
| NVMe `15b7:5017` at 03:00.0 | `nvme_disk` | `DMAResource` + `get_memory_map_etc` | `distro/kernel/.../nvme/nvme_disk.cpp:125`, `:873` |
| SATA `1022:7901` at 05:00.x | `ahci` | `get_memory_map_etc` | `distro/kernel/.../ahci/ahci_port.cpp:513` |
| USB `1022:1639` at 04:00.3/4 | `xhci` + USB stack | `PhysicalMemoryAllocator` → `get_memory_map` | `distro/kernel/.../bus_managers/usb/Stack.cpp:340`, `haiku/src/add-ons/kernel/busses/usb/xhci.cpp:1377` |
| HD Audio `1022:15e3` at 04:00.6, `1002:1637` at 04:00.1 | `hda` | contiguous area + `get_memory_map` | `distro/media/.../hda/hda_controller.cpp:596`, `:901`, `:940` |
| Wi-Fi `14c3:7961` (MT7921) at 01:00.0 | `mt7922wifi` | compat `bus_dmamap_load` | `distro/network/wlan/mt7922wifi/dev/mtk/mtk_dma.c:62`, `:69` |
| Card reader `10ec:5228` at 02:00.0 | `rtsx` (+ `mmc_disk` with `DMAResource`) | `get_memory_map` | `distro/kernel/.../rtsx/rtsx_haiku.cpp:445`, `disk/mmc/mmc_disk.cpp:309` |
| Ethernet (USB, virtio in VMs) | compat drivers, `virtio_net` | compat `bus_dma`, `get_memory_map` | `distro/kernel/.../virtio/virtio_net.cpp` |
| Sensor Fusion Hub, ACP, PSP | none, or firmware-owned | — | — |

### Safe-mode switches that exist

Haiku's boot menu already has per-feature off switches (`haiku/headers/private/system/safemode_defs.h:14`–`24`: `disable_acpi`, `disable_ioapic`, `disable_x2apic`, `disable_smep_smap`, …). An IOMMU off switch has a ready place there.

## 2. The hardware

### Reference machine (AMD, the convertible)

What R5's own logs show (`generated/boot-5625u-59/syslog`):

- line 328: `ACPI: IVRS 0x00000000CDFA8000 0001A4 (v02 HPQOEM 8A31 …)`: the firmware provides an IVRS of 420 bytes, revision 2.
- lines 472–476: the IOMMU is PCI `00:00.2`, `1022:1631`, class 08/06. Its BARs read 0 (the AMD IOMMU's register base is in the IVRS and in a PCI capability, not in a BAR). Haiku prints its capability list as "not supported".
- No DMAR (Intel) table, as expected.

What is **not** known yet, and is needed before any code:

- **The IVRS contents.** Number of IVHD blocks (one unit is expected for this chip; not measured), the MMIO register base, the device ranges each unit covers, the IVMD blocks (memory that some devices must always reach, for example firmware buffers), and the special devices (IOAPIC and HPET ids for interrupt remapping).
- **A Linux dmesg with the IOMMU on.** The 30 Nov Linux material was found later in an old session's scratchpad and copied to `generated/hdmi-logs/round-7-linux/` (local, `generated/` is not in git; the dmesg is `state/dmesg.txt`). That dmesg is from the `amd_iommu=off` boot (line 2, command line). It has the IVRS header (line 111: `ACPI: IVRS 0x00000000CDFA8000 0001A4 (v02 HPQOEM 8A31 …)`, the same as R5's log) and line 156 (`Reserving IVRS table memory at [mem 0xcdfa8000-0xcdfa81a3]`), but no `AMD-Vi` lines and no raw table bytes. Lines 536–537 show the Arch kernel's defaults: `iommu: Default domain type: Translated` and `lazy` invalidation, so with the IOMMU on, the 30 Nov normal boot most likely ran the GPU translated, not in pass-through. That is not proven from a log of that boot. The unit's MMIO base, its feature bits, "Interrupt remapping enabled", and the device ranges are therefore still not recorded. The new Linux reference boot (answer 8) stays needed.
- **The IOMMU's extended feature register** (page-table levels, PPR, GA, x2APIC support), read from MMIO at run time.

What is measured (issue #4719, 30 Nov): with AMD-Vi on under Linux, `DCHVM_RIOMMU_CTRL0` is `0x2` and `DCHVM_RIOMMU_STAT0` is `0x3`; with `amd_iommu=off` both are `0`. HDMI works in both cases. 72 display registers differ between the two.

### X1 Carbon Gen 8 (Intel, later)

No dump of this machine is in the repository. Before VT-d work, capture from Linux on the X1: `acpidump` (DMAR), `dmesg` (`DMAR:` lines), `lspci -vv`. Things a VT-d port must handle, from FreeBSD's `intel_drv.c` and the VT-d spec:
- usually two remapping units (DRHD): one only for the integrated GPU, one for the rest (expected, not measured);
- RMRR entries: memory the firmware says a device (often the GPU or USB) keeps using, which must stay mapped one to one (FreeBSD `hw.dmar.rmrr_enable`, `intel_drv.c:193`);
- the "DMA protection" opt-in flag in the DMAR header, which says firmware expects the OS to turn the IOMMU on early;
- queued invalidation (`intel_qi.c`) and Intel GPU quirks (`intel_quirks.c`).

Intel GPU code is gated on step I0 of `docs/GPU-ARCHITECTURE.md`; VT-d itself is not GPU code, but on the X1 the GPU sits behind its own unit, so the two meet.

## 3. Inventory: piece → existing code → gap

| Piece | R5 / Haiku today | FreeBSD (BSD, may port) | Linux (GPL, read only) | Gap |
|---|---|---|---|---|
| Table parsing (IVRS, DMAR) | ACPICA structs (`actbl2.h:1114`, `actbl1.h:991`), `get_table()` (`ACPI.h:294`) | `amd_drv.c:88` IVRS walk; `intel_drv.c` DMAR walk | `drivers/iommu/amd/init.c` | Only the walk over subtables and the device-range decoding. Small. |
| Per-vendor kernel module | Pattern: a `module_info` add-on like `cpufreq/amd_pstates`; PCI device found by the PCI bus manager | `amd_drv.c`, `amd_ctx.c`, `amd_cmd.c` (command buffer), `amd_idpgtbl.c` (page tables), `amd_event.c` (event log); `intel_*.c` | `drivers/iommu/amd/iommu.c` | Whole module: device table, command buffer, invalidation, page tables. Largest piece. |
| DMA mapping API | None. Three separate paths (section 1). `DMAResource` is kernel-private and only used by disk drivers. | `sys/dev/iommu/busdma_iommu.c` hooks the existing `bus_dma`; `iommu_gas.c` allocates device addresses | `dma_map_*` / `iommu_dma` | Needs a call that turns "this memory, for this device" into a device address, and gives it back later. Every DMA driver must reach it, or stay in pass-through. |
| Pass-through (one-to-one) | n/a | `busdma_iommu.c:259`–`275`: identity context when DMA remapping is off for a unit or a device | `iommu=pt`; `amd_iommu_def_domain_type` returns identity for quirked devices | Needs the unit on, every device given an identity mapping, plus the IVMD ranges. Drivers do not change. |
| Fault log | none | `amd_event.c`, `intel_fault.c`: read the event log, print device + address | `amd_iommu_int_thread` | Small: read the event log ring on an interrupt or poll, write to syslog. |
| Settings switch | `safemode_defs.h` boot options; radeon_hd settings file pattern | `hw.amdiommu.enable` (`amd_drv.c:446`, default 0), `hw.iommu.dma` (`busdma_iommu.c:993`, default 0) | `amd_iommu=off`, `iommu=pt` | Choose keys and place (question 5). |
| Interrupt remapping | Haiku x86 MSI and IOAPIC code program interrupts directly; x2APIC present (`distro/kernel/.../arch/x86/apic.cpp:290`) | `amd_intrmap.c`, `intel_intrmap.c` | `amd/iommu.c` IRTE code | Separate piece. Needed for x2APIC with APIC ids above 255 and for full DMA protection, not for a first pass-through round. |
| DCN rIOMMU handshake | Display Core runs with the rIOMMU off; the host test forces `STAT0` to 0 (`dc_in_a_box.c:114`) | n/a | `dcn21_dchvm_init` in `dc/hubbub/dcn21/dcn21_hubbub.c:67`: poll `RIOMMU_ACTIVE`, set `HOSTVM_POWERSTATUS` and `HOSTVM_PREFETCH_REQ`, wait for `HOSTVM_PREFETCH_DONE`. `amdgpu_dm.c:1599`: `is_hvm_enabled` follows `gpu_vm_support` | When the IOMMU is on, the hardware raises `RIOMMU_ACTIVE` and Display Core takes the IOMMU path. The 72 registers of #4719 then need the IOMMU column. This couples the IOMMU to an HDMI and panel check. |

## 4. Risks, and how others handled them

1. **A device given a physical address while translation is on.** The IOMMU treats the address as a device address. If nothing is mapped there, the access is blocked and logged (the device sees an error, a disk request fails, a Wi-Fi ring stalls, the GPU hangs). If something else happens to be mapped there, the device reads or writes the wrong memory. So turning on translation for a device whose driver still uses `get_memory_map()` breaks that device. This is why Linux and FreeBSD only translate through their DMA API, and why pass-through exists.
2. **Pass-through first.** Linux: `iommu=pt` puts devices in an identity domain; the IOMMU is on (interrupt remapping, the rIOMMU handshake, fault log), but DMA addresses equal physical addresses. FreeBSD: the unit is off by default (`hw.amdiommu.enable=0`), and when on, DMA remapping is separately off by default (`hw.iommu.dma=0`); a disabled device gets an identity context (`busdma_iommu.c:259`). Both let one driver at a time move to translation.
3. **IVMD / RMRR ranges.** Firmware lists memory a device must always reach. Missing one gives a fault at start, often in USB or the GPU. Both FreeBSD and Linux map these one to one before turning a unit on.
4. **Firmware that leaves the IOMMU on.** With pre-boot DMA protection, firmware may hand over with the IOMMU active. The driver must take over cleanly (disable, set up tables, enable). On this machine the state at hand-over is not measured.
5. **The GPU GART contract.** `radeon_hd` writes physical addresses into the GART (`docs/GRAPHICS.md`, "GFX9 kernel", mask `0xFFFF00000000003F`). If the GPU is translated, those entries must become device addresses. That changes a fixed contract and needs a K2 fence boot. In pass-through nothing changes for the GART.
6. **Display programming.** With the IOMMU on, the rIOMMU becomes active and Display Core picks different watermarks, request sizes and VSTARTUP (#4719). HDMI round 14 already hit the reverse mismatch. Any IOMMU stick must also check the panel and HDMI.
7. **Interrupts.** Turning on interrupt remapping without remapping every MSI and IOAPIC entry loses interrupts. Leaving it off is safe on this machine as long as APIC ids stay below 256 (12 threads here).
8. **Shutdown and restart.** The IOMMU must be turned off in the right place at shutdown, next to the GPU stop hook (`docs/GRAPHICS.md`, "GFX9 stop at shutdown"), or the next boot (or Windows) can see faults.
9. **Speed.** Translation costs an invalidation per unmap. Linux batches them ("lazy"), FreeBSD coalesces (`hw.iommu.batch_coalesce`, `iommu_utils.c:191`). Pass-through costs nothing.

## 5. Questions for the owner

Numbered, each with options; the recommendation is first.

1. **Which vendor first?**
   - a. AMD-Vi (recommended): the reference machine, the #4719 measurement and the display coupling are all AMD.
   - b. Intel VT-d first, on the X1.
   - c. Both in one design round, AMD built first.
2. **What does round 1 switch on?**
   - a. Pass-through only (recommended): the IOMMU is on, every device keeps a one-to-one mapping, the fault log and the rIOMMU handshake work. No driver changes. Smallest risk, proves the hardware part.
   - b. Pass-through plus translation for one driver.
   - c. Translation for all drivers at once.
3. **Which driver is translated first (round 2)?**
   - a. NVMe through `DMAResource` (recommended): one central path, already tied to the device, also serves the card reader disk; easy to test with file copies.
   - b. Wi-Fi through compat `bus_dma`: one file covers all FreeBSD-compat network drivers.
   - c. HD Audio: small, but direct `get_memory_map` calls.
   - d. The GPU: biggest gain for safety, but touches the fixed GART contract.
4. **Shape of the DMA mapping interface.**
   - a. A small vendor-neutral kernel module (`module_info`, `status_t`, map/unmap for a device), with `DMAResource` and compat `bus_dma` built on it (recommended). Like FreeBSD's `busdma_iommu`. Drivers already on those paths change nothing. Later ARM64 and RISC-V plug in under the same calls.
   - b. Only extend `DMAResource`. Drivers outside `IORequest` (USB, HDA, GPU, Wi-Fi) stay in pass-through for good.
   - c. Copy the Linux shape (`dma_map_*` everywhere). Not the Haiku way.
5. **Where does the switch live?**
   - a. A kernel settings file (`kernel/drivers/iommu`, like `radeon_hd`) plus a safe-mode boot-menu item "Disable IOMMU" (recommended). Off is always one key in the boot menu away.
   - b. Also a Settings page toggle (under System, locked, takes effect at restart).
   - c. Only the boot menu.
6. **On by default on the release-supported GPU, and when?**
   - a. Opt-in first; default on (pass-through) on the reference machine only after it passes the same "From opt-in to default" test as the GPU stages (recommended).
   - b. Default on from round 1 on the reference machine.
   - c. Stays opt-in everywhere.
7. **Interrupt remapping.**
   - a. A later, separate round (recommended): not needed on this machine for pass-through, and a mistake loses interrupts.
   - b. In round 1.
8. **Linux reference capture first.** (When asked, the 30 Nov dmesg had not been found; it was found later and is from the `amd_iommu=off` boot, see section 2.)
   - a. One Linux live boot on the reference machine before any code: `acpidump` (IVRS), `dmesg`, and an mmiotrace of the IOMMU start, with and without `iommu=pt` (recommended; the AGENTS.md hardware rule asks for it).
   - b. Read the IVRS from R5 itself on the next stick, without Linux.
   - c. You still have the round-7 files somewhere (say where).

## 6. The owner's answers

Asked and answered on 7 Dec 2026, in three rounds of the question dialog.

| # | Question | Answer |
|---|---|---|
| 1 | Vendor first | **Design for both, build AMD first** (option c). The interface and the module layout cover AMD-Vi and VT-d; only the AMD-Vi module is built now. |
| 2 | Round 1 scope | **Pass-through only** (option a), and **an issue for every driver that has to move to translation**. |
| 3 | First translated driver | **Wi-Fi through compat `bus_dma`** (option b), not the recommended NVMe. One file then covers all FreeBSD-compat network and Wi-Fi drivers. |
| 4 | DMA interface | **A small vendor-neutral kernel module** (option a, recommended): `module_info`, `status_t`, map and unmap for a device; `DMAResource` and compat `bus_dma` are built on it. |
| 5 | Where the switch lives | **Boot menu only** (option c). No Settings page. See 5a. |
| 5a | Follow-up: opt-in period | **During opt-in, a kernel settings line may turn it on**, so it does not have to be chosen at every boot. After it becomes the default, the switch is the boot menu only ("Disable IOMMU" safe-mode item). |
| 6 | Default on the release-supported GPU | **Opt-in first; default on (pass-through) on the reference machine only after it passes "From opt-in to default"** (option a, recommended). |
| 7 | Interrupt remapping | **A later, separate round** (option a, recommended). |
| 8 | Linux reference | **A new Linux live boot first** (option a, recommended): `acpidump` (IVRS), `dmesg`, and an mmiotrace of the IOMMU start, with and without `iommu=pt`, before any code. |
| 8a | Follow-up: when to open the driver issues | **At round 1**, when the module exists. Until then the list lives in this document. |

### What this means for round 1 (not started; waits for "bouw het")

1. Linux live boot on the reference machine: IVRS bytes, dmesg, mmiotrace of the AMD-Vi start (normal and `iommu=pt`). Decode the IVRS: units, MMIO base, device ranges, IVMD ranges.
2. Compare the whole R5 path against that trace, as the hardware rule asks, then write the AMD-Vi module in `distro/kernel`: IVRS walk, device table with every device in pass-through, IVMD ranges mapped, command buffer and invalidation, event log to syslog, clean stop at shutdown. Vendor-neutral DMA module header from day one, with only the pass-through path behind it.
3. Off unless a kernel settings line turns it on; a "Disable IOMMU" boot-menu item always wins.
4. One stick that checks: the IOMMU on, no faults in the event log, NVMe, USB, Wi-Fi, sound and the card reader working, the panel and HDMI (the rIOMMU handshake changes display programming, #4719), restart and power off clean.
5. Open one issue per driver that must move to translation, linked to #4719, with Wi-Fi marked first: GPU (`radeon_hd`/`r5gpu`), NVMe and `mmc_disk` (`DMAResource`), SATA (`ahci`), USB (`xhci` + stack), HD Audio (`hda`), Wi-Fi and network (compat `bus_dma`), card reader controller (`rtsx`).

### The shared DMA mapping layer (owner, 7 Dec 2026)

Today drivers get DMA addresses three ways and no shared layer covers them (section 1). The owner asked: "We're going to build that, right? (and put it in R5Book)". **Yes.** The plan:

- **One shared kernel DMA mapping layer, in the Haiku shape.** A kernel module, `generic/dma/v1` with `dma_module_info` (answer 10; `status_t`, C calls), vendor-neutral, the same module as answer 4. It turns "this memory, for this device" into the address the device must use, and takes that address back when the transfer is done.
- **Without an IOMMU, or in pass-through, it returns the physical address**, exactly as today. With translation on for that device, it returns a device address from the IOMMU.
- **A driver keeps its API.** The layer sits under the existing paths, so round 1 does not rewrite drivers:
  - `DMAResource` already knows its `device_node`; its `TranslateNext` gets its vectors from the layer. NVMe and `mmc_disk` follow without changes.
  - compat `bus_dma` already knows its `device_t`; `bus_dmamap_load` and `bus_dmamem_alloc` get their addresses from the layer instead of `vtophys()`. All FreeBSD-compat network and Wi-Fi drivers follow without changes.
  - `get_memory_map()` and `get_memory_map_etc()` **stay as they are** (answer 9 below). They do not know which device the address is for, and they are also used for things that are not DMA, so they keep returning physical addresses. Drivers that call them directly for DMA (GPU, USB, HD Audio, SATA, the card reader controller) get a **new call that takes the device as well**, and move to it one at a time, each with its own issue. Until a driver has moved, its device stays in pass-through, which keeps it working with the IOMMU on.
- **R5Book page for driver developers:** "DMA for drivers", with the driver pages, not a Kit (owner, 7 Dec 2026, answer 10). Be Book layout: overview, the calls with their arguments and `status_t` results, "without an IOMMU you get the physical address", how to move a driver from `get_memory_map()`, and what pass-through means. Linked from `index.html` and `class-index.html`. The call is also described in `docs/KERNEL.md`.
- **Rounds:**
  - **Round 1** (with the AMD-Vi pass-through module): the layer's header and module, the pass-through path only (it returns physical addresses), `DMAResource` and compat `bus_dma` routed through it, the new device-aware call, and the R5Book page. With every device in pass-through, nothing a user sees changes; the boot checks of round 1 prove the routing did not break NVMe, the card reader, Wi-Fi or network.
  - **Round 2:** translation behind the same calls, switched on first for Wi-Fi (answer 3).
  - **Later rounds:** each direct `get_memory_map()` driver moves to the new call, one issue each (answer 8a), the GPU last because of the GART contract.

| # | Question | Answer |
|---|---|---|
| 9 | How do drivers that call `get_memory_map()` directly join the layer? | **A new call that takes the device** (recommended). `get_memory_map()` keeps returning physical addresses; those drivers stay in pass-through until each moves, one issue per driver. |
| 10 | The layer's name (owner, after #4964) | **Kernel module `generic/dma/v1`**, struct `dma_module_info` with `map_buffer()`, `unmap_buffer()` and the other calls, fetched with `get_module()`, the way `pci_module_info` works. The R5Book page is "DMA for drivers" among the driver pages, not a Kit page. |

Not decided yet, for later rounds: when the GPU moves to translation (it changes the fixed GART contract), and the VT-d build on the X1.

## 7. The Linux reference capture (answer 8)

Prepared on 7 Dec 2026, not run yet. One session on the reference machine with the Arch Linux live stick, three short boots, one script per boot. No R5 code is written before the folder it produces is complete.

### What it captures, and why

What section 2 lists as not known, and what round 1 step 1 needs:

| Item in `status.txt` | What | Needed for |
|---|---|---|
| `ivrs-raw`, `ivrs-decoded` | The raw IVRS from `/sys/firmware/acpi/tables/IVRS`, a hex dump, and the decode by `ivrs-decode.py`: every IVHD (type, IOMMU device, capability offset, MMIO base, EFR image), every device entry (select, range, alias, special IOAPIC and HPET, ACPI HID), every IVMD range | The IVRS walk, the device table, the IVMD ranges mapped one to one |
| `dmesg` | Full dmesg and the IOMMU lines; checks the default domain type of the boot | Linux's view of the start, faults at start |
| `event-log` | Count of `IO_PAGE_FAULT` / event lines | Which devices fault (data, not a failure) |
| `pci-config` | Config space of the IOMMU function (`1022:1631`, class 0806) with its capability (register base as the hardware reports it) | Finding the unit the Haiku way, through the PCI bus manager |
| `sysfs-iommu` | Linux's `cap` and `features` per unit | Cross-check of the extended feature register |
| `mmio` | The IOMMU registers read through `/dev/mem` at the IVRS base: device table base, command buffer and event log (base, head, tail), control, status, exclusion range, extended features 1 and 2, PPR and GA log | The end state Linux programs; in the `off` boot, the state the firmware hands over |
| `debugfs` | `/sys/kernel/debug/iommu/amd`, with the device table entry per PCI device, only if the kernel has `CONFIG_AMD_IOMMU_DEBUGFS` (else SKIP) | Device table entries as Linux wrote them |
| `groups` | `/sys/kernel/iommu_groups`: group, domain type, device, id, class, driver | Which device uses which domain type |
| `iomem` | `/proc/iomem` and the IOMMU interrupts | The reserved MMIO range, the event interrupt |
| `dcn-riommu` | `DCHVM_RIOMMU_CTRL0` and `STAT0`, read as on 30 Nov | The display coupling (#4719), now also for pass-through |
| `dcn-state` | The whole display state with the 30 Nov `state-dump.py` (SKIP if it is not on the stick) | The 72-register comparison, now with a pass-through column |

**Three boots, and why the third.** `translated` is the Arch default. `pt` is what R5 round 1 does. `off` is needed although 30 Nov already had an `amd_iommu=off` boot: that boot did not read the IOMMU registers. With `amd_iommu=off` Linux never touches the unit, so the `mmio` item of that boot is the state the firmware leaves, which is what R5 meets at start (section 4, risk 4: "not measured").

**No mmiotrace of the IOMMU start.** mmiotrace only records mappings made after it is turned on. The AMD IOMMU driver is built into the kernel and starts long before a shell exists, and it cannot be unloaded and loaded again. So the start cannot be traced from a live boot. In its place: the registers Linux leaves (`translated`, `pt`), the state before any OS driver (`off`), and the order of the writes from the AMD IOMMU specification (document 48882) and the Linux source, read only. `iomem=relaxed` is on every boot line because Linux claims the IOMMU's MMIO range when it uses it, and the Arch kernel then refuses `/dev/mem` reads of it.

Everything is read only towards the hardware: files in `/sys` and `/proc`, `/dev/mem` reads, two `resource5` reads. The `debugfs` item writes only a device number into debugfs to select which entry it prints.

### What is needed

- **One stick.** The Arch Linux ISO, as on 30 Nov (`archlinux-2026.11.01-x86_64.iso`, kernel 7.2.11, from `archive.archlinux.org`, sha256 checked), with a 512 MB FAT32 partition `R5TRACE` after it that holds `iommu.sh`, `ivrs-decode.py`, and, from `generated/hdmi-logs/round-7-linux/`, `state-dump.py` and `regs-state.txt`. `scripts/hw-trace/make-trace-stick.sh` builds that image in WSL (it adds the partition in a free MBR slot and leaves the ISO's own partitions alone); `scripts/write-stick.py` writes it. No extra boot entry is needed: the parameter is typed at the boot menu. Written on 7 Dec 2026 to the SanDisk stick, read-back hash matched.
- **Or a separate data stick**, any USB stick, FAT32, label `R5TRACE`, filled with `py scripts/hw-trace/iommu-check.py --prepare E:\`. Windows reads that one back directly.
- Secure Boot off, as on 30 Nov. The panel only; no HDMI monitor needed.
- **Setting the boot parameter.** In the Arch boot menu, keep the first entry selected, press `e`, then `End`, type a space and the parameter, and press `Enter`.

### Stick card

Stick in. Power off fully between boots (no restart). Start each boot with `F9` and pick the Arch stick.

**Boot 1 — Translated**

1. `e` `End`, type: ` iomem=relaxed`, `Enter`
2. `mount -L R5TRACE /mnt`
3. `bash /mnt/iommu.sh`
4. Photo of the last lines (PASS / FAIL list)
5. `poweroff`

**Boot 2 — Pass-through**

1. `e` `End`, type: ` iommu=pt iomem=relaxed`, `Enter`
2. `mount -L R5TRACE /mnt`
3. `bash /mnt/iommu.sh`
4. Photo of the last lines
5. `poweroff`

**Boot 3 — Off**

1. `e` `End`, type: ` amd_iommu=off iomem=relaxed`, `Enter`
2. `mount -L R5TRACE /mnt`
3. `bash /mnt/iommu.sh`
4. Photo of the last lines
5. `poweroff`

In boot 3, `sysfs-iommu` and `groups` say SKIP: expected. Each boot writes `iommu/<mode>/` on the data stick; a second run of the same boot writes `<mode>-HHMMSS` and keeps the first.

**Back on the pc.** Windows gives the R5TRACE partition on the ISO stick no drive letter: copy it raw (elevated, read only) and take the `iommu` folder out with `mcopy` in WSL, as on 30 Nov. With a separate data stick it is simply `E:\iommu`. Then:
`py scripts/hw-trace/iommu-check.py E:\iommu`
It lists, per boot, the FAIL and missing files, a boot line without `iomem=relaxed`, the wrong domain type, `IommuEn` 0 while Linux has the IOMMU on, and an IVRS that differs between boots; it ends with `complete` or the count of what is missing. Then copy the folder to `generated/iommu-linux/` in the main checkout (local, not in git). The comparison of the whole R5 path against it is round 1 step 1.

### Not tested

The scripts have not run on the reference machine. Tested on 7 Dec: `bash -n`, a run in WSL without IVRS or GPU (every item FAIL or SKIP, no hang, the folder and `status.txt` are written), `ivrs-decode.py` on a hand-made table, and `iommu-check.py` on that WSL folder. Whether the Arch kernel has `CONFIG_AMD_IOMMU_DEBUGFS`, and whether `/dev/mem` reads of the claimed range work with `iomem=relaxed`, shows only on the machine (`kconfig.txt` and the `mmio` item say which).
