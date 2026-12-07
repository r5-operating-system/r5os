# Review of PR #5001: Kernel - IOMMU pass-through on AMD (opt-in)

Review of PR #5001 (`claude/iommu-round1-100438`, commit `b948fd6bb2f43a994c865490efb034a5c30457d9`) against `AGENTS.md`, `docs/design/IOMMU-RESEARCH.md`, `docs/KERNEL.md`, `docs/r5book/README.md`, and the touched Haiku kernel and compat sources. Review only; no code in PR #5001 was modified.

## Summary

The core AMD-Vi register sequence, IVRS decoding, device-table layout, command-buffer invalidation, and Haiku-style `generic/dma/v1` module shape are clean and closely match `docs/design/IOMMU-RESEARCH.md` section 8. However, there are **four correctness bugs** that should be fixed before merge—including a guaranteed kernel panic on any non-PCI device node, a use-after-free/leak in FreeBSD compat `bus_get_dma_tag()`, a `DMABuffer`/bounce-buffer leak on `DMAResource::TranslateNext()` error paths, and a corrupt unmap when a compat `bus_dmamap` is reloaded without an unload—plus hardware takeover hardening, one forward-ABI issue, and small documentation/SPDX gaps.

---

## Findings (most severe first)

### F1. Critical (kernel panic): `dma_get_node_device()` dereferences NULL at the root `device_node`

- **Location:** `distro/kernel/src/add-ons/kernel/generic/dma/dma.cpp:154-191` (calling Haiku `haiku/src/system/kernel/device_manager/device_manager.cpp:714-725`)
- **What is wrong:** `dma_get_node_device()` walks up the device tree with `while (current != NULL)` and calls `sDeviceManager->get_parent_node(current)` at line 182 until it expects `NULL`. Haiku's `get_parent_node()` (`device_manager.cpp:721-722`) does:
  ```cpp
  device_node* parent = node->Parent();
  parent->Acquire();
  return parent;
  ```
  `device_node::Acquire()` (`device_manager.cpp:2259-2262`) executes `atomic_add(&fRefCount, 1)` without a NULL check. Calling `get_parent_node()` on the root node dereferences `NULL`.
- **Concrete failure scenario:** Any driver on a non-PCI bus (virtual, ISA, ACPI/platform, or a non-PCI SCSI/MMC controller) that calls `DMAResource::Init(node, ...)` (`dma_resources.cpp:209`) or `dma->get_node_device(node, &dev)` expecting the documented `B_NAME_NOT_FOUND` (`DMA.h:75`) walks up to the root node, calls `get_parent_node(root)`, and immediately panics the kernel with a NULL page fault.
- **Rule broken:** Correctness (failure path / kernel safety); `AGENTS.md` ("Kernel, MMU, scheduler, drivers, filesystems: inspect the path and fail cases").
- **Full fix:** Fetch the root node once via `sDeviceManager->get_root_node()` (`device_manager.h:78`), stop the loop when `current == root`, and release the root reference with `put_node(root)` before returning `B_NAME_NOT_FOUND`. (If `device_manager.cpp` is ever overlaid, guarding `if (parent != NULL) parent->Acquire();` there is also worthwhile.)

---

### F2. High (use-after-free and leak): `bus_get_dma_tag()` allocates a fresh zero-refcount root tag on every call

