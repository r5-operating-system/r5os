# IOMMU for R5: research and the owner's choices

Issue [#4719](https://github.com/r5-operating-system/r5os/issues/4719). Research round, 7 Dec 2026. **Built since:** AMD-Vi, pass-through and translation per device, opt-in (#5001 and rounds 2 and 3, 8 and 9 Dec 2026; `docs/KERNEL.md`, "DMA mapping and the IOMMU"). Intel VT-d is not.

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

### Result (7 Dec 2026)

All three boots ran, `iommu-check.py` said `complete`. The data is in `generated/iommu-linux/iommu/{translated,pt,off}` (local, not in git). Section 8 compares the R5 path against it.

### Not tested (before the capture)

The scripts have not run on the reference machine. Tested on 7 Dec: `bash -n`, a run in WSL without IVRS or GPU (every item FAIL or SKIP, no hang, the folder and `status.txt` are written), `ivrs-decode.py` on a hand-made table, and `iommu-check.py` on that WSL folder. Whether the Arch kernel has `CONFIG_AMD_IOMMU_DEBUGFS`, and whether `/dev/mem` reads of the claimed range work with `iomem=relaxed`, shows only on the machine (`kconfig.txt` and the `mmio` item say which).

## 8. Round 1 step 2: the whole diff (7 Dec 2026)

The R5 AMD-Vi start compared against the Linux capture of section 7, register by register, as `docs/HARDWARE-BRINGUP.md` asks. There was no R5 IOMMU code before this round, so every line below is something the new module must do. Each row says what the firmware left (`off` boot), what Linux programmed (`pt` boot, and `translated` where it differs), what R5 round 1 does, and whether that is the same or a deliberate difference. The start itself cannot be traced (section 7), so the order comes from the AMD IOMMU specification (document 48882) and the Linux v7.2 source (`drivers/iommu/amd/init.c`, `amd_iommu_types.h`), read only. Register values are from `mmio-0.txt`, the IVRS from `ivrs-decoded.txt`.

### 8.1 The table (IVRS)

| Item | Capture | R5 round 1 | Same? |
|---|---|---|---|
| IVRS header | 420 bytes, rev 2, `HPQOEM 8A31`, identical in all three boots | Read with `acpi_module_info::get_table("IVRS")` and ACPICA's `ACPI_TABLE_IVRS` structures; length checked (ACPICA checked the checksum when it installed the table); rev 1 and 2 accepted | Same |
| IVinfo `0x00203043` | EFRSup 1, DMA remap opt-in 1, GVA size 2, PA size 48, VA size 64 | Logged. EFRSup selects the IVHD EFR image (below). The opt-in bit asks the OS to turn DMA remapping on early; in pass-through there is nothing to protect yet, so it is only logged | Same (Linux does not act on the opt-in bit for an internal-only machine) |
| IVHD blocks | 10h, 11h and 40h, all for device 00:00.2, capability 0x40, segment 0, base `0xfdf00000`, unit id 0, flags `0xb0` | **One** unit. Like Linux (`get_highest_supported_ivhd_type`), R5 uses the highest type it understands for each IOMMU device id: 40h. The 10h and 11h blocks are the same unit described for older readers and are skipped | Same |
| IVHD flags `0xb0` | IotlbSup 1, Coherent 1, PPRSup 1; HtTunEn, PassPW, ResPassPW, Isoc 0 | Copied into Control (8.2) the way Linux does | Same |
| EFR `0x206d73ef22254ade`, EFR2 0 | dmesg: "Using global IVHD EFR"; the MMIO register at 0x30 reads the same value | EFR from the IVHD (IVinfo EFRSup 1), checked against MMIO 0x30; a mismatch is logged and the AND of both is used. Bits used in round 1: IASup (bit 6, `INVALIDATE_IOMMU_ALL`), GTSup (bit 4). Logged: PPRSup, XTSup, NXSup, GASup, PCSup | Same |
| Device range | `00:01.0`–`ff:1f.6`, DTE setting 0 | Every device id in the range gets a pass-through entry (8.3) | Deliberate difference: Linux `iommu=pt` gives a pass-through entry only to devices it probes (31 here) and blocks the other ids in the range. R5 has no per-device probe in round 1, so the whole range is open. Same result for every device that exists |
| Alias range | `ff:00.0`–`ff:1f.7` → `00:14.5`, DTE 0 | Ids `0xff00`–`0xffff` and the alias target `0x00a5` get the same pass-through entry. `0xffff` (`ff:1f.7`) is only in the alias range, not in the first range: R5 covers it | Same |
| Special HPET 0 | source `00:14.0`, DTE 0 | Recorded; only used for interrupt remapping | Same (no IR in round 1, answer 7) |
| Special IOAPIC 33 | source `00:14.0` (`0x00a0`), DTE `0xd7` | Interrupt bits of `0xd7` written into the entry of `0x00a0` (8.3) | Same |
| Special IOAPIC 34 | source `00:00.1` (`0x0001`), DTE 0 | `0x0001` is outside every range; its entry stays blocked for DMA, interrupts pass (IV 0) | Same |
| ACPI HID `AMDI0020` FUR0–3 | at `00:14.5` (`0x00a5`), DTE `0x40` | Lint0Pass written into the entry of `0x00a5`; the device is in the range, so it is pass-through | Same. Note: Linux prints `rdevid:0xa0` for these four entries while the raw entry holds `0x00a5`. Both ids are pass-through in R5, so this has no effect in round 1; it needs a look before a UART is translated |
| IVMD | none | IVMD types 20h, 21h and 22h are parsed and logged. In pass-through every device already reaches all memory one to one, so an IVMD range needs no entry of its own; round 2 maps them for translated devices. An IVMD exclusion range is logged and not programmed | Same for this machine (no IVMD). Linux programs nothing either |
| ids `0x0000`–`0x0007` | not in any IVHD entry | Blocked for DMA (V 1, TV 1, IR 0, IW 0), like Linux `init_device_table_dma` | Same |

### 8.2 Registers, in the order R5 writes them

Bit names are from the AMD IOMMU specification; "RMW" is a 64-bit read, change of one bit, 64-bit write, as Linux `iommu_feature_enable/disable` does.

| Step | Register (offset) | Firmware left (`off`) | Linux `pt` end state | R5 round 1 | Same? |
|---|---|---|---|---|---|
| 0 | Control (0x18) read | `0x0000220000000400`: Coherent 1, bits 41 and 45 set by firmware, **IommuEn 0** | — | Read and logged. If IommuEn is 1 (pre-boot DMA protection or a previous kernel), logged as "firmware left the IOMMU on" and taken over by step 1, like Linux outside kdump | Same |
| 0 | Device table base (0x00) read | `0xb3b351ff`: base `0xb3b35000`, size 2 MiB | — | Read and logged, kept to put back if the start fails. That memory is ordinary RAM in the memory map (`b2920000-c5f7efff : System RAM`), so R5 never uses it and must replace the base before IommuEn | Same as Linux (it overwrites it) |
| 0 | IVHD register base | `0xfdf00000` | — | Refused (`B_BAD_DATA`, nothing mapped) when it is 0, not 16 KiB aligned, or above 52 bits (PR #5001 review, F5) | Linux trusts the IVHD |
| 1 | Control: CmdBufEn, EventIntEn, EventLogEn, GALogEn, GAIntEn, PPRLogEn, PprIntEn, IommuEn, IRTCacheDis cleared, one RMW each in this order | — | — | Same sequence (Linux `iommu_disable`) | Same |
| 1a | Control: PPREn, GAEn, GAMEn, SmiFEn, SmiFLogEn, XTEn, IntCapXTEn cleared, and GTEn when the unit has no GT | all 0 | Linux does not clear them; it sets the ones it uses in `early_enable_iommu()` (rows 8 and 12) | Cleared, one RMW each: R5 sets up none of these, so a bit the firmware left on would point the unit at a log or interrupt format R5 did not prepare (PR #5001 review, F5) | All 0 on this machine, so Control after the start is unchanged |
| 2 | Control: HtTunEn, PassPW, ResPassPW, Isoc from the IVHD flags (all 0 here), Coherent 1, InvTimeOut 4 (1 s) | Coherent 1, InvTimeOut 0 | Coherent 1, InvTimeOut 4 | Same (Linux `iommu_init_flags`, `CTRL_INV_TO_1S`) | Same |
| 3 | Device table base (0x00) | `0xb3b351ff` | `0x010001ff`: base `0x1000000`, size field `0x1ff` = 2 MiB, below 4 GiB | A new 2 MiB contiguous table below 4 GiB, size field `0x1ff`, one 64-bit write | Same (address differs, layout the same) |
| 4 | Command buffer base (0x08) | `0x0800000000000000` (length 8, base 0) | `0x09000001002e8000`: length 9 = 512 entries, 8 KiB | New 8 KiB buffer, length 9 | Same |
| 4 | Command head (0x2000), tail (0x2008), then CmdBufEn | 0, 0 | head = tail = `0x210` (33 commands sent by capture time) | CmdBufEn off, head 0, tail 0 (32-bit writes), CmdBufEn on (Linux `amd_iommu_reset_cmd_buffer`) | Same. R5 sends 2 commands (8.4), so its head and tail read `0x20` |
| 5 | Event log base (0x10), head (0x2010), tail (0x2018), EventLogEn | `0x08…`, 0, 0 | `0x09000001014ea000`: 512 entries, 8 KiB; head = tail = 0 | New 8 KiB log, length 9, head 0, tail 0; a stale EventOverflow in Status (bit 0, write 1 to clear) is cleared and logged; EventLogEn on | Same; the overflow clear is extra (PR #5001 review, F5) |
| 6 | Exclusion base and limit (0x20, 0x28) | 0, 0 | 0, 0 (not written) | Not written; read back, and if ExEn is set without an IVMD asking for it, it is cleared and logged | Same for this machine |
| 7 | Control GTEn (bit 16) | 0 | 1 (EFR GTSup) | 1 when GTSup, like Linux `iommu_enable_gt`. No entry uses guest tables, so it changes nothing for a device | Same |
| 8 | Control GAEn, GAMEn (vAPIC), XTEn, IntCapXTEn | 0 | GAEn 1, GAMEn 1, XTEn 1, IntCapXTEn 1 | Left 0 | **Deliberate difference**: interrupt remapping, x2APIC remapping and guest vAPIC are the later round (answer 7) |
| 9 | Control IommuEn (bit 0) | 0 | 1 | 1 | Same |
| 10 | Invalidation | — | `INVALIDATE_IOMMU_ALL` + `COMPLETION_WAIT` (Linux `amd_iommu_flush_all`, EFR IASup 1) | Same two commands (8.4). A unit without IASup gets `INVALIDATE_DEVTAB_ENTRY` for every id and `INVALIDATE_IOMMU_PAGES` for domain 1, each batch ended by a completion wait | Same |
| 11 | Event interrupt | — | EventIntEn 1, delivered through IntCapXT ("IOMMU-MSI … AMD-Vi0-Evt" in `/proc/interrupts`, 0 interrupts) | EventIntEn 0; a kernel daemon reads the event log once a second and at shutdown | **Deliberate difference**: Linux's event interrupt uses the x2APIC interrupt capability (IntCapXTEn), which belongs to the interrupt-remapping round. Owner question 2 below |
| 12 | PPR log (0x38) and PPRLogEn, PprIntEn, PPREn | `0x08…`, 0 | `0x09000001014ec000`, all three 1 | Left off | **Deliberate difference**: R5 turns on PRI in no device, so no device can send a page request. Linux enables it for SVA on the GPU |
| 13 | GA log (0xe0, 0xe8), GALogEn, GAIntEn | `0x08…`, 0 | base `0x080000010323e000`, both 1 | Left off | **Deliberate difference**: guest vAPIC, interrupt-remapping round |
| — | Performance counters (MMIO 0x40000 on, `fdf00000-fdf7ffff` claimed by Linux) | — | used by perf | R5 maps only 0x0000–0x3fff | **Deliberate difference**: not needed |
| — | PCI config of 00:00.2 | cap header `0x190b640f` at 0x40, base `0xfdf00001` at 0x44; identical in all boots | not written | Not read or written: everything R5 needs is in the IVHD and in MMIO | Deliberate (Linux reads the cap header for NpCache, which is 0 here and does not matter in pass-through) |
| — | Status (0x2020) after the start | 0 | `0x198`: EventLogRun, CmdBufRun, PprLogRun, GALogRun | Expected `0x18`: EventLogRun, CmdBufRun | Follows from rows 12 and 13 |

So the Control value R5 must read back after its start is `0x0000220000011485` (IommuEn, EventLogEn, InvTimeOut 4, Coherent, CmdBufEn, GTEn, and the firmware's bits 41 and 45). Linux's `0x000c22003203f48d` has, on top of that, EventIntEn, PPRLogEn, PprIntEn, PPREn, GAEn, GAMEn, GALogEn, GAIntEn, XTEn and IntCapXTEn: exactly rows 8, 11, 12 and 13.

### 8.3 Device table entries (256 bits each)

Field positions from the specification and Linux `amd_iommu_types.h` (`DEV_ENTRY_*`).

| Entry | V (0) | TV (1) | Mode (11:9) | IR (61) | IW (62) | DomainID (79:64) | IV (128) | Interrupt bits (184–191, 105:104) |
|---|---|---|---|---|---|---|---|---|
| Linux, identity domain (`set_dte_entry`, no SNP) | 1 | 1 | 0 | 1 | 1 | identity domain id | 1 (IR on) | from the IVHD DTE setting |
| R5, every id in an IVHD range or alias range, and the alias target | 1 | 1 | 0 | 1 | 1 | 1 | **0** | from the IVHD DTE setting |
| Linux and R5, ids in no IVHD entry | 1 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |

Mode 0 with TV 1 means "no translation, access by IR and IW": the device address is the physical address. IV 0 means interrupts pass unchanged, which is what R5 does today without an IOMMU. The IVHD DTE setting byte maps as INITPass → bit 184, EIntPass → 185, NMIPass → 186, SysMgt → 105:104, Lint0Pass → 190, Lint1Pass → 191 (Linux `set_dev_entry_from_acpi`); with IV 0 they have no effect, R5 writes them so the table matches the firmware's request. Linux also enables ATS, PASID and PRI on the GPU (it is in the identity domain because it supports PASID, `amd_iommu_def_domain_type`; in the `translated` boot `04:00.0` is still `identity`). R5 enables none of these in a device, so the I bit (96) stays 0.

The whole table is written before IommuEn, and the hardware has no entry cached from the firmware once `INVALIDATE_IOMMU_ALL` completed. Linux instead writes entries as devices attach and invalidates each one (the rest of its 33 commands).

### 8.4 Commands

| Command | Opcode | Fields R5 sets | Linux |
|---|---|---|---|
| `INVALIDATE_IOMMU_ALL` | 0x08 | none | same (`build_inv_all`) |
| `COMPLETION_WAIT` | 0x01 | S 1, store address (8-byte aligned, physical), store data = a counter; I 0, F 0 | same (`build_completion_wait`); Linux waits up to about 2 s, R5 waits 1 s and then stops the start |
| `INVALIDATE_DEVTAB_ENTRY` | 0x02 | device id | only without IASup |
| `INVALIDATE_IOMMU_PAGES` | 0x03 | domain 1, S 1, address `0x7ffffffffffff000` (all pages), PDE 1 | only without IASup |

A command is written at the tail, then the tail register is advanced (32-bit write). A full buffer (next tail = head) is waited out with the same 1 s limit.

### 8.5 The event log

Each 16-byte entry: event code in bits 63:60 of the first quadword, device id in bits 15:0, the address in the second quadword. R5 prints the code by name (ILLEGAL_DEV_TABLE_ENTRY, IO_PAGE_FAULT, DEV_TAB_HARDWARE_ERROR, PAGE_TAB_HARDWARE_ERROR, ILLEGAL_COMMAND_ERROR, COMMAND_HARDWARE_ERROR, IOTLB_INV_TIMEOUT, INVALID_DEVICE_REQUEST), the device as bus:device.function, the address and the four raw words, then writes the head register. An overflow (Status bit 0) is cleared the way Linux `amd_iommu_restart_event_logging` does: EventLogEn off, write 1 to the overflow bit, EventLogEn on. Linux saw no events in any boot (`event-log` 0, interrupt count 0).

### 8.6 Stop at shutdown

Linux sets `x86_platform.iommu_shutdown = disable_iommus`, which runs `iommu_disable` (step 1 above) after every device driver has been shut down. R5 registers an R5 shutdown hook (`r5_shutdown.h`) when the start succeeds. Hooks run newest first, and the IOMMU starts before the graphics driver and the card reader register theirs, so the IOMMU stop runs after the GPU stop hook (`docs/GRAPHICS.md`, "GFX9 stop at shutdown"), whose order is not touched. The hook reads the event log one last time, then runs the same disable sequence as step 1. Like Linux it leaves the table base registers as they are.

### 8.7 The display (rIOMMU)

With IommuEn 1, the display's rIOMMU reports active in both Linux boots that had the IOMMU on: `DCHVM_RIOMMU_CTRL0 0x2`, `STAT0 0x3`, also in `pt`; in `off` both are 0. So even pass-through changes the display path (#4719). R5's Display Core takes the HostVM path only when `is_hvm_enabled` is set (`distro/display/amd/dm/r5_amd_display.c:259`), which this round does not change (AGENTS.md: no Display Core changes). The IOMMU starts before the graphics driver, as in Linux, so Display Core never sees the rIOMMU change under it. Whether the panel and HDMI stay right with the rIOMMU active is a stick check, not something the code can prove.

### 8.8 Differences that remain, all deliberate

1. Interrupt remapping, x2APIC remapping, IntCapXT and guest vAPIC (Control bits 17, 25, 28, 29, 50, 51; IV 0 in every entry): the later round (answer 7).
2. The event log is polled once a second, not interrupt-driven (follows from 1).
3. PPR log off; no ATS, PASID or PRI in any device.
4. Every id in the IVHD ranges is pass-through, not only the devices that exist.
5. No performance counters, no PCI config access.

Nothing else differs. Each one is also named in the module source where it applies.

### 8.9 The owner's answers for round 1 step 2 (7 Dec 2026)

| # | Question | Answer |
|---|---|---|
| 11 | The settings line that turns it on during opt-in | **`iommu true` in the kernel settings file** (`/boot/system/settings/kernel/drivers/kernel`, next to the `acpi` and `smp` lines; correction 8 Dec: the boot loader reads that file, not `/boot/system/settings/kernel/drivers/kernel`, which the first text named and which does nothing). "Disable IOMMU" in the boot menu always wins. When it becomes the default, the line goes and only the boot menu stays (answer 5a). |
| 12 | Event log | **Polled once a second** by a kernel daemon, and once more at shutdown (row 11 of 8.2). |
| 13 | Ids in no IVRS entry | **Blocked for DMA, like Linux** (8.3, last row). |
| 14 | GT and the PPR log | **GTEn on like Linux, PPR log off** (rows 7 and 12 of 8.2). |

### 8.10 Where the DMA layer meets the drivers in round 1

- `DMAResource` gets a new `Init()` that also takes the device node; `Init(device_node*, …)` uses it too. **NVMe** called the restrictions-only `Init()`, so `nvme_disk` now passes its node (one line). **mmc_disk** already passed its node. `usb_disk`, `virtio_block` and `ram_disk` pass no node and stay on physical addresses: for USB the DMA is done by the xHCI controller, which is one of the direct `get_memory_map()` drivers with their own issues.
- In round 1 `DMAResource` sends every vec through `map_physical()` and checks that the device address equals the physical address. The vecs of a `DMABuffer` stay physical, because `IOOperation` copies bounce buffers by their physical address; round 2 keeps the device addresses next to them before any device behind a `DMAResource` is translated. Until then a translated device is refused with an error, not given a wrong address.
- compat `bus_dma`: `bus_get_dma_tag(dev)` returns a root tag that names the PCI function when that function sits behind an IOMMU (NULL otherwise, as before), so every tag below it knows its device. The segments a driver gets are device addresses from `map_physical()` (they are only ever given to the device; bounce copies use virtual addresses), and `bus_dmamap_unload()` gives them back.

## 9. Round 2: translation, Wi-Fi first (8 Dec 2026)

Owner's answer 3: the first translated driver is Wi-Fi through compat `bus_dma`. Owner's answer 7: interrupt remapping stays a later round. The GPU moves last (GART contract). Written while the owner was away; the four choices in 9.1 were made by this round and are marked **lead to confirm**.

### 9.1 Choices (lead to confirm)

| # | Question | Chosen | Why |
|---|---|---|---|
| 15 | How translation is turned on | A second line in the kernel settings file, next to `iommu true`: `iommu_translate mt7922wifi`. The value is a comma-separated list of driver names (`iommu_translate mt7922wifi,ipro1000`); the kernel's settings reader returns only the first value of a line, so no spaces. Without the line nothing changes from round 1. "Disable IOMMU" and Safe mode still keep the whole IOMMU off. | A class rule ("all network") would also catch compat drivers that still hand out `vtophys()` addresses (`pcnet`, #5076). A driver name is exact, and the person testing types the driver they test. A PCI address list was the alternative; it differs per machine and per slot. |
| 16 | Who may be translated | Only a device whose DMA path calls the new `request_translation()` of `generic/dma/v1`, which promises that every address comes from the layer. Today that is compat `bus_dma` (in `_root_tag_create()`). `DMAResource` and every direct `get_memory_map()` driver never ask, so they stay in pass-through even if their driver is named. | Naming a driver that bypasses the layer would otherwise break its device (section 4, risk 1). |
| 17 | Lazy or strict invalidation | **Strict.** Every unmap clears the entries, sends `INVALIDATE_IOMMU_PAGES` for the range and waits for `COMPLETION_WAIT` before the range can be handed out again. Every map is invalidated too (see 9.3). | Linux's capture runs lazy (`DMA-FQ`, section 7; `CONFIG_IOMMU_DEFAULT_DMA_LAZY=y`). Lazy keeps a window in which a device can still reach a buffer after it was given back; strict has none. The first translated round is about protection and finding faults, not speed: the Wi-Fi driver maps its rings and buffers once at start, so the cost is near zero for it. Lazy can come with the speed work. |
| 18 | Device address space | Per device, `[1 MiB, 2 GiB)`, a run aligned to its size rounded up to a power of two pages, the page offset kept. | Below 4 GiB for 32-bit devices (the Wi-Fi rings ask for that), far from the MSI window `0xfee00000` and the HyperTransport range, page 0 never handed out. Size alignment keeps every boundary the physical run kept, so `bus_dma` boundaries hold without a new argument. |

### 9.2 What Linux does for the Wi-Fi (translated boot of section 7)

`groups.tsv`: `0000:01:00.0` (`14c3:7961`, class `0x028000`, driver `mt7921e`) is alone in IOMMU group 10, type `DMA-FQ`: translated, lazy. No `IO_PAGE_FAULT` in the boot. In the IVRS its id `0x0100` is inside the range `00:01.0`–`ff:1f.6`, not in an alias range, and no IVMD names it (the table has none). So the device has an entry of its own, which round 2 can switch without touching another id.

### 9.3 The translation path, against Linux (read only) and the specification

| Item | Linux (v7.2, `drivers/iommu/amd`) | R5 round 2 | Same? |
|---|---|---|---|
| Domain | One DMA domain per group, own domain id | One domain per translated requester, ids from 2 up (1 stays the pass-through domain) | Same |
| Page table | AMD v1 format | v1, 3 levels (39-bit device addresses), DTE mode 3. PDE: present, next level, IR, IW. PTE: present, next level 0, FC, IR always, IW when the device may write (`B_READ_DEVICE`) | Same format; Linux may grow levels on demand, R5's window never needs more than 3 |
| DTE | V, TV, mode, root, IR, IW, domain id (`set_dte_entry`) | Same bits; quadword 1 (domain id, interrupt bits kept) first, then quadword 0 in one 64-bit write | Same |
| After the DTE change | `INVALIDATE_DEVTAB_ENTRY`, then a domain flush | `INVALIDATE_DEVTAB_ENTRY` for the id and `INVALIDATE_IOMMU_PAGES` (all pages, PDE 1) for the new domain, each followed by `COMPLETION_WAIT` | Same |
| Unmap | Lazy flush queue | Strict (9.1, question 17): clear, `INVALIDATE_IOMMU_PAGES` for the smallest aligned block that holds the range (S 1, PDE 1), `COMPLETION_WAIT`, then free | **Deliberate difference** |
| Map | Flushes after a map only when the unit caches not-present entries (`NpCache` in the PCI capability) | Always flushes after a map | **Deliberate difference**: R5 reads no PCI config of the IOMMU (8.8); `NpCache` is 0 on the reference machine, so this only costs time |
| IVMD (unity) ranges | Mapped one to one into the domain of every device they name | Same, with the IVMD's read/write bits (an exclusion range: both); their device addresses are never handed out or unmapped | Same (the reference machine has none) |
| Aliases | The alias's DTE follows the group's domain | A requester with an alias, or one that other ids alias to, is refused and stays in pass-through | **Deliberate difference**: the shared entry would carry other devices with it. The Wi-Fi has no alias |
| IVHD without Coherent (QEMU's emulated unit sets HtTunEn, IotlbSup, PrefSup, not bit 5) | Control.Coherent follows the flag (`iommu_init_flags`), the unit starts, no cache flushes | Same as Linux. Round 1 refused such a unit, so `-device amd-iommu` in QEMU never started; the reference machine sets the flag (`0xb0`) and is unchanged | Same (round 1 differed) |
| Shutdown | Drivers' shutdown callbacks stop the devices, then `disable_iommus` | The shutdown hook clears the PCI bus-master bit of every translated device, then turns the unit off as in round 1 | **Deliberate difference**: R5 does not stop drivers at shutdown; without this, a device still running would write its device addresses as physical ones once IommuEn is 0 |

### 9.4 Fault log

An `IO_PAGE_FAULT` is now one line with the device, its state and the access:

`amd_vi: IO_PAGE_FAULT device 01:00.0 (translated, domain 2): write to address 0x...: not mapped; domain field 0x2, flags 0x..., [raw words]`

The state is `translated, domain N`, `pass-through` or `blocked` (an id the IVRS does not list). The reason comes from the event flags (bits 27:16): reserved bit, not allowed (PE), present, else not mapped; `write`/`read` from RW, `interrupt` and `translation request` from I and TR. Other events print as in round 1.

### 9.5 Where every Wi-Fi DMA address comes from

`grep` of `vtophys`, `pmap_kextract` and `get_memory_map` in `distro/network/wlan/mt7922wifi` and the compat layer (`distro/kernel/src/libs/compat`, Haiku's `src/libs/compat`): the driver has none. All its DMA memory comes from `mtk_dma_alloc()` (`mtk_dma.c`): `bus_dma_tag_create(bus_get_dma_tag(dev), 16, 0, BUS_SPACE_MAXADDR_32BIT, ...)`, `bus_dmamem_alloc()`, `bus_dmamap_load()` with one segment; the rings, the command buffer, the firmware buffer and the TX buffers are addressed as that one segment plus an offset (`mtk_mcu.c`, `mtk_tx.c`). So once its root tag is translated, every address it gives the card is a device address. The compat layer's own `vtophys()` (`malloc.cpp`) only feeds `_bus_load_buffer()`, whose result `_map_segments()` maps. `bus_dma` now also checks every translated address against the tag's low address, alignment and boundary, and fails the load instead of handing the card an address it cannot use.

Other compat network drivers that still call `vtophys()`: `pcnet` (DMA, #5076, must not be named) and `vmxnet3` (host cookies, not DMA).

### 9.6 Driver issues (answer 8a)

Opened 8 Dec 2026, each linked to #4719: GPU #5068 (last), NVMe fast path #5069, SATA and the SCSI bus manager #5070, USB with `usb_disk` #5071, HD Audio #5072, card reader #5073, virtio #5074, Hyper-V #5075, `pcnet` #5076, older drivers #5077.

### 9.7 QEMU (lead's run of 8 Dec, build w24)

With `iommu true` only, the unit started and e1000e worked in pass-through. With `iommu_translate ipro1000` the switch was logged, the link came up, but nothing was received and no fault was logged. QEMU 10.2.1 `hw/i386/amd_iommu.c`, read for the cause:

| Item | QEMU | R5 | Difference? |
|---|---|---|---|
| Region a device uses | `amdvi_switch_address_space()` turns the translating region on only when the property `dma-remap` is on (default **off**); `amdvi_inval_devtab_entry()` updates a device's mode only then | Sends `INVALIDATE_DEVTAB_ENTRY` after the switch | **The cause.** Without `dma-remap=on` the device stays on the identity region: our device addresses (from `0x100000`) were used as physical addresses, so the card read its rings from the wrong memory and wrote what it received there. No walk, so no fault. Not an R5 bug; the QEMU line must say `-device amd-iommu,dma-remap=on`. Such a run can also overwrite guest memory below 2 GiB |
| DTE checks | Reserved: quad 0 bits 6:2 and 63, quad 2 bits 53:52, quad 3 bits 14:0 and 53:48; a page-table root only when `dma-translation` is on | V, TV, mode 3, root 51:12, IR 61, IW 62; quad 2 only the interrupt pass bits 56–63 | None |
| Page walk | `PT_LEVEL_SHIFT(l) = 12 + 9l`, root from DTE 51:12, perms ANDed per level from bits 61/62, a leaf at next level 0 or 7, max address `2^39 - 1` for mode 3 | Same layout; PDEs carry IR and IW; leaves IR, IW by flag, FC | None |
| Interrupts | `amdvi_int_remap_msi()`: DTE quad 2 bit 0 (IV) 0 copies the MSI unchanged, whatever the mode; the `0xfee00000` window sits above the translating region with priority 1 | IV 0 | None |
| Event log | Written only when EventLogEn and no overflow; an MSI remap failure writes no event (QEMU TODO) | EventLogEn 1, polled | None; the poller now logs when it starts |
| em/iflib | iflib's rings come from `iflib_dma_alloc_align()` (`bus_dmamem_alloc()` + `bus_dmamap_load()`), RX clusters from `bus_dmamap_load()`, TX from `bus_dmamap_load_mbuf_sg()`; no `vtophys()` in the compat or iflib code | All through `_map_segments()` | None |

### 9.8 Limits

Translation for compat `bus_dma` devices only, opt-in by driver name, AMD-Vi only, PCI segment 0. At most 32 translated devices. 2 GiB of device addresses per device. A `bus_dma` tag that asks for an alignment above the mapping's own size gets a failed load (logged) rather than a wrong address. No interrupt remapping (answer 7): MSIs pass through the IOMMU untranslated, as in round 1.

## 10. Round 3: NVMe, USB, sound and card reader (9 Dec 2026)

Issues #5069, #5071, #5072 and #5073. The same calls as round 2; the only addition is on the kernel-private `DMABuffer` (`DeviceAddress()`, `DeviceVecs()`), documented in the R5Book page "DMA for drivers". Translation names: `nvme_disk`, `xhci`, `hda`, `rtsx`.

### 10.1 Every site where a device gets an address

| Driver | Site | Now |
|---|---|---|
| `nvme_disk` / libnvme | `nvme_mem_alloc_node()` (admin and I/O queues, PRP lists, identify and log pages, feature buffers) | mapped for the controller being opened, unmapped in `nvme_free()` before `delete_area()` |
| | `nvme_mem_vtophys()` | the device address of a known area; with translation on, `NVME_VTOPHYS_ERROR` for any other memory |
| | `nvme_ctrlr_identify()` into `ctrlr->cdata` (heap) | identify into `nvme_zmalloc()` memory, then copied |
| | APST table, trim ranges (`nvme_disk.cpp`) | `nvme_mem_alloc_dma()` for this controller |
| | bounced I/O (`IOOperation` vecs) | `DMABuffer::DeviceVecs()` |
| | direct I/O (`get_memory_map_etc()` of the request) | each run mapped before the command, unmapped after it completes |
| | controller memory buffer | stays off (no mapping for peer memory) |
| `xhci` | DCBA, scratchpad pages, ERST, input and device contexts, endpoint rings | own areas, mapped when made, unmapped before they are freed |
| | TRBs and transfer buffers from `Stack::AllocateChunk()` | the chunk pool mapped once per controller; chunk device address = pool device address + offset |
| | physical transfers (`queue_*_physical`, `usb_disk`) | each vec mapped when the TD is made, unmapped in `FreeDescriptor()` |
| `hda` | CORB, RIRB, position buffer | mapped; the registers get the device address |
| | stream buffers, BDL entries and the BDL base | mapped; unmapped in the delete and clear paths |
| `rtsx` | host command buffer (`HCBAR`), ADMA table (`HDBAR`) | the buffer mapped at attach; `dma_phys` is now its device address |
| | data (`do_io()`, ADMA descriptors) | `DeviceVecs()` of `mmc_disk`'s `DMAResource`, mapped into the reader's domain |

### 10.2 Checked and left

- xhci: the bookkeeping chunks (`xhci_td`, the buffer pointer arrays) are only read by the CPU.
- `usb_disk`: hands physical vecs to the stack, which xhci now maps; no change.
- EHCI, OHCI, UHCI: not translated; they never call `request_translation()`.
- libnvme: namespace attach, create and firmware download payloads are not used by `nvme_disk`.
- `hda_codec.cpp`, `hda_multi_audio.cpp`: no DMA addresses.
- RTS5228 code (`rtsx_5228.cpp`, clean room): writes `sc->dma_phys`, which is now the device address; the file is unchanged.

### 10.3 Lifetime

Mapped before the device can see the address, unmapped only after it is done: NVMe after `nvme_ctrlr_close()` and after each request completes; xhci after the controller is halted (teardown) or the TD is finished; hda after the stream is stopped and in `hda_hw_uninit()` after the reset; rtsx in `free_softc()` after interrupts are off. Every error path frees its mappings.

### 10.4 32-bit limits

Translated device addresses are below 2 GiB, so the 32-bit limits of the USB chunk pool, the card reader (`HCBAR`, ADMA descriptors) and older HDA controllers always hold when translated. In pass-through the old checks stay (the pool is `B_32_BIT_CONTIGUOUS`, rtsx checks `< 4 GiB`).

### 10.5 Limits

A translated xHCI controller can reach the whole USB chunk pool, which all controllers of the stack share. With two NVMe controllers, each is translated for the memory libnvme allocates while that controller is opened (all of it today). The card reader cannot be tested in QEMU.
