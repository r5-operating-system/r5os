# EFI runtime services in the R5 kernel

The module `generic/efi/v1` gives kernel drivers the variable services of the UEFI firmware on any UEFI computer. Its public interface is `headers/os/drivers/EFI.h` (MIT), the same file as in the CS35L41 change (#4482). This page describes how the module works and its limits.

## Interface

`EFI.h`, `B_EFI_MODULE_NAME` = `"generic/efi/v1"`, module `B_KEEP_LOADED`:

| Call | Result |
|---|---|
| `get_variable(name, vendor, buffer, &size, &attributes)` | `B_OK`; `B_BUFFER_OVERFLOW` with the needed size (`buffer` may be `NULL` with size 0); `B_ENTRY_NOT_FOUND`; `B_BAD_VALUE`; `B_NOT_ALLOWED` (security violation); `B_IO_ERROR`; `B_NOT_SUPPORTED` |
| `get_next_variable_name(name, nameSize, &vendor)` | Start with `""`. `B_ENTRY_NOT_FOUND` after the last name; `B_BUFFER_OVERFLOW` if the name does not fit |
| `set_variable(name, vendor, attributes, data, size)` | Added 7 Dec 2026, at the end. `size` 0 deletes. `B_OK`; `B_NOT_ALLOWED` for a Secure Boot variable or an authenticated write (see below); `B_READ_ONLY_DEVICE` (`EFI_WRITE_PROTECTED`); `B_DEVICE_FULL` (`EFI_OUT_OF_RESOURCES`); `B_BAD_VALUE`; `B_NOT_SUPPORTED` when the firmware has no `SetVariable` after boot |

Names are UTF-8; the module converts them to UCS-2. A value is at most 64 KiB, a name at most 1023 UCS-2 characters. Only kernel code can call the module. Userland reaches the boot variables only through `/dev/misc/efi_vars` and sudo_server ("Boot variables from userland" below).

`set_variable()` never writes a Secure Boot variable, also not for a kernel driver: every variable of `EFI_IMAGE_SECURITY_DATABASE_GUID` (`db`, `dbx`, `dbt`, `dbr`) and of the shim (`605dab50-...`, the MOK lists), and `PK`, `KEK`, `SecureBoot`, `SetupMode`, `AuditMode`, `DeployedMode`, the `*Default` keys, `VendorKeys`, `SignatureSupport` and `OsRecoveryOrder` of the global GUID. A write with an authenticated attribute (`0x10`, `0x20`, `0x80`) is refused too. Each refusal leaves one `efi:` line.

A driver loads the module with `get_module()` and must work when that fails. It must not list the module in `module_dependencies`.

## Who may call

Call the module from thread context only.

- A call can block, because it waits for the module lock.
- While it holds the lock, it keeps interrupts off for the length of one firmware call.
- In QEMU with OVMF, `efi_test` prints how long a `BootOrder` read takes. Firmware that reads the variables from SPI flash can take longer.
- The module logs every new longest call above 1 ms (`efi: a firmware call kept interrupts off for N us`).
- Never call from an interrupt handler, with a spinlock held, or with interrupts off. A call with interrupts off is refused with `B_NOT_ALLOWED` and one log line.

## Boot variables from userland

Added 7 Dec 2026 for the installer (`docs/design/INSTALLER.md`, step 3).

1. **`/dev/misc/efi_vars`** (`efi_vars.cpp` beside the module, header `headers/private/drivers/r5_efi_vars.h`, MIT). A small driver on top of the module, in the package for x86_64 only. It is published on every start through EFI, and never on a BIOS start; the installer reads that from its presence. When the module does not load, `open()` gives `B_NOT_SUPPORTED` (since 23 Dec 2026; before, the device was absent then too). Only a team with effective uid 0 may open it, and every ioctl checks the uid again. Reads: any variable of the global GUID, and the names of all variables. Writes: only `Boot####` (four upper-case hex digits), `BootOrder` and `BootNext` of the global GUID, with the attributes non-volatile, boot service and runtime access (7). `Boot####` and `BootNext` may be deleted, `BootOrder` not. A write is at most 4 KiB; `BootOrder` has an even size, `BootNext` two bytes. Every caller buffer is touched only with `user_memcpy()` (SMAP). Every write leaves one `efi_vars:` line with the name, the size and the result. Since 8 Dec 2026 one more variable: the boot counter `R5BootTry` of R5's own vendor GUID (`docs/BOOT-TRY.md`, header `r5_boot_try.h`). uid 0 may read it, delete it, or write it whole (80 bytes) with the same attributes and contents that `r5_boot_try_valid()` accepts, checked again on the kernel's copy. No other name of the R5 GUID can be read or written. The boot menu's `R5BootMenu` (14 Dec 2026, `r5_boot_menu.h`) is read only by the boot loader, before `ExitBootServices`; adding it to this list is part of the Settings step (#4992).
2. **sudo_server** (`distro/sudo/EfiBootEntry.cpp`, uid 0). Takes `kMsgSudoEfiAddBootEntry`, `kMsgSudoEfiSetBootNext` and (since 8 Dec 2026, the update service's "previous loader" entry) `kMsgSudoEfiAddExtraBootEntry` on its admin port only from uid 0 (since 8 Dec 2026, installer audit M1; a Yes from the administrator prompt is not enough).
3. **libr5admin**: `r5_efi_add_boot_entry()` and `r5_efi_set_boot_next()` (`docs/LIBR5.md`, "Firmware boot entry").
4. **The boot counter** (8 Dec 2026): sudo_server (`distro/sudo/BootTry.cpp`) reads, arms and confirms `R5BootTry` for uid 0 only; libr5update has the calls (`docs/LIBR5.md`, "Update service"). The boot loader reads and writes it itself through the runtime services before the kernel starts (`r5_efi_runtime.cpp`, `platform_r5_boot_try_get()` and `_set()`).

The load option is the short form that efibootmgr writes by default and that Windows' own entry uses: a hard drive node (partition number, start and size in blocks, the partition's GPT GUID or the MBR disk signature) followed by the file path, `\EFI\BOOT\BOOTX64.EFI`. sudo_server reads the partition table of the disk itself (GPT, or a plain MBR), finds the entry with the partition's start and size, and refuses a partition that is not an EFI system partition (GPT type `C12A7328-...`, MBR type `0xef`).

A hybrid ISO (an ISO 9660 volume with an El Torito boot record, such as R5's anyboot stick) is refused with `B_NOT_SUPPORTED`. edk2's `mPartitionDetectRoutineTable` (`PartitionDxe/Partition.c`) has three routines, GPT, UDF and MBR, and `PartitionDriverBindingStart()` stops at the first that succeeds. El Torito has no entry of its own: `PartitionInstallUdfChildHandles()` (`Udf.c`) calls `PartitionInstallElToritoChildHandles()` first and succeeds when that made a child, so on a hybrid ISO the MBR routine never runs. On a hybrid ISO the firmware therefore makes only a CD device path and no MBR partitions, and `BmMatchPartitionDevicePathNode()` (`UefiBootManagerLib/BmBoot.c`), which matches a short-form hard drive node by partition number, MBR type, signature type and signature, never finds one. Seen in QEMU with OVMF on 7 Dec 2026: `BdsDxe: failed to load Boot0008 "R5 Operating System" from HD(2,MBR,0x00000000,0x403000,0x1680)/\EFI\BOOT\BOOTX64.EFI: Not Found`. The installer's disk is GPT, which edk2 tries first.

Adding: an existing `Boot####` with the same device path is used again (rewritten only when its description or attributes differ); otherwise the lowest free number. Then `BootOrder` becomes that number followed by every other entry in the old order, Windows' included, and is read back. When a write fails or the read-back differs, `BootOrder` and the `Boot####` are put back as they were. `BootNext` is only set when its `Boot####` exists, and is read back; a wrong value is deleted.

Limits:

- A firmware write keeps interrupts off much longer than a read. QEMU with OVMF, 7 Dec 2026: the first `SetVariable` (the new `Boot####`) took 45 ms (`efi: a firmware call kept interrupts off for 45277 us`); the `BootOrder` and `BootNext` writes after it set no new maximum. In QEMU every flash program step is an emulated MMIO write that QEMU also writes to the variables file. On hardware a write to SPI flash, and above all a reclaim of the variable store (a block erase), can take as long or longer; not measured. The installer makes three writes once, at the end, so a short stall of the clock and of input is the visible cost. Running the firmware with interrupts on, as Linux does, would need interrupt handling inside the firmware's address space and is not built.
- An `R5 Operating System` entry of an earlier installation on another partition stays in the list; R5 does not remove entries.
- Some firmware puts its own entries first again, or drops entries it did not make (Windows can do the same). The fallback loader `\EFI\BOOT\BOOTX64.EFI` still starts R5 then (`docs/design/INSTALLER.md`, section 7).

## When the module is absent

`get_module()` fails, and the driver runs without EFI data, in the cases below. Each one leaves a single `efi:` line in the syslog, except the BIOS start, which has no hand-over at all.

- The computer started through the legacy BIOS loader.
- Safe mode is on, or `disable_efi_runtime true` is in the safe mode settings.
- `efi_runtime false` is in `/boot/system/settings/kernel/drivers/kernel`.
- The firmware has no variable services after boot (`EFI_RT_PROPERTIES_TABLE`).
- `SetVirtualAddressMap` failed, or a runtime range is not at `VirtualStart == PhysicalStart`.
  - The loader then leaves `R5_EFI_RUNTIME_IDENTITY` unset.
  - The module logs `runtime map incomplete or not identity mapped`, with the flags and the status of the call.
  - The firmware is never called in that case.
- There are more runtime ranges than fit in the block.
- A runtime range lies above the lower half, or would need more than 8 MiB of page tables.
- CR4.PCIDE is set (see PCID below).
- The CPU is not x86_64. arm64 and riscv64 build the module, but it does not load.

## Path

1. **Loader** (`src/system/boot/platform/efi/r5_efi_runtime.cpp`, called from `platform_load_ucode()` in `cpu.cpp`, where SMBIOS is handed over too).
   - At that point the loader heap exists and the boot volume message has not been cloned yet.
   - It allocates a 24 KiB block in kernel_args memory and stores its physical address under `_boot_efi r5 runtime`.
   - It copies the EFI memory attributes table and the runtime properties mask into the block.
2. **Loader, x86_64** (`arch/x86_64/arch_mmu.cpp`, `arch_start.cpp`).
   - Every `EFI_MEMORY_RUNTIME` range gets `VirtualStart = PhysicalStart` before `SetVirtualAddressMap`.
   - Haiku did this only for the runtime code and data types. Runtime MMIO ranges, such as the flash that holds the variables, kept the firmware's value.
   - After the call, the runtime descriptors of the final map go into the block, with the call's status.
3. **Kernel** (`arch/x86/arch_platform.cpp`). In `arch_platform_init_post_vm` it copies the block into the heap and publishes it as the boot item `R5_EFI_RUNTIME`, the same route the ACPI root takes.
4. **Module** (`src/add-ons/kernel/generic/efi`). It checks the block, reads the runtime services table through its physical address, and builds the firmware's address space.

Format of the block: `headers/private/kernel/boot/r5_efi_runtime.h`.

## Calling the firmware (x86_64)

- **Address space.** The firmware gets its own PML4.
  - The lower half holds only the runtime ranges, at VA = PA, supervisor-only and never global.
  - The upper half is copied from the current kernel PML4 before each call.
  - User memory is not mapped during a call.
- **Page attributes.**
  - With an attributes table, RO and XP are used exactly as given. Ranges not in the table are NX, except runtime code.
  - Without the table every runtime range is executable and writable, as other systems do, because firmware often mixes code and data.
  - Runtime MMIO is always NX, and uncached unless it says WB.
- **One call at a time.** A mutex is held, interrupts are off, and the CPU stays the same for the whole call. The call runs on a 64 KiB stack of its own, because kernel stacks are 16 KiB.
- **Calling convention.** Microsoft x64, through `efi_call5` (`efi_call_x86_64.S`):
  - arguments in `rcx`, `rdx`, `r8`, `r9`, the fifth on the stack,
  - 32 bytes of shadow space,
  - `%rsp` 16-byte aligned, DF clear.
- **FPU.** The module saves the whole FPU state of the calling thread before the call and restores it after.
  - **With XSAVE:** `xsave64`/`xrstor64` with the kernel's own mask `gXsaveMask`. That is the XCR0 that `arch_cpu.cpp` programs and that `interrupts.S` saves when an interrupt comes in a program. (An interrupt in the kernel saves only x87 and SSE; the call runs with interrupts off.) So x87, SSE, AVX and, where enabled, AVX-512 are covered.
  - **The buffer:** the size CPUID leaf 0xD (EBX) reports for that XCR0, 64-byte aligned, with the XSAVE header zeroed before each save.
  - **Why not the kernel's own code:** its code-patched XSAVE sequence is inline in `interrupts.S` and cannot be called. The module does the same with the same mask, in the standard (not compacted) format.
  - **Without XSAVE:** `fxsave64`.
  - **What the firmware gets:** `fninit` and MXCSR `0x1f80`.
- **Buffers.** The firmware only sees the module's own buffers in wired kernel memory, never the caller's memory.
- **SMAP/SMEP.** The pages are supervisor pages, so neither check applies to normal firmware accesses.
- **PCID.** R5 does not set CR4.PCIDE and has no KPTI. The kernel only uses `invpcid` for a global flush, when the CPU has it.
  - So the CR3 writes carry no PCID, and switching back flushes all non-global entries, which are exactly the firmware's pages.
  - If CR4.PCIDE is ever set, the module refuses to load (`efi_arch_init`) until the switch handles PCIDs.

## Faults

The kernel has a hook for the firmware: `gR5FirmwareFaultHandler` and `gR5FirmwareCallCPU` in `kernel/arch/x86/arch_int.cpp`. `efi_arch_call()` sets them right before `efi_call5()`, with interrupts already off, and clears them right after. The hook is set only during that call, and only one firmware call runs at a time.

`r5_firmware_fault()` redirects a fault only when all of these hold:

- the hook is set,
- the fault is on the CPU that runs the firmware,
- the CPU was in kernel mode,
- the instruction pointer is in the lower half,
- interrupts were off.

How a fault is handled:

1. The check runs first in `x86_page_fault_exception`, before the SMEP and SMAP panics. It also runs first in `x86_unexpected_exception`, which handles #DE, #UD, #GP, #SS, #MF, #XF and the other exceptions routed there.
2. A fault that meets every condition returns to `efi_call_fault`. The saved registers, the kernel CR3 and the FPU state come back, and the call returns `B_NOT_SUPPORTED`.
3. The module then refuses all further calls until the next start, with one syslog line.

Every other fault keeps its normal path and panics as before. That includes a kernel bug inside a `user_memcpy()` section: the thread's `fault_handler` is not used for the firmware.

The check sits in the kernel, not only in the module. Without it, every fault in the firmware except a page fault would panic the machine.

Recovered: any of the exceptions above when the firmware itself faults (its instruction pointer is in the firmware's lower half). Not recovered:

- a fault while the instruction pointer is in the kernel half;
- a double fault (#DF, which has its own IST handler);
- an NMI or a machine check;
- a firmware bug that corrupts kernel memory, which nothing here can catch.

## Firmware quirks

| Quirk | What R5 does |
|---|---|
| Runtime MMIO (the flash) without a virtual address in the old loader | All `EFI_MEMORY_RUNTIME` ranges are identity mapped |
| Firmware that keeps using physical addresses after `SetVirtualAddressMap` | Harmless: virtual and physical addresses are the same |
| Code in data ranges, or data in code ranges, without an attributes table | Everything RWX (except MMIO) without a table |
| Firmware touches boot-services memory after `ExitBootServices` | Not mapped; the page fault is recovered and the module turns off |
| `SetVirtualAddressMap` returns an error | Module absent, one log line |
| No variable services after boot (`EFI_RT_PROPERTIES_TABLE`) | Module absent, one log line |

The design names no vendors that misbehave with a 1:1 map, and no vendor-specific workaround is built in. A new quirk goes into this table, with the machine it was seen on.

## arm64 (designed, not built)

- The arm64 loader never sets `VirtualStart` before `SetVirtualAddressMap`, so it first needs the same identity loop as x86_64 in `arch/arm64/arch_mmu.cpp`.
- Then it needs the hand-over call in `arch/arm64/arch_start.cpp`, and the boot item in `kernel/arch/arm64/arch_platform.cpp`.
- Then a backend `arch_arm64.cpp`: its own TTBR0 table with the runtime ranges (EL1-only, UXN on all, PXN off only on code) and the MAIR of the kernel. AAPCS64 arguments go in x0 to x7. x18 must be saved and checked after the call, and the NEON state saved.
- Until then `arch_none.cpp` makes the module refuse to load.

## Test

`efi_test.cpp` is a test driver in no package (`jam -q efi_test`). Loading it, by opening `/dev/misc/efi_test`, logs `efi_test:` lines:

- the `BootOrder` size query,
- `BootOrder` itself, with the time it took,
- `SmartAmpCalibrationData` (`53559579-8753-4f5c-9130-e82acfb8d893`),
- a missing variable,
- a call with interrupts off (must be refused),
- the first 12 variable names and the count.

Boot entry test: `distro/tests/kernel/efi_boot_test.cpp` (`list`, `esp`, `add`, `next`, `refused`), built by `scripts/build-stability-tests.sh`, run by `scripts/efi-boot-root.sh` and `scripts/efi-boot-guest.sh` through `scripts/qemu-stability-tests.py` with `STAB_OVMF` (q35, OVMF, its own copy of the variables). Two starts: the first lists, checks the refused writes, adds the entry, adds it again, sets `BootNext` and restarts; the second checks `BootCurrent`, that `BootNext` is gone and that every earlier entry is still in `BootOrder`.

Fault test: put `fault_test true` in `/boot/system/settings/kernel/drivers/efi` (test images only). When the module loads, it makes one call into an unmapped page of the firmware address space (`0x7ff000000000`), as broken firmware would. It then logs `efi: fault test: ... recovered`. That instruction-fetch page fault, under SMEP, would otherwise panic. The module keeps working after this test; a real fault turns it off.