- **Location:** `distro/kernel/src/libs/compat/freebsd_network/bus.cpp:544-552`; `distro/kernel/src/libs/compat/freebsd_network/bus_dma.cpp:170-216`, `251-255`, `307-336`
- **What is wrong:** `bus_get_dma_tag(dev)` calls `bus_dma_root_tag_create()`, which allocates a new `bus_dma_tag` with `ref_count = 0`, calls `get_module(B_DMA_MODULE_NAME)`, and calls `module->get_pci_device()` on every invocation. In FreeBSD, `bus_get_dma_tag(dev)` is a pure getter returning a borrowed, device-owned parent tag.
- **Concrete failure scenarios:**
  1. **Permanent leak on failure:** A driver calls `bus_dma_tag_create(bus_get_dma_tag(dev), ...)` and `bus_dma_tag_create()` fails early at `bus_dma.cpp:244-255` (for example `kernel_malloc` returns `NULL` under memory pressure or `maxsegsz == 0`). `parent->ref_count` is never incremented, and the caller never owns the return value of `bus_get_dma_tag()`, so the root tag, its `dma_device`, and its `B_DMA_MODULE_NAME` reference leak permanently.
  2. **Use-after-free on cached parent tag:** A driver caches `bus_dma_tag_t parent = bus_get_dma_tag(dev);` in its softc, creates a temporary child tag (`root->ref_count`: `0 -> 1`), destroys that child tag (`1 -> 0` -> `kernel_free(root)` at `bus_dma.cpp:328`), and later creates a second child tag with `parent`. The second `bus_dma_tag_create()` reads and writes freed memory.
- **Rule broken:** Correctness (memory lifetime / failure path); `AGENTS.md` Compatibility (FreeBSD compat API contract).
- **Full fix:** Create and store a single root `bus_dma_tag_t` on the PCI `device_t` (with `ref_count = 1`, created lazily on first `bus_get_dma_tag(dev)` under a lock or during PCI device attach, and released via `bus_dma_tag_destroy()` when the `device_t` is destroyed). `bus_get_dma_tag(dev)` then returns that borrowed pointer with zero allocations.

---

### F3. High (resource leak / I/O hang): `DMAResource::TranslateNext()` leaks `DMABuffer` and `DMABounceBuffer` when `_MapVecs()` or `Prepare()` fails

- **Location:** `distro/kernel/src/system/kernel/device_manager/dma_resources.cpp:802-830`
- **What is wrong:** By line 821, `dmaBuffer` has already been popped from `fDMABuffers` (line 499), any bounce buffer has been popped from `fBounceBuffers` (line 813), and `operation->SetBuffer(dmaBuffer)` has been called (line 802). If `_MapVecs(*dmaBuffer, request->IsWrite())` fails at line 822 or `operation->Prepare(request)` fails at line 826, `TranslateNext()` returns the error directly without putting `dmaBuffer` or `bounceBuffer` back into their free lists and without clearing `operation->SetBuffer(NULL)`. The caller `IOSchedulerSimple::_PrepareRequestOperations()` (`haiku/src/system/kernel/device_manager/IOSchedulerSimple.cpp:462-474`) does not call `RecycleBuffer()` on a non-`B_OK` return from `TranslateNext()`.
- **Concrete failure scenario:** A block device whose PCI ID is not listed in the IVRS (so `amd_vi_device_mode()` returns `B_DMA_TRANSLATED` and `_MapVecs()` returns `B_NOT_SUPPORTED`), or any transient `Prepare()` / round-2 mapping failure, leaks one `DMABuffer` (and one `DMABounceBuffer` if bouncing) per failed call and leaves a dangling pointer on the recycled `IOOperation`. After `fBufferCount` (or `fBounceBufferCount`) failures, `fDMABuffers` or `fBounceBuffers` is permanently empty and all subsequent I/O on that `DMAResource` stalls indefinitely with `B_BUSY`. Note that the PR description flags Haiku's pre-existing leak on the `B_ERROR` path in `TranslateNext()`, but introduces two new instances of the same leak in its own code.
- **Rule broken:** Correctness (every failure path); review rule 5 (same mistake elsewhere in the stack counts too).
- **Full fix:** Before returning an error at lines 823 and 828 (and on the earlier failure returns after line 499), clear `operation->SetBuffer(NULL)`, return `dmaBuffer->BounceBuffer()` to `fBounceBuffers` (if `operation->UsesBounceBuffer()` was set) and clear it on `dmaBuffer`, and add `dmaBuffer` back to `fDMABuffers` while still holding `fLock`.

