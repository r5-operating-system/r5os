<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# A native driver that already exists: GFX8 from RenkuOS

Study on paper, 28 Dec 2026, for the GPU Driver Kit (#4597). Nothing is built, and no line of this code is in R5. An outside review of the same day was checked in the source and worked in: R5 writes its own submission (section 1), more of `radeon_hd` reads GFX9 registers than was listed here, and the library's answers were made complete (section 2). The owner asked whether the GFX8 driver of RenkuOS can go behind R5's own GPU core, as one more family.

It is the third way, next to the two in `docs/design/GPU-DRIVER-CHOICE.md`: not our own driver from nothing, not Linux's driver with a layer, but **a native MIT driver that someone else already made work.** Below it is called way D.

## Answer in short

- **Yes, it fits.** It replaces R5's AMD backend for that chip and nothing above it. R5's core has almost no GFX9 left in it. No rule in `AGENTS.md` has to change for it, and nothing of Linux becomes visible.
- **It covers one chip today:** Stoney Ridge, `1002:98e4`. Carrizo is close. Polaris is a different amount of work.
- **The part above the kernel is small:** R5's Mesa build already has RADV with GFX8. R5's DRM library refuses the registers that RADV reads on this family.
- **It needs a computer.** There is none: the owner has no such computer and knows nobody who has (28 Dec 2026). So **this waits**, and G1 is not started until somebody with one comes forward.
- **As a trial for the kit** it is good for one half, "a driver author plugs in a backend", and says nothing about the other half, "a recording becomes a table row".

## Source, authors and licence

Read: `RenkuOS/Source` pull requests 739 to 749 at `f19d32dac7`, 1542 (`c9339ea54c`) and 2308 (`93ac5a8c34`, still open). The author of every commit in them was checked before its files were opened: all are by `idumych`.

- The driver files carry "Copyright 2026, Ian Dumych" and `MIT`. The five files ported from Linux name the Linux file and version (6.12) and keep AMD's MIT notice.
- Taking it over means: those notices stay, a `THIRD_PARTY_NOTICES.md` entry, and in the commit `Ported-from:` and `Ported-from-license:` for both steps, RenkuOS and Linux.
- Others may have changed these files in RenkuOS since. Only the commits named here were read, and only those would be used.
- Six firmware files, `stoney_{ce,pfp,me,mec,rlc,sdma}.bin`, come from `linux-firmware`. Their licence entry and their place in R5's image are not checked yet.

| Part | Lines | In R5 |
|---|---|---|
| `gfx8/*.cpp` | 5,683 | Used, after changes |
| `gfx8/*.h` | 1,252 | Used, after changes |
| `gfx8/amd/*` (AMD's headers) | 2,804 | Used |
| `VramAllocator` | 318 | Not needed: R5 has its own allocator of video memory, which must be made reachable (below) |
| `render_node.cpp`, `radeon_gpu.h` | 3,132 | **Falls away.** It is the device node, the buffers, the clients and the fences. R5's core does that |
| `gpunodetest`, `VramAllocatorTest` | about 6,400 | Useful as a source of checks; it speaks RenkuOS's own calls |

What it has proved, by its author's own reports: on one Chromebook with an A4-9120C, 412 checks of submitted work and 99 of drawing passed, and RADV drew Quake II and a window at 60 frames per second. The Vulkan conformance tests were not run. R5 has not repeated any of this.

## 1. The calls of the vendor interface

`r5_gpu_backend.h` has the calls that a driver fills in. A driver leaves a call empty when it has nothing for it. "Adapter" means a few lines between the two.

### Filled by the GFX8 code, with an adapter

| Calls | From | Note |
|---|---|---|
| `encode_pte` | `GpuVm.cpp`, the PTE bits | Address of 40 bits, no memory type as on GFX9. Video memory is `MC_VM_FB_OFFSET << 22` plus the offset; GFX9 shifts by 24 |
| `vram_phys` | `Gmc::Init()` | The same shift |
| `vm_map`, `vm_lookup`, `file_vm_create`, `file_vm_destroy`, `vm_pages`, `vm_capacity` | `GpuVm` | Two levels instead of four. `Map()` takes a range; R5 gives one page and a ready PTE, so its inner loop has to be split out |
| `commit_dwords`, `user_room` | `GfxRing.cpp`, `ring_alloc()` and the ring's pointers | R5's core asks for room first and never waits there |
| `user_seen` | `Engine::LastSignalled64()` | |
| `vm_flush` | `Gmc`, as `Engine::FlushVm()` does | |
| `fault_take`, `fault_status` | `IhRing`, `Gmc::ReadFault()` | It keeps only the last fault, and names the VMID. R5 wants the file; the adapter knows which file had that VMID |
| `irq_counts`, `ih_counts` | `IhRing::GetStats()` | |
| `dump`, `log_state` | `dump_state()` | |
| `vmid_prepare`, `vmid_per_file`, `log_prefix`, `device`, `vram_bytes` | constants, or as today | |

### Shared with today's AMD code

| Calls | What is needed |
|---|---|
| `as_bind`, `as_unbind`, `as_release`, `as_busy_until`, `as_after_reset`, `as_shared_id` | The bookkeeping in `r5_vmid.h` is free of registers. `Engine::BindVm()` gives a client a VMID for as long as it lives, 14 at most; R5 lends it per job, so R5's way stays |
| `vram_alloc`, `vram_alloc_raw`, `vram_free`, `map_vram`, `drop_copies` | R5's allocator sits inside `gfx9_start.cpp` (`r5_gfx9_alloc_user_vram()`, `r5_gfx9_map_vram()`). It has to move to a file of its own, without a change in what it does |
| `ib_span`, `ib_children` | The packet for a chained buffer is the same. The check of the address range has to ask the family |
| `scanout` | The same, for a linear picture |

### New code

| Calls | Why |
|---|---|
| `user_submit` | **`Engine::Submit()` cannot be wrapped.** It works only for a VMID that `BindVm()` gave to one client for good, with two pages of the kernel in that client's address space, and it takes 4 command buffers. R5 lends a VMID per job and has no such pages. So R5 writes its own, from the packets of `GfxRing.cpp`: `emit_pipeline_sync()`, `emit_vm_flush()`, `emit_indirect_buffer()` up to 8 times, `emit_ring_fence()`. The fence that a program's own page gets falls away |
| `va_fits`, and the range in `get_info` | GFX9's range is 47 bits with a high half (`accelerants/radeon_hd/common/r5_vm.h`). RenkuOS gives 4 GB, Linux 64 GB at first and 40 bits at most (`gmc_v8_0.c:1112`). There is no high half, so the high range is reported as 0 |
| `get_info` | Family, revision, shader engines, firmware: `r5_passport.cpp` fills in the values of GC 9.3 only |
| `read_reg` | Today it allows exactly one register |
| `selftest`, `restart`, `reset_mode2`, `hang_job`, `hang_release` | See "After a hang" |
| `gtt_wc`, `vm_map_batch` | Decided per family; both can start as "no" |
| `read_sensors`, `read_activity` | The SMU of this family speaks another protocol. Empty at first, except for the name of the card |

### Left empty

`map_prt` (Stoney and Carrizo have no sparse memory; RADV knows, `ac_gpu_info.c:1117`), `wait_boost`, `wait_boost_end`, `hang_state`, `batches_coherent`, the calls for further rings (`engine_info`, `ring_usable`, `ring_check`, `ring_room`, `ring_submit`, `ring_seen`, `ring_holds`, `rings_stop`), and the test stages (`stage_p`, `stage_u`, `stage_r1`, `debug_switch`). `buffer_limits` can stay at AMD's defaults until a test says otherwise. `file_vm_init`, `file_vm_free`, `set_file_root`, `set_shared_root` and `touch_root` are used inside today's AMD backend only. The small ones, `shared_vm`, `set_debug`, `set_job_pasid`, `ring_waited`, `ring_fill` and `room_debug`, are a few lines each. The core refuses work without `set_debug` and `set_job_pasid`.

### Where GFX9 is still in the way

In the **core** (`r5_gpu_core.cpp`) hardly anywhere: one log line says `gfx9 cu` (line 724), and the settings are named in comments. The Intel round took the rest out. What remains lies around it:

| Place | What |
|---|---|
| `radeon_hd/r5_gpu.cpp:3088` | One fixed table `gR5GpuOps`. A second family needs a choice at the start, before anything is published |
| `radeon_hd/gfx9_k12.cpp:2695` | The start returns for every chip but three. GFX8 needs its own start next to it. The GFX9 sequences are not touched |
| `radeon_hd/r5_passport.cpp:118-135` | The description of the card is GC 9.3's |
| `r5_gpu.h`, `r5_amd_external_rev()` | Knows Renoir and Cezanne. Stoney is the revision plus `0x61`, Carrizo plus `0x1` (`vi.c`) |
| `r5_gpu.cpp:366-369` | Reports GFX 9.3 when nothing else is set |
| `r5_gpu.cpp:179-229`: `gpu_strap_rev()`, `gpu_active_cus()`, `gpu_rb()` | They read GFX9's registers for the revision, the shader units and the render back ends |
| `r5_gpu.cpp:279-285`, `359-365` | The address range with its high half, twice, and the page fragment of 2 MB. RenkuOS's page tables have no fragments |
| `r5_gpu_checks.h` | The words and the order of the checks fit; the comment speaks of GFX9 |
| Shutdown and sleep | The hook at shutdown and the wake-up are GFX9's. RenkuOS's `StopGfx()` is a start; sleep is not in it |

### After a hang

R5 resets the chip and starts it again. For this family that road is not there: Linux says of its APUs of this kind "APUs don't have full asic reset" and does nothing (`vi_asic_reset()`). RenkuOS first kills the shaders of the guilty program (`kill_waves()`). When that does not help, the GPU stays off until the next start, because stopping the engine froze that computer (`Engine::_Die()`).

In R5's terms: the first step goes into `reset_mode2`, which may answer "ok" only when the ring has run empty. Otherwise it answers "failed" and R5 turns the GPU off and draws in software. That is an outcome R5 already has. The level `release-supported` asks for a tested hang policy, so this has to be shown on the computer.

### The screen

R5 lights Stoney through Haiku's display code, which places the picture at the start of video memory. R5's pool for programs begins after the picture that the firmware left (`radeon_publish_vram_window()`). A larger mode chosen later can run into that pool. RenkuOS solved it with a fixed part of 32 MB and a check of each mode against it (`4e8aebc3b6`). R5 needs the same rule before the GPU is on. The test machine had 128 MB of video memory in all.

## 2. The DRM library and RADV

| Part | What it needs |
|---|---|
| RADV | **No change found.** R5 builds the AMD driver of Mesa 26.3.2 without leaving a generation out, and it offers Vulkan's current version from GFX8 on (`radv_physical_device.c:1819`). RenkuOS's own back end inside Mesa is not needed |
| Registers | For a family before GFX9, Mesa reads the tables of picture layouts and the setup of the render back ends at start, and gives up when one is refused (`ac_linux_drm.c:705-748`): `0x2644` (32), `0x2664` (16), `0x9d8`, and per shader engine `0x263d`, `0xa0d4`, `0xa0d5` |
| | R5's library refuses all but one register, and more than one at a time (`r5_translate.c:691-695`). Mesa asks for 32 and 16 in one call, so the library loops. And `R5_GPU_READ_REG` has no field for the shader engine. Stoney has one engine, so it works without; Polaris needs the field. RenkuOS reads these values once at the start; the answers can come from there |
| Addresses | The range from `GET_INFO` is passed on. With 4 GB, `libdrm` falls back to its 32-bit range for everything (`amdgpu_vamgr.c:275-279`). Larger is better, and costs page-table memory |
| Shared windows | R5 shares linear pictures without layout data, so the older layouts of GFX8 do not matter there |
| Timestamps | Pull request 2308 adds them in the kernel. RADV asks with `AMDGPU_INFO_TIMESTAMP`. R5's library does not know that question on any AMD card (`ENOSYS`), so this is a gap of today, not of GFX8 |
| Command buffers per job | The library tells RADV 8 (`AMDGPU_INFO_MAX_IBS`). R5's own submission takes 8, so that stays |
| Largest buffer | The library says 64 MB (`AMDGPU_INFO_MEMORY`), which is older than the kernel's limit of today. No use of that number was found in the RADV files read, so it is a wrong answer without a known effect |

The compositor starts on it only when the settings say so or the family is `release-supported`. The GPU copy runs only on a `release-supported` GPU. It recognises AMD by the driver's name, and its commands were tested on GFX9 only, so it needs its own check before GFX8 gets that level. Step L0 of `GPU-LINUX-CORE.md` makes it ask for GC 9.3 instead of the driver's name.

## 3. More chips

| | Stoney | Carrizo (and Bristol Ridge) | Polaris 10, 11, 12 |
|---|---|---|---|
| In R5's device table | 1 ID | 5 IDs | 30 IDs |
| Firmware start | SMU 8 | SMU 8, with a second copy engine and a second MEC table (`smu8_smumgr.c`, the `CHIP_STONEY` branches) | SMU 7: another protocol, and the SMU's own firmware is loaded first (`smu7_smumgr.c`, `polaris10_smumgr.c`, 3,313 lines together) |
| Tables | present | Its own golden registers and picture layouts, about 280 lines | Its own, and shader counts from the video BIOS |
| Extra step | none | A shader that clears the register files, which Linux runs on Carrizo only (`gfx_v8_0_do_edc_gpr_workarounds()`) | Memory controller firmware (`gmc_v8_0_polaris_mc_load_microcode()`) |
| Interrupt ring | `cz_ih.c` | the same | `tonga_ih.c` |
| Memory | Part of the computer's memory | the same | Its own memory. `Gmc::Init()` refuses it today. The processor sees only a window of it, often 256 MB, and R5's pool is that window |
| Clocks | Left as the firmware sets them | the same | Without the SMU's clock control the card stays slow; that is another 5,834 lines in Linux (`smu7_hwmgr.c`) |
| After a hang | Kill the shaders | the same | A real reset exists (BACO) |

**Carrizo is a second chip of the same backend. Polaris is a second driver** that shares the ring, the page tables and the packets.

## 4. How it can be tested

| Without the computer | With it |
|---|---|
| It builds. The page-table words, packets and start tables are compared with Linux's on a PC | The ring writes its mark, an interrupt arrives, a fence lands |
| R5's host tests of buffers, limits and sync objects, with this backend's table | Two programs are kept apart; a fault names the right one |
| The register list of the library against what Mesa asks | VulkanTeapot, then the desktop with `gpu_compositor true` |
| | A hang on purpose, sleep and wake-up, shutdown and restart, a larger screen mode |

Which computer: a laptop or Chromebook with an A4-9120C, or another chip that reports `1002:98e4`. A volunteer with the test stick can do it, as the kit intends. Until it passes, the row in the device table stays below `release-supported` and everything is **off by default**. R5's software drawing stays the way it is there now.

## 5. Size, and is it a good first trial?

Guesses in AI sessions:

| Step | What | Sessions |
|---|---|---|
| G0 | A second family can be chosen; the description of the card, its revision, shader units and render back ends, the register list, the address ranges and the page fragment come from the family; the video memory allocator gets its own file. Nothing changes on today's cards | 1 to 2 |
| G1 | The GFX8 files with their notices, the adapter, the start, the rule for the screen's memory, tests on a PC, off by default | 2 to 3 |
| G2 | On a Stoney computer, until section 4 passes | 1 to 2, and a few starts by whoever has it |
| | **Stoney together** | **4 to 7** |
| G3 | Carrizo, with a computer | 1 to 2 |
| G4 | Polaris, with a card | 5 to 8 |

G0 touches the AMD code that works today, so it needs a test on the AMD test computer, although nothing should change there.

**As a trial:**

| It shows | It does not show |
|---|---|
| Whether `r5_gpu_backend.h` can hold a driver by another author, which is what the contracts and the template (K1, K2) are for | Whether a recording can become a table row |
| Whether a volunteer can test from a stick | Whether Linux's core can sit inside an R5 driver (steps L1 to L4) |
| What a second AMD family asks of the description of the card | How new cards get in. This family is years old |

### Beside the other ways

| | A. Own driver per family | B. Linux's core inside | D. Take over a native driver |
|---|---|---|---|
| Work per family | High | Low, after a large first step | Low to medium |
| Which cards | Those R5 builds | All the core knows | **Only what someone has made.** Today: one chip |
| Native | Completely | Outside only | Completely |
| Kernel code | about 7,000 lines | 292,000 or 711,000 | about 7,000 lines, and 2,804 of headers |
| Rule changes | None | Decision 4 and `AGENTS.md` | None |
| Repairs | R5's | From Linux | R5's, and what the author still changes |

### Advice

1. **Keep way D as a standing rule:** when a native MIT driver for a family exists and has drawn on real hardware, take it before writing or porting one.
2. **It does not answer the owner's goal by itself.** It adds one family when somebody was there first. The proof of way B stays the step that decides about new cards.
3. **Do GFX8 when there is a computer to test it on.** Then it is a good first trial for the driver-author half of the kit. Without one, do not start G1: the code would lie in R5 untested.
4. **G0 is useful either way,** because every further AMD family that R5 drives itself needs it.

## Not established

- Whether somebody outside has a computer with Stoney and wants to test. For Carrizo and Polaris nobody was asked.
- Whether RADV on R5 asks for something on GFX8 that this reading missed. It was read, not run.
- Whether 128 MB of video memory is enough for R5's desktop with its page tables and shared windows.
- Whether the clocks that the firmware leaves are good enough. RenkuOS reports 0 for them.
- Whether sleep works on such a computer.
- The place and licence entry of the firmware files.