---

### F4. High (corrupt unmap in round 2): `bus_dmamap_load()` overwrites `map->segments[]` before `_unmap_segments()` runs

- **Location:** `distro/kernel/src/libs/compat/freebsd_network/bus_dma.cpp:124-128`, `581-604`
- **What is wrong:** `_map_segments()` calls `_unmap_segments(map)` at line 126 specifically to handle "a map loaded again without an unload in between." In `bus_dmamap_load()`, however, `_bus_load_buffer()` at lines 581 and 595 writes the **new** physical segments directly into `map->segments[]` before `_map_segments(map, map->segments, seg + 1)` is called at line 603. When `_unmap_segments(map)` then loops `0 .. map->mapped_nsegs`, `map->segments[]` no longer holds the previously mapped device addresses or lengths.
- **Concrete failure scenario:** Silent in round 1 pass-through (where `unmap_physical()` is a no-op), but broken as soon as translation is enabled in round 2 (where compat `bus_dma` is the first translated path per owner answer 3). Reloading a `bus_dmamap` without an intervening `bus_dmamap_unload()` passes the new physical addresses (not valid IOVAs) to `unmap_physical()`, leaking the old IOVA mappings and potentially unmapping unrelated IOVAs if the new physical address collides with another active mapping.
- **Rule broken:** Correctness (state management / failure path); review rule 5 (full fix).
- **Full fix:** Call `_unmap_segments(map)` at the start of `bus_dmamap_load()` (before line 581) and `bus_dmamap_load_mbuf_sg()` (before line 632) so old device addresses are always unmapped before `map->segments[]` can be overwritten or an error path returns early.

---

### F5. Medium (hardware takeover / Linux parity): `amd_vi` does not clear stale firmware Control/Status bits or validate `unit->base`

- **Location:** `distro/kernel/src/add-ons/kernel/iommu/amd_vi/amd_vi.cpp:236-247`, `755-762`, `814-878`
- **What is wrong:**
  1. `disable_unit()` clears 9 enable bits (`CmdBufEn`, `EventIntEn`, `EventLogEn`, `GALogEn`, `GAIntEn`, `PPRLogEn`, `PprIntEn`, `IommuEn`, `IRTCacheDis`), and `enable_unit()` only does per-bit RMWs. It never clears `PPREn` (bit 15), `GAEn` (bit 17), `GAMEn` (bits 27:25), `XTEn` (bit 50), `IntCapXTEn` (bit 51), `SmiFEn` (bit 22), or `SmiFLogEn` (bit 24).
  2. `enable_unit()` enables `EventLogEn` (line 850) without clearing a stale `kStatusEventOverflow` (Status bit 0) left by firmware.
  3. `map_unit()` (`amd_vi.cpp:757`) passes `unit->base` directly to `map_physical_memory()` without checking `unit->base != 0 && (unit->base & (B_PAGE_SIZE - 1)) == 0`. `vm_map_physical_memory()` silently rounds down a misaligned physical address, shifting every MMIO register offset.
- **Concrete failure scenario:** If firmware (pre-boot DMA protection) or a warm-rebooted OS leaves `XTEn`, `IntCapXTEn`, `GAEn`, or `PPREn` set in Control (`0x18`), `enable_unit()` re-enables `IommuEn` with those features still active even though R5 configured no PPR log, GA log, or x2APIC interrupt remapping—risking hardware faults or lost interrupts. If firmware left `Status.EventOverflow == 1`, the unit drops all fault events during `invalidate_all()` and boot until the first 1-second poll clears it. If a malformed IVHD reports `base == 0` or a non-page-aligned base, `amd_vi` writes MMIO registers into physical page 0 or the wrong offset.
- **Rule broken:** Hardware rule (`AGENTS.md` "AI", stale firmware takeover); `IOMMU-RESEARCH.md` section 8.2 (states Control ends with those bits 0 and firmware takeover is clean).
- **Full fix:** In `disable_unit()` (or step 2 of `enable_unit()`), explicitly clear `PPREn`, `GAEn`, `GAMEn`, `XTEn`, `IntCapXTEn`, `SmiFEn`, `SmiFLogEn` (and `GTEn` when `GTSup == 0`). Clear `kStatusEventOverflow` in `kRegStatus` before setting `EventLogEn` at step 5. In `map_unit()`, reject `unit->base == 0 || (unit->base & (B_PAGE_SIZE - 1)) != 0` with `B_BAD_DATA`.

---

### F6. Medium (ABI): `dma_get_device_info()` rejects smaller structs, preventing additive growth of `dma_device_info`

- **Location:** `distro/kernel/src/add-ons/kernel/generic/dma/dma.cpp:203-217`; `distro/kernel/headers/os/drivers/DMA.h:56-65`
- **What is wrong:** `dma_get_device_info()` checks `if (info->size < sizeof(dma_device_info)) return B_BAD_VALUE;`.
- **Concrete failure scenario:** When `dma_device_info` is extended additively in a later round (e.g., adding `page_size` or `max_address`), any existing binary driver compiled against the v1 `DMA.h` passes `sizeof(v1_dma_device_info)` and fails with `B_BAD_VALUE` instead of receiving the v1 fields it asked for.
- **Rule broken:** `AGENTS.md` Compatibility ("Keep Haiku APIs and, where practical, ABI for the same CPU architecture. Prefer additive APIs.").
- **Full fix:** Define a minimum v1 size (e.g. `offsetof(dma_device_info, iommu) + sizeof(info->iommu)`), reject only `info->size < kMinInfoSize`, fill a local `dma_device_info` struct, and `memcpy` `min_c((size_t)info->size, sizeof(dma_device_info))` bytes back to the caller (keeping `info->size` as filled or caller-supplied per convention).

---

### F7. Low (boot-menu safe mode): top-level "Safe mode" does not disable the IOMMU

- **Location:** `distro/kernel/src/add-ons/kernel/generic/dma/dma.cpp:80-88`
- **What is wrong:** `start_iommu()` checks `get_safemode_boolean(B_SAFEMODE_DISABLE_IOMMU, false)`, so "Disable IOMMU" in the boot menu always overrides `iommu true` in `/boot/system/settings/kernel/drivers/kernel`. However, it does not check `B_SAFEMODE_SAFE_MODE` (unlike `efi_runtime`, which `docs/r5book/debug-flags.html:176` documents as disabled by either `safemode` or `disable_efi_runtime`).
- **Concrete failure scenario:** A user who enabled `iommu true` and hits a boot problem selects the top-level "Safe mode" option in the boot menu expecting optional kernel hardware features to be turned off, but the IOMMU still starts unless they also check "Disable IOMMU".
- **Rule broken:** Usability / consistency with R5 safe-mode conventions (`docs/r5book/debug-flags.html:176`).
- **Full fix:** Check `get_safemode_boolean(B_SAFEMODE_SAFE_MODE, false)` alongside `B_SAFEMODE_DISABLE_IOMMU` (or document explicitly in `debug-flags.html` if leaving IOMMU on in plain Safe mode is intentional).

---

### F8. Low (docs): `docs/KERNEL.md` includes test status; `docs/r5book/dma-for-drivers.html` misses R5Book entry checklist items

- **Location:** `docs/KERNEL.md:383`; `docs/r5book/dma-for-drivers.html:1-139`
- **What is wrong:**
  1. `docs/KERNEL.md:383` ends with `"Not tested on hardware yet."` — test status belongs in `CHANGELOG.md` and the PR description, not in the reference section.
  2. `docs/r5book/dma-for-drivers.html` omits several items required by `docs/r5book/README.md` ("2. Follow the entry checklist"):
     - No `<nav class="breadcrumb">` above `.page-hero` (`README.md:74`).
     - No `<table class="facts">`, no `.member` / `.sig` blocks with full C signatures and `status_t` error codes (`B_BAD_VALUE`, `B_NO_MEMORY`, `B_NAME_NOT_FOUND`, `B_NOT_SUPPORTED`, `B_BUFFER_OVERFLOW`), and no `.see-also` block (`README.md:76-82`).
     - The `#example` snippet (`dma-for-drivers.html:77-94`) does not check the return values of `lock_memory()` or `map_buffer()`.
- **Concrete failure scenario:** A driver author reading `dma-for-drivers.html` cannot see the exact parameter types or error return codes without opening `DMA.h`, and copying the example skips error handling on `lock_memory()` and `map_buffer()`. `KERNEL.md` goes stale as soon as hardware testing runs.
- **Rule broken:** Docs requirements (`docs/r5book/README.md`, Be Book style, no test status in `KERNEL.md` / R5Book).
- **Full fix:** Remove `"Not tested on hardware yet."` from `docs/KERNEL.md:383`. Add the breadcrumb, `.facts` table, `.member`/`.sig` entries with full C signatures and `status_t` values, `.see-also` links, and error checks in `#example` to `docs/r5book/dma-for-drivers.html`.

---

### F9. Low (licensing / SPDX): Two R5 edits in `dma_resources.h` / `dma_resources.cpp` lack `SPDX-Snippet` tags

- **Location:** `distro/kernel/src/system/kernel/device_manager/dma_resources.h:96-97`; `distro/kernel/src/system/kernel/device_manager/dma_resources.cpp:46-47`
- **What is wrong:** `bool fMapped;` (`dma_resources.h:96`) and `buffer->fMapped = false;` (`dma_resources.cpp:46`) carry only a single-line `// R5 (MIT): ...` comment instead of `SPDX-SnippetBegin` / `SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors` / `SPDX-License-Identifier: MIT` / `SPDX-SnippetEnd`.
- **Concrete failure scenario:** An automated REUSE / SPDX snippet audit (`AGENTS.md` Licensing) fails to attribute those R5 lines or flags them as unmarked edits in a Haiku file.
- **Rule broken:** `AGENTS.md` Licensing ("Mark the R5 portions with SPDX-Snippet tags, `MIT`: copyright 2026 R5 Operating System Contributors").
- **Full fix:** Wrap both edits in `SPDX-SnippetBegin` / `SPDX-SnippetEnd` blocks matching the rest of `dma_resources.h` and `dma_resources.cpp`.

---

### F10. Low (minor edge cases): Contradictory log on start failure, stale `inRange` on malformed IVHD, unnecessary MMIO write per second

- **Location:** `distro/kernel/src/add-ons/kernel/generic/dma/dma.cpp:106-113`; `distro/kernel/src/add-ons/kernel/iommu/amd_vi/amd_vi.cpp:398`, `574-577`
- **What is wrong:**
  1. In `dma.cpp:106-113`, if `iommu->start()` fails with an error other than `B_ENTRY_NOT_FOUND`, it logs `"amd_vi did not start: <err>; IOMMU off"`, continues the loop, and then logs `"no IOMMU found; physical addresses"` right underneath it.
  2. In `amd_vi.cpp:574-577`, when `case 0x04` (range end) sees `inRange && id < rangeStart`, it logs and breaks without clearing `inRange = false`, leaving stale `rangeStart`/`rangeAlias` active for a later `0x04`.
  3. In `amd_vi.cpp:398`, `drain_events()` unconditionally writes `kRegEventHead` every second even when `head == tail` (zero events).
- **Concrete failure scenario:** On an AMD-Vi start failure, syslog contradicts itself ("did not start" followed by "no IOMMU found"); on a malformed IVHD with an inverted range, a subsequent stray `0x04` opens an unintended device range; on idle systems, `drain_events()` performs an unnecessary uncached MMIO write every second.
- **Rule broken:** Correctness (edge-case hygiene and accurate diagnostics).
- **Full fix:** Track `bool found = false` in `start_iommu()` and only log `"no IOMMU found"` when `!found`; set `inRange = false` before `break` at `amd_vi.cpp:576`; only write `kRegEventHead` when `printed > 0 || skipped > 0`.

---

## Fine as it is

- **Haiku module API shape (`DMA.h`, `r5_iommu.h`, `dma.cpp`):** `generic/dma/v1` and `iommu/amd_vi/v1` follow `pci_module_info` conventions (`module_info` first, `get_module()`, `status_t`, C calls, `get_`/`put_` device handle, `dma_segment` matching `physical_entry`, `lock_memory()` flags). Nothing Linux-style leaks above the driver. `get_memory_map()` and `get_memory_map_etc()` are untouched.
- **Off by default and boot-menu override (`dma.cpp:80-88`, `menu.cpp:1361-1369`, `safemode_defs.h:24-29`):** Off unless `iommu true` is present in `/boot/system/settings/kernel/drivers/kernel`; `disable_iommu` ("Disable IOMMU") is checked first and always wins.
- **GFX9, GART, PSP, and Display Core contracts untouched:** No files under `distro/graphics/`, `distro/display/`, or `r5gpu` are modified. `amd_vi` registers its shutdown hook in `main.cpp:364` before boot FS mount and user space, and `r5_shutdown.h` runs hooks newest-first, so the graphics shutdown hook still runs before `amd_vi` stops the IOMMU.
- **SMAP and user/kernel copies:** No direct user-memory dereferences are introduced. `dma_map_buffer()` delegates to `get_memory_map_etc(team, ...)`, `amd_vi.cpp` has no syscalls/ioctls or user pointers, and `dma_resources.cpp` / `bus_dma.cpp` add no user copies.
- **AMD-Vi register sequence, IVRS decoding, DTE layout, and commands (`amd_vi.cpp` vs `IOMMU-RESEARCH.md` section 8):** Aside from F5, the code matches section 8 register by register: IVRS length/checksum check, highest IVHD type selection (`40h` > `11h` > `10h`), IVHD flags, EFR ANDing against MMIO `0x30`, DTE bit positions (V, TV, Mode 0, IR, IW, DomainID 1, IV 0, and `apply_setting` interrupt bits), 2 MiB contiguous device table below 4 GiB with size field `0x1ff`, 4 KiB-aligned 8 KiB command/event rings with length field `9`, uncached MMIO via `map_physical_memory()`, `INVALIDATE_IOMMU_ALL` + `COMPLETION_WAIT` (with the non-`IASup` fallback), 1-second daemon polling (`frequency = 10`), and clean `restore_firmware_state()` + `free_tables()` rollback on start failure. All five deliberate differences in section 8.8 match the implementation.
- **Shutdown hook locking (`amd_vi.cpp:894-929`):** `r5_shutdown.h` invokes hooks after `sync()` with interrupts enabled, so `unregister_kernel_daemon()` and `MutexLocker locker(sLock)` in `stop_units(true)` are safe and properly serialize with `poll_events()`.
- **Overlay hygiene (`scripts/apply-kernel-bugs.py`, `distro/desktop/build/jam/packages/Haiku`):** Every overlaid Haiku file (`safemode_defs.h`, `main.cpp`, `dma_resources.h`, `dma_resources.cpp`, `menu.cpp`, `bus_dma.cpp`) matches the Haiku tree with zero unintended drift, `dma` and `amd_vi` are installed and symlinked as boot modules, and Jamfile anchors match Haiku.
- **Licensing of new files:** All new files (`DMA.h`, `r5_iommu.h`, `dma.cpp`, `amd_vi.cpp`, Jamfiles, `dma-for-drivers.html`) carry MIT SPDX headers with `2026 R5 Operating System Contributors`, and Haiku files keep their original copyright and license headers.
