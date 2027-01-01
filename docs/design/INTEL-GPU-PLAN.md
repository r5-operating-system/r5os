<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# Vulkan on Intel graphics: the plan

**The kernel driver of this plan (steps I1, I2 and I4 to I8) left R5 after 29 Dec 2026.** Intel's own driver draws in its place (`docs/design/GPU-LINUX-CORE.md`), and the source is in R5's archive. The files `intel_gpu_*`, the settings `intel_*`, and the starts of `boot-next` for Intel that this page names are gone with it. Step I3 (the Intel front end of the R5 DRM library, and ANV) and the display parts are in use. The rest of the page is as it was written.

Plan, 11 Dec 2026, written before any of it was built. It turns the four Intel steps of `docs/GPU-ARCHITECTURE.md` ("Intel (second vendor)", I0 to I3) into steps that can be worked on, each with a done-check and a test. It starts after the Mesa 26 round. GitHub: #4503 (parent), #5262 (ANV), #5263 (display on the X1), #5269 (the X1 laptop).

Each section starts in plain words. The technical detail is below that.

## Decisions

| # | Question | Decision | By |
|---|---|---|---|
| 1 | Kernel route | **R5's own interface layer.** A small MIT Intel backend in the R5 GPU core, behind the same R5 GPU interface that RADV uses on AMD. No Linux driver port. air/OS's `i915_drm` (Linux 6.18 i915 built as a Haiku add-on, GPL-2.0) is read as a reference only. | Owner, 11 Dec 2026 |
| 2 | Driver Kit pieces that were to come "before I0" | Only what Intel needs now: the Linux reference kit made fit for Intel (step T), and the porting guide written along the way. The template backend comes later, in its own issue. | Owner, 11 Dec 2026 |
| 3 | How far the plan goes | **Phase 1 only:** the opt-in proof (VulkanTeapot through ANV), and the plan stops there. Phase 2 (Intel by default on the X1's GPU family, as M10 did for the 5625U) is described below for context, but is not in this plan's scope until the owner decides on it separately. **13 Dec 2026: I4 to I7 approved; I8 (the default) still waits.** | Owner, 11 Dec 2026; 13 Dec 2026 |
| 4 | How the X1 is tested | One Linux trace from a live stick. After that R5 is installed on the X1's disk, and builds arrive over the network (`docs/design/X1-TEST-UPDATER.md`). Until that updater works, sticks. The updater is built in parallel with I1a. | Owner, 11 Dec 2026 |

All four decisions are the owner's (11 Dec 2026).

## What exists (inventory, 11 Dec 2026)

| Piece | State | Where |
|---|---|---|
| The X1's GPU | Recorded on the first boot (I0 is done for the GPU): `8086:9b41`, "CometLake-U GT2 [UHD Graphics]", revision 2. Linux 6.18's i915 has Comet Lake as a platform of its own (`IS_COMETLAKE`), graphics version 9, which shares most workarounds with Coffee Lake; Mesa's table names it `cfl_gt2`, "CML GT2". PCH `0x0284`. | `generated/boot-x1-1/syslog` (the lead's worktree; it holds the owner's Wi-Fi details and is not published) |
| Display | Haiku's `intel_extreme` drives the panel (BOE `0x07db`, 1920x1080 on DDI A), MSI interrupt, VBT read. No render engine is touched. Haiku's `intel_gart` knows `9b41` and manages the global GTT. | `haiku/src/add-ons/kernel/drivers/graphics/intel_extreme`, `haiku/src/add-ons/kernel/busses/agp_gart/intel_gart.cpp` |
| R5 GPU interface | Calls `+0` to `+34`, vendor-neutral, with an AMD vendor block and (I3a) the Intel vendor block `r5_gpu_intel_info`. `CS_SUBMIT` has a `ring` field. | `distro/graphics/headers/private/r5gpu/r5_gpu.h` |
| R5 GPU core and backend table | The core (`r5_gpu_core.cpp`, MIT) and the backend table (`r5_gpu_backend.h`). The table is still shaped by AMD: VMIDs and PASIDs, a VRAM pool for page tables, the SMU mode-2 reset. | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/` |
| R5 DRM library | The common part and the AMD front end. The Intel front end (I3a, host-tested, 11 Dec 2026). | `distro/graphics/libdrm-r5/` |
| Mesa recipe | `-Dvulkan-drivers=amd,swrast`, `-Dgallium-drivers=llvmpipe,zink`. No ANV. (I3b, after this inventory, adds `intel`.) | `distro/mesa/build-radv.sh` |
| Linux reference kit | AMD capture scripts and decoders, the trace stick builder (Arch live ISO plus a data partition), and a Thunderbolt/USB capture for the X1. Nothing for Intel graphics. | `scripts/hw-trace/` |
| Driver Kit "before I0" | Only part 1 (the backend table) exists. The template backend and the porting guide do not. | `docs/GPU-ARCHITECTURE.md`, "GPU Driver Kit" |
| X1 updater (test builds without sticks) | Designed, steps 1 to 3 written, not built or tested. | `docs/design/X1-TEST-UPDATER.md` |

### What the other Haiku forks have

- **air/OS** (`airos-works/linux-drm`, directory `haiku/i915`): Linux 6.18 i915, about 288 files, built with a Linux API compat layer as the Haiku add-on `i915_drm`, for Gen 9 and later. Their Mesa builds ANV and iris on it. Their log says it runs on a Kaby Lake iMac (Gen 9, the same family as the X1). Their smoke test writes a word from every engine. ANV imports host memory and fills it with `vkCmdFillBuffer`. iris runs GLTeapot. Licence: the add-on is GPL-2.0 as a whole; `haiku/` and `tools/` are MIT. **Use:** a reference for what i915 needs on a Haiku kernel. Their lessons, all from their commit messages:
  - execlists submission runs in tasklets, which they had to make real;
  - stolen memory is found from the GPU's PCI config space (Linux's early quirks);
  - user-pointer objects work by wiring the pages and watching the team, without MMU notifiers (`haiku/i915/userptr.c`, MIT);
  - frame buffer compression and panel self refresh are off by default;
  - the GPU is left as it is at a reboot or power off.

  Their MIT files may be read and, where one fits, taken with their notice. The GPL-2.0 files of `linux/` are not copied (`AGENTS.md`, Licensing).
- **air/OS `intel_extreme`**: no render work. It steps aside when `i915_drm` is installed.
- **RenkuOS** (`RenkuOS/Source`): no Intel render code. Its `intel_extreme` fixes, checked against R5's tree on 11 Dec 2026:
  - Already in R5, through Haiku: the VBT child-device array bound (`62028aed55`) and the VBT block header and backlight entry size (`c05023ec8b`).
  - Not needed for the X1: the Alder Lake-N ID `46d4` (`a9c6eea36d`).
  - **Not in R5, and needed:** the `intel_extreme` part of "check user pointers and stop trusting shared graphics areas" (`dd4c1fd9c7`, MIT). Today any program that opens the graphics device can ask `intel_free_memory()` to free the driver's own memory (the ring buffer, the cursor, the overlay registers). The vblank semaphore is also read back from the shared area, which a client can write. With a render backend in the same driver, that memory would include the GPU's own ring and contexts. Step I1a takes this fix, and the render backend keeps all its own GGTT memory out of what a client can name.

  These are MIT; each one taken names its origin in the commit message.

  **Looked again on 23 Dec 2026**, at every `intel_extreme`, `agp_gart` and shared accelerant commit since June 2025 in RenkuOS, air/OS (`airos-works/haiku`) and Haiku:

  | Change | R5 |
  |---|---|
  | Move the display through `0x701a4` (RenkuOS `d0235114cc`, Haiku `32e15a42c8`) | Taken, for every GPU from Broadwell on |
  | No overlay on Skylake and later (RenkuOS `ab50d5051b`) | Taken |
  | Kaby Lake `5926`, `5927` are mobile (RenkuOS pull request 1789) | Not taken yet: still open there, and another GPU |
  | EDID decoding stays inside its buffers (RenkuOS `e4d315d6b0`), horizontal frequency (`9c5ea08390`) | Its own pull request: the code is shared with `radeon_hd` |
  | 8-byte GTT entries in the upper half of the BAR (RenkuOS `86edef7549`) | Already in R5 since step I1b |
  | VBT array bound and entry size, brightness on Haswell and with a period of 0 (Haiku `f60dfc88e6`, `b6999bc490`, `82e9930f38`, `82ca625f57`) | Already in R5 |
  | Status page pointer typo (Haiku `9f301f8b63`) | Not taken: the page is not used |
  | HDMI on Haswell, Valleyview, Tiger Lake and Alder Lake; TMDS limits; combo PHY (RenkuOS) | Not taken: other display engines than Gen 9 |
  | LVDS panel without a readable EDID on Ironlake (RenkuOS `3d9a8713f6`), external monitor brightness over DDC/CI (`c50bed92d4`), more modes on panels of 3000 pixels and wider (`45dc2bd183`) | Not taken: useful, but new behaviour for hardware R5 cannot test now |
  | `i915_drm` in air/OS (`airos-works/linux-drm`) since 11 Dec: sound and sleep on Tiger Lake | Not taken: GPL-2.0, and not this GPU |

## How it fits together

```
Vulkan app
   │
ANV (Mesa, unchanged except the Haiku patches the RADV build already has, plus two for Intel)
   │  i915 ioctls through intel_ioctl()
R5 DRM library, Intel front end (new, MIT)
   │  R5 GPU interface calls (the same as RADV's, plus an Intel vendor block)
/dev/gpu/intel_extreme/0  ← the R5 GPU core (shared with AMD)
   │  backend table
Intel backend in intel_extreme (new files, MIT): forcewake, GGTT, PPGTT,
execlists, interrupts, reset
   │
UHD Graphics (Gen 9, render engine)
```

The display stays where it is: the `intel_extreme` accelerant in app_server sets modes. The render engine moves into the kernel driver, as on AMD.

OpenGL is Zink on ANV. iris is not built unless the owner asks. Lavapipe and llvmpipe stay installed and are used whenever the Intel GPU is off, did not pass its checks, or is not release-supported.

## Phase 0: before any Intel code

### T. What Linux does on the X1 (the reference trace)

**In plain words:** before we write a line for the Intel GPU, we record what Linux does on this exact laptop: every register it writes while starting the GPU, and every command ANV sends while drawing. Our driver is then compared with that recording, not with guesses. This is the rule that found 16 differences at once on the 5625U's HDMI.

**What Linux does on Gen 9 (from the i915 sources, to be confirmed by the trace):**

| Area | Linux i915 on Comet Lake (graphics version 9) | Sources (all MIT unless noted) |
|---|---|---|
| Probe | Reads the stolen memory base (BDSM) and the GTT size (GMCH_CTRL) from PCI config space; maps BAR0 (MMIO in the lower half, the global GTT's page table in the upper half) and BAR2 (the aperture). | `i915_driver.c`, `gt/intel_ggtt.c`, `gem/i915_gem_stolen.c` |
| Forcewake | Before it touches render or media registers, it asks the GT to stay awake: a masked write to the render, media and blitter forcewake registers, then it waits for each ack. Which register needs which domain is a per-platform table. | `intel_uncore.c` (the Gen 9 forcewake table and registers) |
| Workarounds | A list of register settings per platform: GT workarounds (MMIO), context workarounds (written into each context image), engine workarounds, and a whitelist of registers that a batch may write (`RING_FORCE_TO_NONPRIV`). ANV depends on that whitelist. | `gt/intel_workarounds.c` |
| MOCS | The cache-control table per engine and the L3 table. ANV's surface states name entries in that table, so the kernel must program the same table that ANV assumes. | `gt/intel_mocs.c` |
| GGTT | 4 GiB global address space; 8-byte entries in BAR0's upper half. It holds the ring, the context images, the hardware status page and the scanout. | `gt/intel_ggtt.c`, `gt/gen8_ppgtt.c` (PTE encoding) |
| PPGTT | A full 48-bit, four-level page table per address space; its root is written into the context image. | `gt/gen8_ppgtt.c` |
| Submission | **execlists**: the kernel writes a context descriptor into the engine's submit port (ELSP); the GPU reports context switches in the context status buffer, which sits in the hardware status page. GuC submission is not used on Gen 9 (the `enable_guc` default leaves it off there). | `gt/intel_execlists_submission.c`, `gt/intel_lrc.c` |
| Context image | A logical ring context per context; the first one is run once with the "null render state" for Gen 9 and saved as the default image for all later contexts. | `gt/intel_lrc.c`, `gt/gen9_renderstate.c`, `gt/intel_renderstate.c` |
| Fence (seqno) | The breadcrumb: a `PIPE_CONTROL` or `MI_STORE_DWORD_IMM` writes the sequence into the status page, then `MI_USER_INTERRUPT`. | `gt/gen8_engine_cs.c`, `gt/intel_breadcrumbs.c` |
| Interrupts | GT interrupt registers per engine (user interrupt, context switch); MSI. | `gt/intel_gt_irq.c`, `i915_irq.c` |
| Power | RC6 (the GT sleeps when idle) and RPS (the GPU clock follows load) through the PCODE mailbox. Without RPS the GPU runs at whatever clock the firmware left. | `gt/intel_rc6.c`, `gt/intel_rps.c` |
| Reset | Per engine: ask the engine to get ready for reset (`RING_RESET_CTL`), then the reset domain bit in `GDRST`; the full GT reset if that fails. Hang detection is a heartbeat. | `gt/intel_reset.c`, `gt/intel_engine_heartbeat.c` |
| Firmware | **None for rendering on Gen 9.** DMC (display power states; for Comet Lake the Kaby Lake DMC) belongs to the display work (#5263). GuC and HuC are not loaded by default on Gen 9. Licence of these blobs: Intel's redistributable binary licence in linux-firmware (`LICENSE.i915`), redistribution without changes allowed. | `display/intel_dmc.c`, `gt/uc/intel_uc.c` |

**The Gen 9 facts on paper** (Linux 6.18.52, `drivers/gpu/drm/i915/`, read 11 Dec 2026; the trace confirms or corrects each). `base` is the engine's MMIO base, `0x2000` for the render engine.

| What | Register or rule | Where |
|---|---|---|
| Forcewake on graphics version 9 and 10 | three domains, written as masked bits: render `0xa278` (ack `0xd84`), GT `0xa188` (ack `0x130044`), media `0xa270` (ack `0xd88`); which register needs which domain is `__gen9_fw_ranges` | `intel_uncore.c` (`IS_GRAPHICS_VER(i915, 9, 10)` branch, `__gen9_fw_ranges`), `gt/intel_gt_regs.h` |
| GuC and HuC | `enable_guc` becomes 0 for every graphics version below 12: execlists, no firmware | `gt/uc/intel_uc.c`, `uc_expand_default_options()` |
| Execlists | submit port `ELSP` `base + 0x230`, status `base + 0x234`, context status pointer `base + 0x3a0`, `RING_MODE` `base + 0x29c` with `GFX_RUN_LIST_ENABLE` (bit 15), status page `RING_HWS_PGA` `base + 0x80`, PDPs `base + 0x270` | `gt/intel_engine_regs.h`, `gt/intel_execlists_submission.c`, `gt/intel_lrc.c` |
| Timestamp (for `REG_READ`) | `RING_TIMESTAMP` `base + 0x358` | `gt/intel_engine_regs.h` |
| Register whitelist | `RING_FORCE_TO_NONPRIV(base, i)` at `base + 0x4d0 + 4i`; the Comet Lake list is `cfl_whitelist_build()` on top of `gen9_whitelist_build()` | `gt/intel_workarounds.c` |
| Workarounds | GT: `cfl_gt_workarounds_init()` (Comet Lake shares it); context: `gen9_ctx_workarounds_init()` and `cfl_ctx_workarounds_init()`; engine: the `IS_COMETLAKE` lines of the render engine list | `gt/intel_workarounds.c` |
| MOCS | `skl_mocs_table` (every Gen 9 big core, `IS_GEN9_BC`): four defined entries (0 uncached, 1 as the page table, 2 cached, 63 for L3 evictions), the other places of the 64 (`GEN9_NUM_MOCS_ENTRIES`) filled with entry 1 (`unused_entries_index = I915_MOCS_PTE`; corrected from the trace), at `GEN9_GFX_MOCS(i)` `0xc800 + 4i` for the render engine; L3 table `GEN9_LNCFCMOCS(i)` `0xb020 + 4i` | `gt/intel_mocs.c`, `gt/intel_gt_regs.h` |
| Interrupts | master `GEN8_MASTER_IRQ` `0x44200` (bit 31 enables); GT bank 0 `IMR`/`IIR`/`IER` `0x44304`/`0x44308`/`0x4430c`; render user interrupt bit 0, context switch bit 8 | `i915_reg.h`, `gt/intel_gt_irq.c` |
| Reset | `GEN6_GDRST` `0x941c`: full GT bit 0, render bit 1; before an engine reset, `RING_RESET_CTL` `base + 0xd0` bit 0 asks the engine to get ready and bit 1 says it is | `gt/intel_gt_regs.h`, `gt/intel_reset.c` |
| Null render state | `gen9_null_state`, run once on the first context | `gt/gen9_renderstate.c` (MIT, generated data) |

The licences of the files read: `gt/*` and `gt/uc/*` carry `SPDX-License-Identifier: MIT`; `intel_uncore.c` and `i915_reg.h` carry the MIT permission text without an SPDX line.

Most of these i915 files carry `SPDX-License-Identifier: MIT`. That makes facts from them (offsets, values, order) usable, and lets a single MIT file such as the Gen 9 null render state or the MOCS table be taken over with its notice and a row in `THIRD_PARTY_NOTICES.md` (`docs/GPU-ARCHITECTURE.md`, Licensing). Each file is checked for its own SPDX line before anything is taken. Nothing comes from a GPL-2.0-only file.

**The trace, concretely:**

- **Tool:** the existing stick builder `scripts/hw-trace/make-trace-stick.sh` with a current Arch Linux live ISO (the one the AMD traces used). Checked 11 Dec 2026: Arch's kernel 7.3.8 has `CONFIG_MMIOTRACE=y`, `CONFIG_DEBUG_FS=y` and i915 as a module. The trace kernel is newer than the 6.18 source read above; where they differ, the trace wins and the difference is written down. Plus a new `scripts/hw-trace/capture-intel.sh` (MIT) on the data partition. The X1 boots the stick with `modprobe.blacklist=i915` on the kernel line (not `module_blacklist=`, which also refuses an explicit `modprobe`) (a second boot entry, as the AMD stick did).
- **Before i915:** `lspci -vvnn -s 00:02.0`, the PCI config space (BDSM, GMCH_CTRL, MSI), and a read-only dump of the render-side registers through `resource0` (forcewake, ring, GT interrupt, MOCS, GDRST), as `capture-trace.sh` does for AMD.
- **i915 load under mmiotrace:** `echo mmiotrace > current_tracer`, `modprobe i915 enable_guc=0 drm.debug=0x1e` (the default, made explicit), stop the trace once the console is up. mmiotrace runs with one CPU; the script turns the others off and on again, as on AMD. Saved: the trace, `dmesg`.
- **After i915:** debugfs `dri/0/`: `i915_capabilities`, `i915_wa_registers` (the applied workarounds), `i915_engine_info`, `i915_forcewake_domains`, `i915_sseu_status` (slices, subslices, EUs), `i915_frequency_info`, `i915_rps_boost_info`, `i915_gem_objects`, `gt/uc/*` (to confirm GuC and HuC are off), and `intel_reg dump` from igt-gpu-tools (the whole register file in readable form).
- **ANV on Linux:** with the Mesa of the Arch ISO (a 26.x at the time of the trace; the exact version is saved): `vulkaninfo`, `strace -f -e trace=ioctl,mmap` of `vulkaninfo` and of `vkcube --c 60`, and `INTEL_DEBUG=bat` of the same `vkcube` run (the decoded batch buffers). This gives the exact i915 ioctl sequence ANV makes on this GPU, the answers the kernel gives it, and a reference command stream.
- **Reset:** one render engine reset through debugfs (`i915_wedged`, engine mask 1), as the last step. mmiotrace only sees mappings made while it runs, so the reset is recorded as dmesg (with the DRM debug messages) and the error state; its register writes come from `gt/intel_reset.c`.
- **No network in the logs:** the kernel line also blacklists `iwlwifi` and `btusb`, so no MAC address or network name is written.
- **Packages:** `intel-gpu-tools` (2.6, has `intel_reg`; the upstream name `igt-gpu-tools` is not Arch's), `vulkan-intel` (26.3.1, one patch release from R5's 26.3.2), `vulkan-tools` and `strace`, all in Arch's `extra` repository on 11 Dec 2026, are downloaded with their signatures onto the data partition before the stick is written, and installed on the live system with `pacman -U` (signatures checked). The live system then needs no network, and nobody types a Wi-Fi password into it.
- **Saved:** everything to the stick's `out/` folder, copied by the lead into `generated/trace-x1-gpu-<n>/`. Before anything from it is quoted or published, the lead removes the Wi-Fi and Bluetooth MAC addresses and any network names (the live system may see the owner's network).
- **Decode:** `mmio-decode.py` and `reg-fields.py` get an Intel register table (names and fields from the PRMs and the MIT i915 headers), so the trace reads as named writes in order.

**Done-check:** one folder with the mmiotrace, the decoded write list from forcewake up to the first context switch, the workaround list, the MOCS table, the topology, the ANV ioctl sequence with its answers, and the decoded `vkcube` batches. Each of the "to be confirmed" lines in the table above is marked confirmed or corrected.

**Test:** one X1 boot of the Linux stick (two if something is missing).

**What the trace showed (11 Dec 2026, `generated/trace-x1-gpu-1/`, local).** Arch 2026.12.01, Linux 7.3.6, Mesa 26.3.1. Decoded with `scripts/hw-trace/intel-regs.py` (a name table from the i915 headers) and `mmio-decode.py --names`. Of 7,016 register writes while i915 loaded, 821 are GT writes; the rest is display (DMC firmware upload, pipes, display interrupts) and belongs to #5263. In the order Linux does it:

| Step | What the trace shows |
|---|---|
| Forcewake | All three domains released, then taken: `0xa278`, `0xa188`, `0xa270` with `0x00010001`; acks read at `0xd84`, `0x130044`, `0xd88`. Confirms the table above. |
| Fences | All 32 `FENCE_REG_GEN6` pairs at `0x100000` cleared. |
| GT interrupts off | `GEN8_GT_IMR(0..3)` `0xffffffff`, `IER` 0, `IIR` cleared twice. |
| PAT | `GEN8_PRIVATE_PAT_LO` `0x40e0` = `0x00030907`, `PAT_HI` `0x40e4` = `0x3b2b1b0b`. |
| Full GT reset at load (sanitize) | **New for the plan:** before any engine is started, i915 resets the whole GT: `RING_RESET_CTL` of all four engines `0x00010001` (ask), `GDRST` `0x941c` = 1, `RING_RESET_CTL` `0x00010000` (release); then a GuC domain reset (`GDRST` = `0x20`, done even with GuC off), then the full reset once more. I1b does the same sanitize before its first fence. |
| Clock gating and GT workarounds | `GAM_ECOCHK` `0x023f0000`, `GEN9_GAMT_ECO_REG_RW_IA` `0x0004ab1b`, `MMCD_MISC_CTRL` `0x8800003c`, `GEN7_UCGCTL4` `0x02004001`, `GEN8_L3_LRA_1_GPGPU` `0x67f1427f`, `HSW_GTT_CACHE_EN` `0xf0007fff`; render engine: `GEN9_CSFE_CHICKEN1_RCS` `0x00040004`, `GEN7_FF_SLICE_CS_CHICKEN1` `0x40004000`, `GEN8_GARBCNTL` `0x29124180`, `0xb118` `0x205`. |
| L3 MOCS | `GEN9_LNCFCMOCS(0..31)` at `0xb020`: entry 0 `0x00300010`, entries 1 to 30 `0x00300030`, entry 31 `0x00100030`; written twice. |
| MOCS | 64 entries each for render `0xc800`, video `0xc900`, video enhancement `0xcb00` and blitter `0xcc00` (no second video engine on this GT2): 0 `0x09`, 1 `0x30`, 2 `0x3b`, 63 `0x37`, all others `0x30`. Written by MMIO at load, not only in the context. |
| Whitelist | Render: `0x2248`, `0x2580`, `0x7014`, `0x7304`, `0x2348` read-only with a 16-byte range (`0x10002349`), the other seven places `0x2094` (`RING_NOPID`). Blitter, video, video enhancement: `base + 0x3a8` read-only, the rest `base + 0x94`. |
| Engine start (each engine) | `RING_IMR` all masked except context switch, `RING_HWSTAM` `0xffffffff`, `RING_MODE_GEN7` `0x80008000` (run list enable, masked), `RING_MI_MODE` `0x01000000` (stop ring off, masked), `RING_HWS_PGA` = the status page's GGTT address, `RING_EMR`/`EIR`, then four `ELSP` writes (two ports, upper and lower half) to run the kernel context. |
| Interrupts on | `GEN8_GT_IER(0)` and `(1)` `0x09090909`, `IMR` `0xf6f6f6f6`; bank 2 (power) off; bank 3 `0x909`. The user interrupt is unmasked in `RING_IMR` only while someone waits (`0xfffff6f6` and back to `0xfffff6f7`). |
| Power | RC6 and RPS values (`GEN6_RC6_THRESHOLD` `0x927c`, `GEN6_RC_EVALUATION_INTERVAL` `0x1e848`, `RING_MAX_IDLE` `0xa` per engine, `GEN9_PG_ENABLE` 3, `GEN6_RC_CONTROL` `0x40000`), 17 PCODE mailbox calls. For I6. |
| GGTT | 8-byte entries in BAR0's upper half, value = physical address `| 1` (present, PAT 0). The first entries map the stolen memory the firmware's picture sits in. |
| Context workarounds | Ten registers set through the context image, not MMIO (debugfs `i915_wa_registers`): `0x2580`, `0x7004`, `0x7014`, `0x7300`, `0xe100`, `0xe180`, `0xe184`, `0xe188`, `0xe194`, `0xe4f0` with their masked values. |

ANV's ioctls (strace of `vulkaninfo` and `vkcube --wsi display`): every call in the table under "What ANV needs" was seen. Extra, and their answers on Linux: `GET_CAP` `SYNCOBJ_TIMELINE` = 1 (R5 answers 1); `I915_PERF_REMOVE_CONFIG` as a probe, answered `EINVAL` (R5 answers the same, so ANV leaves out performance queries); `I915_GEM_USERPTR` probe `EINVAL`, as read in K; `REG_READ` of `0x2358 | 1` (the render timestamp, 8-byte read); `GET_RESET_STATS` 242 times in 120 frames, so it must stay cheap. `SET_MASTER`, `DROP_MASTER`, `AUTH_MAGIC`, `SET_CLIENT_CAP` and the `MODE_*` calls come from Linux's `VK_KHR_display` path only; R5's WSI is its own and does not need them.

Not recorded: the engine reset itself. Writing `i915_wedged` produced an error capture (`GPU HANG: ecode 9:0:00000000`) but no "Resetting rcs0" line, and mmiotrace was no longer running. The full GT reset at load (above) shows the `RING_RESET_CTL` and `GDRST` handshake; an engine-only reset for I4 needs a second trace or the source (`gt/intel_reset.c`).

**The `vkcube` batches (`INTEL_DEBUG=bat`, three frames, decoded by Mesa itself).** Seven batches: one setup batch, one with the state base addresses, one per frame (three frames), and two empty batches (`MI_BATCH_BUFFER_END` only) that ANV submits only to signal a sync object. Each frame's batch has three `3DPRIMITIVE`s; the third one is predicated. What this asks of R5's Intel side:

| What the batches do | What R5 must do |
|---|---|
| Addresses: general state at 0, surface state `0xc0000000`, bindless surface state `0x140000000`, instructions `0x300000000`, dynamic state `0x3c0000000`, batches near `0x73fbf0000`, and buffers and images high in the 48-bit space, written in canonical form (`0xffffeffe...`, bit 47 set and sign-extended). | A full 48-bit, four-level PPGTT per address space; the front end turns the canonical form back into a 48-bit address before `VA_MAP`. |
| MOCS fields: index 2 (cached, field value 4) on the state base addresses and most surfaces, index 1 (page table, field value 2) on some, 0 on null surfaces. | The kernel programs the MOCS table exactly as the trace shows (above), before the first batch. |
| `MI_LOAD_REGISTER_IMM` from the user batch to `CACHE_MODE_1` `0x7004`, `GT_MODE` `0x7008` (12 times), `COMMON_SLICE_CHICKEN2` `0x7014`, `L3CNTLREG` `0x7034`, `CS_DEBUG_MODE2` `0x20d8`, `CS_CHICKEN1` `0x2580`; `MI_PREDICATE_SRC0/1` `0x2400` to `0x240c` and the command streamer's general registers `0x2600` to `0x260c` with `MI_LOAD_REGISTER_REG`/`MEM`, `MI_STORE_REGISTER_MEM`, `MI_MATH`. | Batches run unprivileged from the PPGTT, as on Linux. Of these registers, `0x2580` and `0x7014` are on Linux's whitelist (above); the others Linux does not whitelist. R5 programs the same whitelist as Linux, no more and no less. |
| `PIPE_CONTROL` with a post-sync immediate write (19 times), `MI_STORE_DATA_IMM`, `MI_COPY_MEM_MEM`. | Nothing extra: these write into ANV's own buffers. |
| Empty batches to signal a sync object. | `CS_SUBMIT` accepts a batch of one `MI_BATCH_BUFFER_END`, and its fence signals as for any other batch. |
| The first batch sets `PIPELINE_SELECT` 3D and the defaults of every 3D state, so each context starts from the kernel's default context image. | The default context image is made the way Linux makes it (the null render state run once, step T table). |

### K. Check Mesa 26 and design the front end (desk work)

**In plain words:** we check in the Mesa 26 source that ANV still supports this GPU, and write down, call by call, how each Linux call that ANV makes becomes one of our calls.

**Checked on paper, 11 Dec 2026, against Mesa 26.3.2** (the version of R5's Mesa 26 round, branch `claude/mesa-26`) and Mesa's `main` of that day:

- **ANV still takes this GPU.** `anv_physical_device_try_create()` (`src/intel/vulkan/anv_physical_device.c`) refuses only `devinfo.ver < 9` (left to `hasvk`) and `ver > 30`. `include/pci_ids/iris_pci_ids.h` lists `CHIPSET(0x9b41, cfl_gt2, "CML GT2", "Intel(R) UHD Graphics")`. `meson.options` still offers `intel` and `intel_hasvk` as separate Vulkan drivers. No `INTEL_FORCE_PROBE` is needed. Intel's "legacy" status for Gen 9 is about its own Windows driver, not Mesa.
- **The probe also needs:** a render node in `drmGetDevices2` (`available_nodes` with `DRM_NODE_RENDER`), bus type PCI, vendor `0x8086`, and `I915_PARAM_HAS_CONTEXT_ISOLATION` (`src/intel/dev/i915/intel_device_info.c`). The R5 library already reports the first three for RADV; isolation comes from M5's address space per file.
- **The kernel features ANV demands are unchanged** from 25.3.6 (`src/intel/vulkan/i915/anv_device.c`, the list above the table).
- **The ioctl list** of the i915 files of ANV and `src/intel/common` and `src/intel/dev` has 75 names in both 25.3.6 and 26.3.2. Two differences: 26.3.2 adds `I915_PARAM_HUC_STATUS` (video, answered as "no HuC"), and `DRM_IOCTL_I915_GEM_WAIT` is no longer in those files (where it went is checked when the front end is written). The table below is from 25.3.6 with those two changes.
- **New in 26:** a virtio-gpu native-context path (`intel_virtio_init_fd()`); on a real render node it returns 0 and changes nothing.
- **Found in the 26.3.2 source** (`src/intel`, paths below relative to it):
  - The i915 calls ANV makes at run time, outside tests and the virtio path, are 30 names: `GEM_CLOSE`, `I915_GEM_CONTEXT_CREATE(_EXT)`, `CONTEXT_DESTROY`, `CONTEXT_GETPARAM`/`SETPARAM`, `I915_GEM_CREATE(_EXT)`, `EXECBUFFER2`, `GET_APERTURE`, `GET_TILING`/`SET_TILING`, `GEM_MMAP`/`MMAP_OFFSET`, `SET_CACHING`, `USERPTR`, `VM_CREATE`/`VM_DESTROY`, `GETPARAM`, `GET_RESET_STATS`, `I915_QUERY`, `REG_READ`, `PRIME_FD_TO_HANDLE`/`HANDLE_TO_FD`, `SYNCOBJ_CREATE`/`DESTROY`/`WAIT`/`TIMELINE_WAIT`. The other sync-object calls come from Mesa's common Vulkan runtime and go through libdrm, as for RADV. `GEM_WAIT`, `GEM_BUSY`, `GEM_MADVISE` and `GEM_SET_DOMAIN` appear only in tests and in the virtio path: ANV does not need them.
  - **One address space per file fits.** Every `VkDevice` opens its own file (`vulkan/anv_device.c:932`) and makes one VM in it (`anv_i915_device_setup_vm()`, `vulkan/i915/anv_device.c`). `VM_CREATE` answers the file's address space; a second one in the same file does not happen.
  - **The sync-file check** (`i915_gem_supports_dma_buf_sync_file()`, `common/i915/intel_gem.c`): a small `GEM_CREATE`, `PRIME_HANDLE_TO_FD`, then `DMA_BUF_IOCTL_EXPORT_SYNC_FILE` on that dma-buf fd. The library answers it on the local fd of the M11 sharing path.
  - **User pointers:** `has_userptr()` (`dev/i915/intel_device_info.c`) makes a `USERPTR` call with a bad pointer and expects `EINVAL`. Any other answer, such as `ENOTTY`, turns `VK_EXT_external_memory_host` off (`has_userptr_uapi`). So phase 1 needs no user-pointer support.
  - **The CPU map:** `MMAP_GTT_VERSION` 4 or more selects `MMAP_OFFSET`; ANV then calls `mmap()` on the device file (`vulkan/i915/anv_kmd_backend.c:192`). That line gets the R5 map patch, as RADV's `haiku-bo-cpu-map.patch` does.
  - **Every ioctl** goes through `intel_ioctl()` (`common/intel_gem.h:82`), which calls `ioctl()` directly: the second patch point, as `haiku-os-drm-ioctl.patch` is for RADV.
  - **Tiling** is only asked for imported and exported buffers (`anv_device_get_bo_tiling()`, `vulkan/anv_allocator.c`); the library keeps the value per buffer.
  - **Context isolation** must be reported (`vulkan/anv_physical_device.c:3075`), or ANV refuses the device.
- **Still open for step K:** the strace of step T, to confirm the order and the answers on the hardware.

**Done-check:** the mapping table below, every row confirmed or corrected, in this document. Desk work only.

## What ANV needs from the kernel, and how R5 answers

**In plain words:** ANV speaks Linux's i915 language. Our library translates each sentence into a call of the R5 GPU interface. Most map onto calls we already have. What is Intel-only goes into an Intel information block at the end of `GET_INFO`. The first proof needs no new kernel call. That is still to be confirmed in step K.

ANV refuses a device unless `GETPARAM` reports: `HAS_WAIT_TIMEOUT`, `HAS_EXECBUF2`, `MMAP_VERSION ≥ 1`, `HAS_EXEC_SOFTPIN`, `HAS_EXEC_FENCE_ARRAY`, `HAS_EXEC_ASYNC`, `HAS_EXEC_CAPTURE`, `HAS_EXEC_TIMELINE_FENCES`, and the dma-buf sync-file import and export (`anv_i915_physical_device_check_kernel_features()`, `src/intel/vulkan/i915/anv_device.c`, the same in Mesa 25.3.6 and 26.3.2).

| ANV calls (i915) | R5 answer | New? | I3a (`r5_translate_i915.c`) |
|---|---|---|---|
| `drmGetVersion` (driver name `i915`), `drmGetDevices2` | Common library: the render node `/dev/gpu/intel_extreme/<n>`, PCI bus info from `GET_INFO` | Library: name per vendor | Answered: `i915` 1.6 on an Intel file (the vendor comes from `GET_INFO`, per fd); `drmGetDevices2` also walks `/dev/gpu/intel_extreme` |
| `I915_GETPARAM`: `CHIPSET_ID`, `REVISION`, `CS_TIMESTAMP_FREQUENCY`, `EU_TOTAL`, `SLICE_MASK`, `SUBSLICE_MASK`, the `HAS_*` list above | From the Intel vendor block; the `HAS_*` answers are fixed in the front end | Vendor block | Answered. The ANV list is 1; `HAS_ALIASING_PPGTT` 2 (full), `MMAP_GTT_VERSION` 5 (a part of a buffer can be mapped, so ANV puts small allocations together in 2 MB buffers, #6383), `HAS_CONTEXT_ISOLATION` the engine classes, `HAS_USERPTR_PROBE` and `HAS_CONTEXT_FREQ_HINT` 0, `HUC_STATUS` `EOPNOTSUPP` and `PXP_STATUS` `ENODEV` as the trace shows; no scheduler, no sync_file fences on `EXECBUFFER2`, no GPU reset until I4 |
| `I915_QUERY`: `TOPOLOGY_INFO`, `ENGINE_INFO`, `MEMORY_REGIONS` | Built from the vendor block (fuse masks, the engines present, system memory only) | Vendor block | Answered, in Linux's layout (the topology of the trace: 3 slices of 4 subslices of 8 EUs possible, slice 0 with subslices `0x7`); one system region with `GET_INFO`'s GTT size and usage |
| `I915_QUERY`: `HWCONFIG_BLOB`, `GEOMETRY_SUBSLICES`, `GUC_SUBMISSION_VERSION` | The answer Linux gives on Gen 9 (from the strace) | No | Answered: `-ENODEV` in the item's length, as on Gen 9 (`PERF_CONFIG` too) |
| `GEM_CONTEXT_CREATE_EXT` (`ENGINES`, `RECOVERABLE`, `PRIORITY`), `CONTEXT_SETPARAM` / `GETPARAM` (`VM`, `GTT_SIZE`), `CONTEXT_DESTROY` | `CTX_CREATE` / `CTX_DESTROY`; the parameters are kept in the library | No | Answered. Each i915 context holds a `CTX_CREATE` of the kernel's context 1; the default context 0 gets one at its first batch. Engines are checked against the vendor block. A priority above the default is `EPERM` (Linux without `CAP_SYS_NICE`: there are no priorities in R5); `PROTECTED_CONTENT` on is `ENODEV`; `SSEU` can be read, not set |
| `GEM_VM_CREATE` / `VM_DESTROY` | The file's one address space (M5: one per open render node). ANV opens one file per `VkDevice`, so one address space per file fits. A second VM in one file is refused the way Linux refuses one too many; checked in K | No | Answered: id 1; a second live one is `EBUSY`. A reused fd number (the old file closed with its VM) is found by the fence block's generation and starts clean |
| `GEM_CREATE` / `GEM_CREATE_EXT` (`MEMORY_REGIONS`, `NEEDS_CPU_ACCESS`), `GEM_SET_CACHING` | `BO_CREATE` in GTT (no VRAM on this GPU); the caching mode as a flag bit | A flag bit at the end, if `R5_GPU_BO_WC` is not enough | Answered with `BO_CREATE` in GTT, size rounded to 4 KiB. No flag bit was needed: the GPU shares the CPU's LLC, so every caching mode is coherent; the mode is kept per buffer for `GET_CACHING`. `NEEDS_CPU_ACCESS` without local memory is `EINVAL` and `SET_PAT` `ENODEV`, as Linux on Gen 9 |
| `GEM_MMAP_OFFSET` (`WB`, `WC`, `FIXED`), then `mmap` | `BO_MAP`, with a Mesa patch like RADV's `haiku-bo-cpu-map.patch` | Mesa patch | Answered: `WB` and `WC` give a token offset (`handle << 12`); `GTT`, `UC` and `FIXED` `ENODEV`. The map itself is `r5_bo_cpu_map(fd, handle)`: the Mesa patch is I3b's. Legacy `GEM_MMAP` is answered with `r5_bo_cpu_map` too |
| `GEM_CLOSE` | `VA_UNMAP` (if bound), `BO_FREE` | No | Answered, in that order |
| `GEM_EXECBUFFER2` with `NO_RELOC`, `HANDLE_LUT`, softpinned objects, `FENCE_ARRAY` / timeline fences | Each object at ANV's own address is bound once with `VA_MAP` (the library remembers what is bound); one `CS_SUBMIT` with the batch address and the render ring; the fences as `CS_SUBMIT` dependencies and syncobj signals | No (`ring` selects the engine) | Answered. The canonical address is turned into 48 bits before `VA_MAP`; a moved object is unmapped and mapped again. Refused as Linux refuses them: relocations, an unpinned or non-canonical object, `NEEDS_GTT`, `NEEDS_FENCE`, `PAD_TO_SIZE`, a duplicate, `SECURE` (`EPERM`). Refused because R5 has no such thing: sync_file in and out fences, `FENCE_SUBMIT` (ANV does not ask, `HAS_EXEC_FENCE` is 0), more than 8 waits or 8 signals (the kernel's list, as on AMD) |
| `GEM_WAIT`, `GEM_BUSY`, `GEM_MADVISE`, `GEM_SET_DOMAIN` | Not called by ANV in 26.3.2 (only tests and virtio). If a later Mesa calls them: the library knows the last sequence that used each buffer (it sees every exec object list) and asks `FENCE_WAIT` | No | Answered that way already, so a later Mesa needs nothing: the fence block first, then `FENCE_WAIT`; `MADVISE` says retained (R5 never takes pages back) |
| `REG_READ` (the render engine's `TIMESTAMP`) | `READ_REG` with that register on the Intel allow-list | Allow-list entry | Answered for `0x2358` with or without `I915_REG_READ_8B_WA`: high, low, high from `0x235c` and `0x2358`. The allow-list itself is I2b's |
| `GET_RESET_STATS` | The lost and reset state the core already keeps (as `AMDGPU_CTX_OP_QUERY_STATE2` does today); ANV calls it about twice per frame | No | Answered from the fence block without an ioctl while the file is not lost; then `GET_INFO`: guilty is `batch_active`, lost alone `batch_pending` |
| `GET_CAP` (`SYNCOBJ_TIMELINE`), `I915_PERF_REMOVE_CONFIG` probe | 1; `EINVAL` (no performance queries), as Linux answers on this GPU (trace) | No | Answered (`GET_CAP` in the common part); `PERF_OPEN` and `ADD_CONFIG` `ENODEV` |
| `SYNCOBJ_*` | The common sync-object calls, unchanged | No | Common part, unchanged. Found while writing I3a: the core `SYNCOBJ_*` and `MODE_*` numbers lie above `0x40`; only `0x40` to `0x9f` is a driver's, so the front end passes the rest on |
| `PRIME_HANDLE_TO_FD` and the dma-buf sync-file ioctls | The M11 sharing path (`BO_EXPORT`, the local fd) and a sync file that stands for a syncobj point, in the library | Library | Answered: the export as for RADV; `DMA_BUF_IOCTL_EXPORT_SYNC_FILE` gives a local fd for the file's last submit, `IMPORT_SYNC_FILE` waits for it. An import (`PRIME_FD_TO_HANDLE`) is put in the address space with `BO_IMPORT`'s size |
| `GEM_USERPTR` (`VK_EXT_external_memory_host`) | Not in phase 1: the probe call gets `ENOTTY`, not `EINVAL`, and ANV leaves the extension out (checked on paper, see K). Later: a new call at the end, wired pages as air/OS does | Later, new call | Answered `ENOTTY`, so the extension stays off. Not answered in phase 1, for the reason in the second column |
| `GEM_SET_TILING` / `GET_TILING`, `GET_APERTURE` | The answers for a linear, softpin-only client; the WSI is R5's own | No | Answered: tiling kept per buffer, no bit-6 swizzle; the aperture is the vendor block's global GTT (4 GiB) |

Mesa patches for ANV, in `distro/mesa/patches`: route `intel_ioctl()` through `drmIoctl` on Haiku (the same reason as `haiku-os-drm-ioctl.patch`), and the CPU map. The symbol check of the libdrm update steps runs on the ANV ICD too.

**As written in step I3b (11 Dec 2026, not compiled yet).** Reading ANV in 26.3.2 for the two patches found four more things a Haiku build needs, so there were six patches; the first compile (12 Dec) needed two more, so there are eight, all applied by `build-radv.sh` with a grep guard, in this order after the RADV ones:

| Patch | What it does |
|---|---|
| `haiku-anv-libdrm-dep.patch` | Looks libdrm up when ANV is enabled, as `haiku-libdrm-dep.patch` does for RADV; without it `drmIoctl` and the syncobj helpers are not linked |
| `haiku-anv-intel-ioctl.patch` | `intel_ioctl()` (`src/intel/common/intel_gem.h`) calls `drmIoctl` on Haiku. Every i915 request of ANV goes through it, including the sync-file probe `DMA_BUF_IOCTL_EXPORT_SYNC_FILE` / `IMPORT_SYNC_FILE` on the fd of an exported buffer (`i915_gem_supports_dma_buf_sync_file()`), so the front end (I3a) sees that fd too, not only the render node |
| `haiku-anv-bo-cpu-map.patch` | `i915_gem_mmap()` maps with `r5_bo_cpu_map` for both the `MMAP_OFFSET` and the legacy path, so the front end does not have to answer `MMAP_GTT_VERSION` in a particular way. `anv_device_unmap_bo()` does not `munmap` the kernel's area: slab buffers share their parent's handle and so the same area, and the kernel deletes it with the buffer (the same contract as `r5_bo_cpu_unmap`). `VK_EXT_map_memory_placed` is not offered on Haiku |
| `haiku-anv-errno-nonzero.patch` | `intel_i915_query()` and `anv_gem_handle_to_fd()` return `-errno`, positive on Haiku, and their callers test `< 0`; the same fault as RADV's `haiku-errno-nonzero.patch` |
| `haiku-anv-state-table.patch` | ANV's state table asked for a 1 GiB anonymous file. Haiku has no memfd, so Mesa falls back to a file in a temporary folder, and BFS has no sparse files. On Haiku the table reserves the range once with anonymous `MAP_NORESERVE` memory |
| `haiku-anv-no-syscall-h.patch` | `anv_gem_stubs.c` includes `sys/syscall.h`, which Haiku does not have, and does not use it |
| `haiku-vk-image-drm-modifier.patch` | The common `vk_image` keeps `drm_format_mod` only on Linux and the BSDs; ANV reads it without a guard. Haiku gets the field and the common `GetImageDrmFormatModifierPropertiesEXT`; RADV and Lavapipe only gain an unused field |
| `haiku-futex.patch` | Replaced `haiku-anv-futex.patch` on 12 Dec 2026. `util/futex.h` had no futex on Haiku, and where a pool grows `anv_allocator.c` waits with `futex_wait`. R5 now has a futex (`r5_futex_wait()`, `r5_futex_wake()`, `docs/KERNEL.md`, "Futex"), and this patch gives `util/futex` a Haiku branch, so ANV, `simple_mtx` and the `util_queue` fences use it |

For the front end (I3a): `I915_QUERY` items with an error must have a negative `length` as Linux writes it (`-EINVAL` as Linux's value, not Haiku's negative `EINVAL` negated), because `intel_i915_query_flags()` returns `item.length` when it is `< 0`.

ANV needs one build dependency RADV did not: its internal shaders are OpenCL C, compiled during the build by Mesa's `mesa_clc` and `vtn_bindgen2`. In a cross build they must run on the build machine, so `distro/mesa/build-mesa-clc.sh` builds them for Linux from the same tarball, against Ubuntu's LLVM and Clang 21, SPIRV-LLVM-Translator and SPIRV-Tools (unpacked from the packages, no root), and the cross build uses them with `-Dmesa-clc=system`. No new Python module: ANV's generators need only mako, which the RADV build already has. Licences: `docs/LICENSING.md`. ANV has no R5 window surface yet (no `wsi_common_haiku.cpp` in its build, as RADV has through `haiku-radv-view-surface.patch`): presenting to a window is I3c.

**The Intel vendor block** (`r5_gpu_intel_info`, version 1, its own size field): PCI device and revision, graphics version (`90`), platform; slice, subslice and EU masks (from the fuse registers, as i915 reads them); EU total; CS timestamp frequency; GTT size (48-bit); engines present; LLC present; the MOCS table version the kernel programmed. Only values read from the hardware or a cited source; a new Gen 9 device is one row in the device table.

**The backend table** gets Intel needs as new entries at the end, never changes to existing ones:

- page tables in system memory (the core today takes them from the VRAM pool; a device with `vram_bytes` 0 needs another source);
- address spaces without VMIDs (a context image carries its page-table root; the AMD VMID entries stay null for Intel);
- an engine reset next to `reset_mode2`.

The core's own changes (a device without VRAM) are made vendor-neutral, so the next vendor gets them too.

### I3a: what the kernel and Mesa must match

The front end (`distro/graphics/libdrm-r5/r5_translate_i915.c`) assumes the following. The host test's fake interface checks each one (`scripts/test-r5-i915.c`).

For I2b (the kernel):

- `GET_INFO` on an Intel file: `vendor` `0x8086`, `timestamp_hz` the command streamer's timestamp (12 MHz on the trace), `gtt_bytes` and `gtt_usage` the memory buffers come from, and the vendor block `r5_gpu_intel_info` (`r5_gpu.h`) after `r5_gpu_info` when the caller's buffer is large enough. The block's topology, engines, `ppgtt_bytes` (`1 << 48`) and `ggtt_bytes` are what `GETPARAM`, `QUERY` and `GET_APERTURE` report.
- `VA_MAP` and `VA_UNMAP` on Intel: context 1, any 4 KiB-aligned address from 4 KiB up to `1 << 48`, never the canonical form (the library strips bits 48 to 63). The AMD check `r5_vm_va_fits` must become per vendor.
- `READ_REG` on Intel: an allow-list of `0x2358` and `0x235c` (`R5_GPU_INTEL_REG_TIMESTAMP`, `_HI`).
- `CS_SUBMIT`: `ring` is the vendor block's `engine[].ring`; render is ring 0 (`R5_GPU_INTEL_RING_RENDER`). One batch per submit, its address and length in dwords; at most 8 waits and 8 signals.
- `FENCE_PAGE` as on AMD: the library uses it for `GET_RESET_STATS`, `GEM_WAIT` and to tell a reused fd number from the file it knew.

For I3b (Mesa):

- Every `intel_ioctl()` goes through `drmIoctl`, also on a dma-buf fd (the sync-file check), so the library sees it.
- The `mmap()` after `MMAP_OFFSET` becomes `r5_bo_cpu_map(fd, bo->gem_handle, ...)`; the offset is only a token. `munmap` must not delete the area (`r5_bo_cpu_unmap` does nothing, as for RADV).

### I3c: the whole ANV path against the trace (13 Dec 2026, not built yet)

**In plain words:** before the X1 boot, the whole path from ANV down to the engine was put next to what Linux does in the trace. Seven things differed. All seven are fixed in one change; what still differs on purpose is listed below with the reason.

Compared: every i915 call in `strace-vulkaninfo.txt` and `strace-vkcube.txt` against the I3a front end (each one is answered, see the table above); the batches of `vkcube-bat.txt` against what the kernel gives a batch (PPGTT, unprivileged, the same whitelist, the same MOCS and PAT); and the context and request of a file against `gt/intel_lrc.c` and `gt/gen8_engine_cs.c` and the trace's engine start.

| # | Difference | Linux | Fixed in I3c |
|---|---|---|---|
| 1 | Every file context started with its restore inhibited, so it inherited the 3D and register state of whatever ran before it, from another program too | `lrc_init_state()`: a new context is a copy of `engine->default_state`, the image the record-defaults context saved after the context workarounds and the null render state ran, and its restore is not inhibited (table row "The first batch sets `PIPELINE_SELECT` 3D … from the kernel's default context image") | `intel_gpu_record_default()`: after the first passed fence, the kernel context's saved image is kept (once per boot; a reset keeps it, as Linux keeps it). `intel_gpu_vm_context()` copies it, clears the PPHWSP, rewrites the LRI offsets without closing the list, and does not inhibit the restore. Syslog: `intel_fence: default context: recorded` |
| 2 | ANV had no R5 window surface, so a window could only use Lavapipe | — | `haiku-anv-view-surface.patch`: the same `VK_RFIVE_view_surface` as RADV (`wsi_common_haiku.cpp` in ANV's build, the extension filtered at instance creation, the graphics queue families handed to the WSI) |
| 3 | EGL read `gpu`, `gpu_opengl` and `gpu_opengl_fail` only from the `radeon_hd` settings (#5335) | — | `haiku-egl-driver-settings.patch`: the settings of the driver whose render node EGL uses (`/dev/gpu/<driver>/<n>`); `radeon_hd` when there is no node |
| 4 | The WSI read `gpu_present` only from the `radeon_hd` settings | — | `wsi_common_haiku.cpp`: the settings of the driver of `/dev/gpu/<driver>/0` |
| 5 | Zink needed `R5_GPU_CAP_AVAILABLE` even with `gpu_opengl true` named, so it could never run on a GPU that is not release-supported; the WSI already accepted a named `gpu_present true` | — | A named `gpu_opengl true` uses a GPU that renders (`R5_GPU_CAP_RENDER`, not lost) without the availability bit. Without the line, only the bit counts, as since M10. This also holds for the AMD GPUs that are not release-supported (`0x1636`, `0x1638`) |
| 6 | The published `libdrm-2.4.134-1` was built before I3a, so it has no Intel front end; the image has no `mesa_anv` | — | `build-gpu-packages.py`: libdrm `-2`, Mesa `-4` (WSI, EGL, ANV; `-3` is main's faster present, #5355, which `-4` includes), `mesa_anv` requires libdrm `-2` and is on the image. Building, publishing and pinning them is the lead's step (checklist in the PR) |
| 7 | The self-test had no Vulkan stage on Intel, and its window stages wrote to `/boot/home`, which belongs to root since 9 Dec (#5352) | — | On Intel: `vulkaninfo --summary`, `VulkanTeapot --window --seconds 10`, then the VulkanTeapot pixel stages, the GL stages and the window stages as on AMD; every window file goes to the person's `~/config/cache` |
| 8 | Found on the X1 stick (13 Dec 2026), not in the trace because Linux's path fits: ANV keeps the render node path in `char path[20]` (`anv_private.h`), enough for `/dev/dri/renderD128`. `/dev/gpu/intel_extreme/0` is 24 characters, so `snprintf()` cut it to `/dev/gpu/intel_extr` and `anv_CreateDevice()`'s second `open()` failed (`VK_ERROR_INITIALIZATION_FAILED`); vulkaninfo, VulkanTeapot, Zink and the WSI test all stopped there | — | `haiku-anv-device-path.patch`: `path[64]`. RADV keeps no copy of the path |

Still different on purpose:

- The blitter, video and video-enhancement engines are not started and get no whitelist (#5282). ANV on Gen 9 uses only the render engine.
- The user interrupt stays unmasked while the interface runs; Linux unmasks it only while someone waits. The effect is more interrupts, not other results.
- Only ELSP port 0 is used, so nothing is preempted (I2b).
- No RC6 or RPS: the GPU runs at the clock the firmware left (step I6).

The stick step: `boot-next i3c` (or a plain `boot-next` after Intel boot 3) writes Intel boot 4: `intel_ring`, `intel_fence`, `intel_kernel`, `gpu_render`, `gpu_selftest`, `gpu_present` and `gpu_opengl` true. `check` then looks for the recorded default context, `vulkaninfo` naming `Intel(R) UHD Graphics (CML GT2)` next to llvmpipe, VulkanTeapot's window and pixels on Intel, and GLTeapot through Zink on Intel. A plain `boot-next` after boot 4 removes the settings file, so the next boot is the switches-off boot: no render node, Lavapipe as before.

### I3d: the library and Mesa against Linux, call by call (13 Dec 2026, not built yet)

**In plain words:** the X1 stick (boot 64) showed VulkanTeapot's window with no frames. The cause was in the shared part of the library, not in the Intel part: a call that hands a sync object to another program as a file was missing, for every vendor. While fixing it, every call ANV and the window code make was put next to what Linux 6.18 answers. This section is the library and Mesa half of that comparison; the kernel half is its own section. It overrides the I3a cells above where they differ (sync-file fences on `EXECBUFFER2`, the dma-buf sync files).

**What went wrong on boot 64.** Step I3a made the library answer the dma-buf sync-file calls, because ANV refuses a device without them. Mesa's window code runs the same check (`wsi_drm_check_dma_buf_sync_file_import_export()`), found it passing, and from then on every present exported a sync file from a semaphore (`DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD` with `EXPORT_SYNC_FILE`, nr `0xc1`, `ENOSYS`: errno -2147454967 in the log) and imported it into the image's dma-buf. Both failed, so no frame was presented. The same would have happened on AMD with libdrm `-2`: Mesa offers the sync-file export on every syncobj driver. "zero-copy off: refused" on that boot is a separate thing: app_server ran on Lavapipe (the X1 is not release-supported and the boot had no I7 settings), so it refuses a GPU buffer; that is the expected answer.

**What changed.**

- Kernel (`r5_gpu.h`, `r5_gpu_core.cpp`, both vendors): a new call at the end, `R5_GPU_SYNCOBJ_FENCE` (`+ 38`; first `+ 35`, which the GPU sensor calls took on `main`). `GET` returns the ring sequence after which a syncobj point is signalled (0: now); `SET` hangs a syncobj point on a ring sequence, as `SYNCOBJ_TRANSFER` hangs it on a job. Ring sequences belong to the device and retire in order, so a sequence is a fence any file of that device can wait for. No shipped call changed.
- Library, common part (`r5_translate.c`, every vendor): a sync file is a local fd that stands for one ring sequence of one device (vendor, device id and PCI place, so a reused fd number is seen). `SYNCOBJ_HANDLE_TO_FD` and `FD_TO_HANDLE` are implemented, with sync files and with opaque fds; the dma-buf calls make and take the same sync files. On a kernel without the new call the library falls back to a wait and a CPU signal.
- Mesa (`wsi_common_haiku.cpp`, every vendor): the window code never takes the dma-buf implicit-sync path. R5 has no implicit sync; the copy path and the zero-copy path sync on the present mark. That is what Mesa found before I3a, so AMD presents exactly as before.
- Intel front end (`r5_translate_i915.c`): the sync-file fences of `EXECBUFFER2`, and the order and values below where R5 differed from Linux.
- Probe answers that are Linux's answer on this hardware are no longer printed on every start (only with `gpu_trace`): `USERPTR` `ENOTTY`, `CONTEXT_SETPARAM` `PRIORITY` above the default `EPERM`, `GETPARAM` `HUC_STATUS` `EOPNOTSUPP`, `PXP_STATUS` / `OA_TIMESTAMP_FREQUENCY` / `MMAP_GTT_COHERENT` `ENODEV`, `PERF_REVISION` `EINVAL`, and the `PERF_*` calls. An unknown parameter is still printed.

**The table.** Linux: `drivers/gpu/drm/drm_syncobj.c` and `drivers/gpu/drm/i915/gem/*` of 6.18, Mesa 26.3.2. "Before" is the library of #5359.

| Call | Linux 6.18 | R5 before | R5 now |
|---|---|---|---|
| `SYNCOBJ_HANDLE_TO_FD`, `EXPORT_SYNC_FILE` (Mesa: every `VkSemaphore` / `VkFence` SYNC_FD export, the WSI, Zink) | `pad` or unknown flags `EINVAL`; `point` only with `TIMELINE`; unknown handle `ENOENT`; no fence at that point `EINVAL`; else a sync file | `ENOSYS`, "not translated" | Same as Linux, through `SYNCOBJ_FENCE GET`; a signalled point gives a sync file that is done |
| `SYNCOBJ_FD_TO_HANDLE`, `IMPORT_SYNC_FILE` | Same checks; not a sync file `EINVAL`; unknown handle `ENOENT`; point 0 replaces the fence, another point adds a timeline point | `ENOSYS` | Same checks; `SYNCOBJ_FENCE SET`. A sync file of another device is waited for on the CPU first. Binary: the point joins the job, as `SYNCOBJ_TRANSFER` does, so a later job that also lists the syncobj still holds it (Linux replaces the fence) |
| `SYNCOBJ_HANDLE_TO_FD` / `FD_TO_HANDLE`, opaque | Unknown handle `EINVAL`; the fd holds a reference; import gives a new handle to the same object, in any file that gets the fd | `ENOSYS` | Export checks the handle. Import on the same file gives the same handle again, counted, so `SYNCOBJ_DESTROY` of one keeps the other. Differs on purpose: on another file `EINVAL` (a kernel syncobj belongs to one file, and a local fd never leaves the process); the fd holds no reference, so after the last handle is destroyed an import is `EINVAL` |
| `SYNCOBJ_DESTROY` | `pad` `EINVAL`; unknown handle `EINVAL` | `pad` not checked | `pad` checked; a counted handle only drops the count |
| `SYNCOBJ_CREATE`, `WAIT`, `TIMELINE_WAIT`, `RESET`, `SIGNAL`, `TIMELINE_SIGNAL`, `QUERY`, `TRANSFER` | — | Common part since M5 | Unchanged (AMD path) |
| `DMA_BUF_IOCTL_EXPORT_SYNC_FILE` / `IMPORT_SYNC_FILE` (ANV's start check; WSI) | The dma-buf's implicit fences | A sync file of the exporting file's last submit; import waits on the CPU | Same model, now the shared sync file (sequence and device); import still waits on the CPU, because R5 has no implicit sync. The WSI no longer calls them |
| `EXECBUFFER2` `FENCE_IN` / `FENCE_SUBMIT` / `FENCE_OUT` (rsvd2) | Both IN and SUBMIT `EINVAL`; an in-fence that is no sync file `EINVAL`; OUT puts a new sync file in the high half of `rsvd2` and keeps the low half | Refused (`EINVAL`); `HAS_EXEC_FENCE` 0 | As Linux. `FENCE_IN` is waited for before the submit, as the kernel waits for a syncobj before it writes the ring; `FENCE_SUBMIT` is true already (a sync file is made after its batch is in a ring). `HAS_EXEC_FENCE` and `HAS_EXEC_SUBMIT_FENCE` 1. ANV 26.3.2 does not use them (iris and old Mesa do) |
| `EXECBUFFER2` `FENCE_ARRAY` / `TIMELINE_FENCES` | — | Answered (I3a) | Unchanged |
| `GEM_SET_DOMAIN` | Domain checks first (`EINVAL`), no read domain returns 0, then the handle (`ENOENT`) | Handle first | Linux order |
| `GEM_SET_CACHING` | The mode first (`EINVAL`), then the handle; `DISPLAY` is write-through only with `HAS_WT` (Haswell GT3e), else `NONE` | Handle first; `DISPLAY` kept | Linux order; `DISPLAY` stored and reported as `NONE` |
| `GEM_SET_TILING` | Handle, then `i915_tiling_ok()`: Gen 7+ pitch at most 2048 × 128, a whole number of tiles (X 512 bytes, Y 128), not 0; `NONE` clears the stride | Any stride | Linux's check |
| `GEM_MMAP` (legacy) | Flags other than `WC` `EINVAL`; `pad` not looked at | `pad` ≠ 0 `EINVAL` | `pad` ignored |
| `GEM_CREATE_EXT` `MEMORY_REGIONS` | An unknown or repeated region `EINVAL` | Repeated system region accepted | `EINVAL` |
| `GEM_USERPTR` (ANV probe with size 0) | `EINVAL` on CML (`has_userptr`: ANV offers `VK_EXT_external_memory_host`) | `ENOTTY`, printed | `ENOTTY`, not printed. Differs on purpose: user pointers need wired user pages in the shared kernel core; left for a later step, issue to open |
| `CONTEXT_SETPARAM` `PRIORITY` (ANV probe LOW … REALTIME on context 0) | Above the default without `CAP_SYS_NICE`: `EPERM` (trace) | Same, printed | Same, not printed. `HAS_SCHEDULER` stays 0 (Linux CML: priority scheduling); R5 has one ring in order and ignores priorities |
| `CONTEXT_SETPARAM` / `GETPARAM`, other parameters | `BANNABLE` 0 without `CAP_SYS_ADMIN` `EPERM`; `RINGSIZE`, `BAN_PERIOD`, `NO_ZEROMAP`, `ENGINES` and `VM` after create `EINVAL`; `LOW_LATENCY` without GuC `EINVAL` | `RINGSIZE` and `SSEU` set `ENODEV` | Unchanged; `RINGSIZE` stays `ENODEV` at create (Linux accepts it there; ANV does not set it) |
| `GETPARAM` `HUC_STATUS`, `PERF_REVISION` | `EOPNOTSUPP` (trace); a revision (OA perf) | `EOPNOTSUPP`; `EINVAL`, printed | Same answers, not printed. `PERF_REVISION` `EINVAL` is a kernel without OA perf, so ANV offers no performance queries |
| WSI present (`wsi_common_haiku.cpp`) | dma-buf implicit sync where the compositor has no explicit sync | Mesa took the implicit-sync path after I3a: 0 frames | The implicit-sync check answers "not present", as before I3a; the present mark is the sync |

**Rebuild order** (the lead's step): the kernel drivers (`radeon_hd` and `intel_extreme`, both build `r5_gpu_core.cpp`), then libdrm `2.4.134-2`, then Mesa `-4` against it (the WSI change), then the image. No new libdrm export, so `scripts/check-libdrm-symbols.py` is unchanged. A library on an older kernel still works: the sync files fall back to a CPU wait.

**Tested:** the host test (`scripts/test-r5-i915.sh`, which also runs the fence-page test of the AMD path) covers the new calls against a fake kernel. Not built with jam, not run in QEMU or on a stick.

## Where the code goes, and the licences

| Part | Where | Licence |
|---|---|---|
| `intel_extreme` kernel driver | Copied into `distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/`, as `radeon_hd` is; Haiku's header kept, R5 changes in SPDX snippets | Haiku MIT, R5 snippets MIT |
| Intel backend | New files there (names fixed in I1b): `intel_gpu.h`, `intel_gpu_regs.h`, `intel_gpu_device.cpp` (the device table and register access), `intel_gpu_forcewake.cpp`, `intel_gpu_reset.cpp`, `intel_gpu_irq.cpp`, `intel_gpu_workarounds.cpp`, `intel_gpu_ppgtt.cpp`, `intel_gpu_execlists.cpp`, `intel_gpu_fence.cpp`. No `intel_gpu_ggtt.cpp`: the global GTT is `intel_gart`'s | MIT |
| Null render state | `intel_gpu_null_state.h`: Linux's `gt/gen9_renderstate.c` taken whole (MIT, Intel's notice kept, a row in `THIRD_PARTY_NOTICES.md`) | MIT |
| Tables taken from i915 (null render state, MOCS, workarounds) | As facts in R5's own tables, or as a whole file only if that file is MIT, with its notice and a row in `THIRD_PARTY_NOTICES.md` | MIT (Intel's notice kept) |
| R5 GPU core changes | `r5gpu/` | MIT |
| Intel vendor block | `r5_gpu.h` | MIT |
| Intel front end | `distro/graphics/libdrm-r5/` (a new `r5_translate_i915.c`) | MIT |
| Mesa recipe | `distro/mesa/build-radv.sh` gets `intel` in `-Dvulkan-drivers`; Zink is already built | Mesa MIT |
| Trace kit | `scripts/hw-trace/capture-intel.sh` and the Intel register table | MIT |
| Firmware | None for rendering | — |

Linux's i915 and air/OS's `i915_drm` are read, never pasted. The global GTT goes through Haiku's `intel_gart` (`intel_allocate_memory()`), which already serves the display. A second GTT manager is not written.

Found in I1b: on Gen 8 and later Haiku's `intel_gart` wrote its GTT entries where the GPU does not read them (4-byte entries at BAR 0 + 2 MiB, Gen 6 encoding); the GTT of those GPUs has 8-byte entries at the middle of BAR 0 (`gt/intel_ggtt.c`, the X1 trace). The display only worked because its framebuffer sits in stolen memory, which the firmware maps one to one. R5 now has its own copy, `distro/graphics/src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`, which writes 8-byte entries there and flushes with `0x101008` (owner's decision, 11 Dec 2026). It changes the GTT of every Intel Gen 8 and later machine; the display path is the same, only the pages bound after stolen memory now reach the GPU.

## Phase 1: the opt-in proof

The switches live in the `intel_extreme` driver settings file. The common switches mean the same as on AMD (`gpu false`: no GPU use at all; `gpu_render`; `gpu_selftest`). Each Intel stage has its own switch, off by default on every Intel GPU; turning one on by default is step I8 of phase 2, which waits for the owner's decision.

| Step | In plain words | Done-check | Switch | Test |
|---|---|---|---|---|
| **I1a** `intel_extreme` into `distro/` | Our own copy of the display driver, with the fixes from RenkuOS and Haiku. Nothing new happens on screen. | The X1 boots to the desktop as on stick 1; the syslog shows the same display lines; the RenkuOS fix `dd4c1fd9c7` is in (a client cannot free the driver's own memory); with the render backend on, no legacy ring and no 2D or overlay hooks (risk 2) | — | Build and QEMU (Intel display is not in QEMU: only that nothing else broke); on the X1 together with I1b |
| **I1b** Wake the GPU, first fence | The kernel wakes the render engine, writes a tiny batch that puts a known number in memory, and receives the "done" signal. The same proof as M0 on AMD. | Forcewake acks; the workarounds and MOCS written as the trace shows (read back); the default context made; one batch writes `0xDEADBEEF` into a GGTT page; the breadcrumb lands by MSI interrupt; every register write matches the trace's list, or the difference is explained (`docs/GRAPHICS.md`, "Intel fence on Gen 9") | `intel_fence true` (turns `intel_ring` on with it; `intel_ring true` alone stays I1a) | X1, 1 to 2 boots |
| **I2a** The common core made vendor-neutral | Nothing changes for anyone; the core no longer assumes AMD (risk 3). | The core builds without any `radeon_hd` header; the 5625U's self-test, VulkanTeapot and Skia drawing pass as before; the log lines are the same apart from the prefix that now comes from the driver | — | 5625U, 1 boot (with the next AMD stick) |
| **I2b** The R5 GPU interface on Intel | `/dev/gpu/intel_extreme/0` exists. Programs can make buffers and send work, each program in its own address space. | `GET_INFO` with the Intel block; the vendor-neutral self-test stages (buffers, packet stage, isolation, kill test, two programs at once) pass; a fault in one address space stops only that one; the render node is only published with the switches on | `intel_kernel true`, `gpu_render true` | X1, 1 to 2 boots |
| **I3a** The Intel front end | The library translates ANV's calls. | Host tests of the translation (as `R5_HOST_TEST` does for AMD), with the strace sequence from step T replayed against a recording R5 interface. **Done 11 Dec 2026** (host only): `scripts/test-r5-i915.sh`; what I2b and I3b must match is under "I3a: what the kernel and Mesa must match" | — | Host only |
| **I3b** ANV in the recipe | Mesa is built with ANV, next to RADV and Lavapipe. | The symbol check passes; the ANV ICD is in the image; on the 5625U and in QEMU nothing changes (ANV finds no device, as RADV does without AMD) | — | Build and QEMU |
| **I3c** Vulkan on the X1 | `vulkaninfo` names the Intel GPU, and VulkanTeapot draws through ANV. | `vulkaninfo` lists "Intel(R) UHD Graphics (CML GT2)" next to llvmpipe; VulkanTeapot's pixels pass; Zink on ANV runs GLTeapot; with the switches off, Lavapipe as before | all phase 1 switches | X1, 2 to 3 boots |

Lavapipe stays the fallback the same way as on AMD: no render node (switches off) means ANV reports no device, and the Vulkan loader uses Lavapipe; a node that answers only `GET_INFO` makes ANV fail device creation, and Lavapipe is used.

## Phase 2: Intel by default on this family

**Owner, 13 Dec 2026: I4 to I7 approved, in that order, each in its own commit after I3c.** I8 (the default) stays out until the owner decides it separately. Every Intel switch stays off by default during I4 to I7.

**In plain words:** what M10 did for the 5625U: the GPU recovers from a hang, stops cleanly at shutdown, draws the desktop, and is the default. Until then it stays a switch.

| Step | Done-check | Test |
|---|---|---|
| **I4** Reset after a hang | `gpu_hang_test`: engine reset as in the trace, the self-test passes after it, a second hang turns the GPU off until reboot (the M10 policy, unchanged) | X1, 1 to 2 boots |
| **I5** Stop at shutdown | Restart and power off leave the GPU idle, as Linux's `i915_driver_shutdown()` does; the next start fences again | X1, 1 boot |
| **I6** Power and speed | RC6 and RPS as the trace shows; the clock follows load; VulkanTeapot's frame time recorded (measured, not tuned, as M12) | X1, 1 boot |
| **I7** The desktop on ANV | The compositor (M11) and Skia drawing (M12) on ANV: the compare set has no FAIL that RADV does not also have (owner, 20 Dec 2026, `docs/design/ANV-DRAW-COMPARE-5628.md`) | X1, 1 to 2 boots |
| **I8** Default | "From opt-in to default" for `9b41` (`docs/GPU-ARCHITECTURE.md`): one stick (or one update round) with four boots, the M10 shape: checks pass with only `gpu_selftest`; one hang and recovery; two hangs and software; `gpu false` and software. Then the device table marks the family release-supported, and the switches default to on for it | X1, 4 boots |

**The I8 stick (23 Dec 2026).** `plant-m10-stick.sh i8`; the person types only `boot-next` on every start. First the AMD laptop, one start: the draw compare on RADV. Then the Intel laptop, six starts:

| Start | Settings | `check` wants |
|---|---|---|
| 1 | every switch by name, `gpu_selftest` | ANV and Zink pixels, power, no hang |
| 2 | and `gpu_hang_test 1` | one hang, the GT reset, the self-test, the compositor back on ANV, pixels on ANV after it |
| 3 | and `gpu_hang_test 2` | two hangs, `GT reset for gpu off ok`, the GPU off, llvmpipe and Lavapipe, nothing on the GPU after it |
| 4 | `gpu false` | no switch, no render node, llvmpipe and Lavapipe |
| 5 | as 1 with `gpu_debug`, `intel_hotplug_log` | the draw compare against RADV's list; then the load and the HDMI trial |
| 6 | as 5 with `gpu_lock_split`, `gpu_sync_wake_exact`, `gpu_retire_priority 20` | #5578: the same load, for the comparison with 5 |

What it does not prove: the row stays `R5_GPU_LEVEL_BOOTABLE`, so the switches are on by name. The line `gpu available` and the default itself are only seen once the row is raised.

**HDMI (#5263).** `intel_hotplug_log true` (`intel_display_watch.cpp`, off by default) reads the port state every 2 s and logs changes as `intel_display:`. It sets no mode. It writes one register only when the firmware left it off: the hotplug detection of ports A, B and C, with the value Linux writes.

Other Gen 9 devices (Skylake to Comet Lake) are one table row each, but they stay opt-in until each is tested on its own hardware, as `0x1636` and `0x1638` do on AMD.

### Phase 2 against the trace (13 Dec 2026)

What each step follows. "Trace" is `generated/trace-x1-gpu-1/out-intel/trace.txt` (mmiotrace of i915 loading on the X1, BAR0 `0xe9000000`; the offsets below are from BAR0). Where the trace has nothing, the step follows the named Linux 6.18 source and says so; that part gets a second trace only if the X1 boot disagrees.

**I4 Reset after a hang.** What R5 already has: the core's watchdog (10 s), the M10 hang policy (`r5_hang.h`), and `intel_reset()`, a full GT reset with the engine stop, then `intel_restart()` (the I1b start again, file contexts rebuilt from the I3c default image) and the kernel self-test. What I4 adds:

- `hang_job` for Intel (the backend entry was null, and `gpu_hang_test` logged "not supported on Intel"): one batch that does not end by itself, `MI_ARB_CHECK` then `MI_SEMAPHORE_WAIT` (poll, equal to 1) on a word that stays 0, in an address space of its own like a stage P step, and entered in the core's job list so the watchdog sees it. This is the Intel form of AMD's `WAIT_REG_MEM` job rather than Linux's self-jumping `igt_spinner`, so that `hang_release` (GPU off) can write 1 and let the engine finish before the pages go. The self-test after the reset frees them. **Code in place (13 Dec 2026, `intel_hang_job()`), not built.**
- The reset handshake exactly as the trace's sanitize at load: `RING_RESET_CTL` of rcs `0x20d0`, bcs `0x220d0`, vcs `0x120d0`, vecs `0x1a0d0` = `0x00010001` (request, masked bit 0), wait for bit 1 (ready); `GDRST` `0x941c` = 1 (full GT), wait until it reads 0 (the trace reads 1, then 0); `RING_RESET_CTL` = `0x00010000` (release). Linux tries an engine-only reset first (`GDRST` render bit 1, `gt/intel_reset.c` `gen8_reset_engines()`); the trace has no engine-only reset (the `i915_wedged` capture ran without mmiotrace), and R5 runs work on rcs only, so I4 keeps the full GT reset, which is also Linux's fallback. The diff against `intel_gpu_reset()` is done before the code: every write above, in order, with the masks.
- After the reset: the trace's start again (MOCS, L3CC, whitelist, interrupts `GEN8_GT_IER(0)` and `(1)` `0x09090909`, `IMR(2)` `0xffffffff`, `IER(2)` 0), which `intel_restart()` already runs; the guilty file gets `GET_RESET_STATS` batch_active 1 (ANV reads it 242 times in 120 frames, so it stays a counter read).
- Stick: `boot-next i4` writes Intel boot 5 = boot 4 plus `gpu_hang_test 1`; `check` wants the hang test armed and its job 1, one `gpu hang ring`, `intel_kernel: GT reset ok`, `restart ok`, `fence after reset PASS` and `gpu selftest after reset ok`. A plain `boot-next` then writes boot 6 = `gpu_hang_test 2`: two hang lines and `gpu off until reboot`, Lavapipe takes over. The hang test starts after the self-test's last call, so the I3c stages of the same boot run before it.

**I5 Stop at shutdown.** Not in the trace (the trace ends while Linux runs). Source: `i915_driver_shutdown()` in Linux 6.18 `i915_driver.c`, then `intel_gt_suspend_prepare()` and `intel_gt_suspend_late()` in `gt/intel_gt_pm.c`: wait for idle, RPS and RC6 off (`intel_rps_disable()`, `intel_rc6_disable()`: `GEN6_RC_CONTROL` `0xa090` = 0, `GEN9_PG_ENABLE` `0xa210` = 0, which are also the first values the trace writes at load), interrupts off (`GEN8_GT_IER` 0 to 3 = 0, `IMR` all ones), then `gt_sanitize()`: the same `RING_RESET_CTL` and `GDRST` full reset as I4, so the GPU is left idle with no context loaded. R5 uses the AMD shape: `r5_register_shutdown_hook()` (`<r5_shutdown.h>`), one hook with a fixed order and one `dprintf` line per step, the display engine untouched (it is not in the reset domain). Forcewake is released last. **Code in place (13 Dec 2026, `intel_gpu_shutdown_hook()` in `intel_gpu_fence.cpp`), not built.** Stick: restart and power off from the desktop with boot 4's switches; the next start writes "default context: recorded" and passes the fence; the shutdown trail (`r5_shutdown_log_previous()`) shows every step.

**I6 Power and speed.** All values from the trace, in its order:

| What | Registers and values (trace) |
|---|---|
| Off first | `GEN9_PG_ENABLE` `0xa210` = 0, `GEN6_RC_CONTROL` `0xa090` = 0, `GEN6_RC_STATE` `0xa094` = 0; `GEN6_PMINTRMSK` `0xa168` = `0x7fffffff` |
| Limits | `GEN6_RP_STATE_CAP` `0x145998` read `0x00060616` (RP0 1100, RP1 300, RPn 300 MHz); PCODE `0x8000001a` (`HSW_PCODE_DYNAMIC_DUTY_CYCLE_CONTROL`, a read) returns `0x16000600`, the efficient frequency 300 MHz |
| RPS | `GEN6_RC_VIDEO_FREQ` `0xa00c` = `0x09000000`, `GEN6_RP_IDLE_HYSTERSIS` `0xa070` = `0xa`, `GEN6_RPNSWREQ` `0xa008` = `0x09000000`, `GEN6_RP_UP_EI` `0xa068` = `0x2ee0`, `GEN6_RP_UP_THRESHOLD` `0xa02c` = `0x2c88`, `GEN6_RP_DOWN_EI` `0xa06c` = `0x5dc0`, `GEN6_RP_DOWN_THRESHOLD` `0xa030` = `0x4fb0`, `GEN6_RP_CONTROL` `0xa024` = `0xd92` |
| PCODE | Mailbox `0x138124`, command `0x80000008` (the min-frequency table, `GEN6_PCODE_WRITE_MIN_FREQ_TABLE`), 17 calls, data `0x160016` down to `0x60006`. The other commands in the trace: `0x80000021` is `GEN9_PCODE_SAGV_CONTROL` and `0x80000006` `GEN9_PCODE_READ_MEM_LATENCY`, both display (memory bandwidth and watermarks), left out; `0x8000001a` is the efficient-frequency read above |
| RC6 | `GEN6_RC6_WAKE_RATE_LIMIT` `0xa09c` = `0x360000` (54 << 16; missing from the first version of this table), `GEN6_RC_EVALUATION_INTERVAL` `0xa0a8` = `0x1e848`, `GEN6_RC_IDLE_HYSTERSIS` `0xa0ac` = `0x19`, `RING_MAX_IDLE` (engine base + `0x54`) = `0xa` on the four engines, `GEN6_RC_SLEEP` `0xa0b0` = 0, `GEN9_MEDIA_PG_IDLE_HYSTERESIS` `0xa0c4` = `0xfa`, `GEN9_RENDER_PG_IDLE_HYSTERESIS` `0xa0c8` = `0xfa`, `GEN6_RC6_THRESHOLD` `0xa0b8` = `0x927c`, `GEN9_PG_ENABLE` = 3, `GEN6_RC_CONTROL` = `0x40000` (the trace shows `GEN6_RC_STATE` `0x40000`, then `RC_CONTROL` 0 and `0x40000` again: the order is copied as is) |

Correction (13 Dec 2026, while coding I6): the first version said that the clock follows the load through RP_CONTROL's hardware mode, with the RPS interrupt masked. That is not how Linux does it. The trace ends with the GT parked, so it shows only the idle state (`debugfs gt0/frequency`: requested and actual 300 MHz, `PM IER` 0, `IMR` all ones). At run time Linux unparks the GT when it gets work and turns on the RPS interrupts (`GEN6_PM_RP_UP_THRESHOLD`, `GEN6_PM_RP_DOWN_THRESHOLD` in GT bank 2); `rps_work()` then writes a new request to `GEN6_RPNSWREQ`. When the GT is idle again it is parked: interrupts off, the idle frequency, RC6 at once (`intel_rc6_park()`: `RC_CONTROL` `0x40000`, `RC_STATE` `0x40000`, the trace's last writes). So I6 is:

- At start, the trace's writes in the trace's order, each value computed as Linux computes it from what the GPU reports (`RP_STATE_CAP`, the PCODE read, the CS timestamp clock), so that it is right on another Gen 9 part too; on the X1 they are the trace's numbers.
- At run time, Linux 6.18 `gt/intel_rps.c` and `gt/intel_gt_pm.c` (not in the trace): park and unpark, the RPS interrupts and `rps_work()` (without the client boost, which the core has no hook for), and RC6 entered only while parked, as the trace's unpark writes `RC_CONTROL` 0.
- Forcewake: up to I5 the backend held forcewake from the start on, so the GT never entered RC6. With `intel_power` it takes forcewake when it unparks and releases it when it parks (as Linux's GT wakeref); every register access of the backend comes after an unpark.

A new switch `intel_power` (off by default) turns this on. **Code in place (13 Dec 2026, `intel_gpu_power.cpp`), not built.** Stick: `boot-next i6` writes Intel boot 7 = boot 4 plus `intel_power true`. The log reads `GEN6_RPSTAT1` and the RC6 residency at most once a second while the GT has work; `check` wants the trace's limits and 17 table entries, a clock above 300 MHz under the self-test's load, and RC6 residency that grows. The frame time is measured, not tuned (M13 rule).

**I7 The desktop on ANV.** No new kernel calls: the compositor (M11) and Skia (M12) use the same Vulkan calls VulkanTeapot does. What changes: app_server's GPU checks read the settings of the render node's driver (the #5335 rule, in app_server as in EGL and the WSI), and the M12 compare set runs on ANV.

Correction (13 Dec 2026, while coding I7): the first version named `gpu_app_server` and `gpu_compositor_scanout` as the two switches. Neither can work on Intel yet. The compositor picks RADV or Lavapipe by `R5_GPU_CAP_AVAILABLE`, which Intel never has, so with only those two switches the desktop stays on Lavapipe. And the GPU copy behind `gpu_app_server` is an AMD packet (PM4 `DMA_DATA`) that the Intel engine cannot run; the scanout imports that copy's back buffer, so it goes with it. So I7 is:

- `GPUNode` (app_server): the render node (`/dev/gpu/radeon_hd/0` when it is there, so AMD stays as it was, else the first `/dev/gpu/<driver>/0`) and its driver's settings, read by the compositor, the GPU copy and Skia.
- A named `gpu_compositor true` in the settings of the render node's driver is the development override, as `gpu_present` and `gpu_opengl` are: the compositor and Skia then use a GPU that renders without `R5_GPU_CAP_AVAILABLE`. **Code in place (13 Dec 2026), not built.**
- The GPU copy (a PM4 packet) stays AMD only. On 13 Dec the back buffer and the scanout went with it, so the screen got the CPU copy on Intel. Since #5434 and GPU performance round 1, A1 (#5567, 15 Dec 2026) the back buffer was exported from the driver's scanout on Intel with `gpu_compositor_scanout true`, and the compositor's Vulkan copy wrote the screen (see "The screen on the Intel GPU, and X1 stick 1" below). **Removed on 17 Dec 2026 (see #5649):** A1 and Intel scanout were removed after the X1 P6 stick showed screen corruption and slower resize latency; Intel stays on the plain CPU copy path.

Stick: `boot-next i7` writes Intel boot 8 = boot 7 plus `gpu_compositor true` and `gpu_debug true` (app_server runs the compare set only with it). `check` wants the compositor and Skia on ANV, the compare set within the M12 tolerance and no GPU loss. Owner, 20 Dec 2026 (#5628): "within the M12 tolerance" means no FAIL that RADV does not also have on the same build, the rule M12 was judged by; 508/508 stays the goal for every device. `check` applies this once a RADV list of the 508 cases is recorded, and asks for a minute on the desktop.

### Piece A: the whole kernel path against Linux 6.18 and the trace (13 Dec 2026, not built yet)

**In plain words:** the owner asked for the whole Intel kernel driver to be checked against Linux, not only the part that broke. Every register write of the R5 path was put next to Linux 6.18 (`drivers/gpu/drm/i915`, tag v6.18) and the X1 trace, field by field. Most of it already matched. Nine things differed in a way that can matter; all nine are changed in one change. What still differs on purpose is listed with the reason.

**The boot-64 hang, explained.** The syslog of X1 boot 64 shows `gpu hang ring gfx seq 520 after 10120 ms`. The request started about 31.07 s, right after a new 2 MiB GTT buffer was mapped (`R5 VM: area 'r5 gpu gtt' 2MB pages` at 31.065). In the dumps `ACTHD` moves at about 372 MB/s in a straight line (`0xb212a230` at 36.178, `0x213a439c` at 41.189): the engine is not stuck, it streams through memory full of zeros, which it reads as `MI_NOOP`. Counted back, that stream began about 18 MB from ANV's batch area (`0x7_3fbf0000`), so it began at the batch itself. `HEAD` `0x180` is just past the ring's own `MI_BATCH_BUFFER_START` (`IPEHR` `0x18800101` = `MI_BATCH_BUFFER_START_GEN8 | PPGTT`, the ring's packet at `0x174`), and `TAIL` `0x1d8` is the end of a one-batch request. `RING_FAULT` and `ESR` are 0 because a scratch page is a valid page of zeros. So the first-level batch read as zeros from its first dword: the GPU did not see the page that the CPU had just mapped. It is not a wait on a sync object (piece B). The kernel side that differs from Linux at exactly that point: R5 never flushed page-table writes out of the CPU cache (Linux flushes every one, LLC or not), and did not clear the TLB on unmap (Linux writes `GEN8_RTCR`). Both are fixed below. The other cause that fits the same dump is that the library never mapped the batch at that address; that is piece B's side. The new hang dump decides: it walks the PPGTT at `BBADDR` and `ACTHD` and prints the entries and the first dwords there.

| # | Area | Linux 6.18 / trace | R5 before | Decision |
|---|---|---|---|---|
| 1 | PPGTT: CPU cache | Every table write is flushed: `fill_page_dma()` and `write_dma_entry()` (`gt/intel_gtt.c`, `gt/intel_ppgtt.c`) and the PTE loops of `gt/gen8_ppgtt.c` end in `drm_clflush_virt_range()`, also with `HAS_LLC` | Never flushed; the comment said i915 relies on the LLC (wrong) | **Changed:** `intel_gpu_flush_range()` (mfence, clflush per line, mfence) after the scratch page, every filled table, every PDE and every PTE, kernel chain too |
| 2 | PPGTT: TLB on unmap | `mmio_invalidate_full()` (`gt/intel_tlb.c`): `GEN8_RTCR` `0x4260` = 1, wait for bit 0 to clear (4 ms), when the GT is awake; the trace writes `RTCR` and `BTCR` = 1 | `vm_flush` did nothing (only the request's PIPE_CONTROL invalidates) | **Changed:** `intel_vm_flush()` writes `RTCR` = 1 and waits, when awake (parked GT: nothing, as `with_intel_gt_pm_if_awake()`). `BTCR` not written: the blitter is not started (#5282) |
| 3 | Forcewake ack | `fw_domain_wait_ack_with_fallback()` (WaRsForcewakeAddDelayForAck:skl,…,cfl): set/clear `FORCEWAKE_KERNEL_FALLBACK` (bit 15), up to 10 passes, `udelay(10 * pass)` | A missing ack was logged and ignored | **Changed:** the same fallback in `domain_get()`, for the first get and for every unpark; one log line when it runs |
| 4 | Request: initial breadcrumb | `gen8_emit_init_breadcrumb()`: `MI_STORE_DWORD_IMM_GEN4 \| MI_USE_GGTT` of seqno − 1, `MI_NOOP`, `MI_ARB_CHECK`, after the invalidate and before the batches | None in a file request | **Changed:** the same six dwords; the value (low 32 bits of the sequence) goes to a "started" word per slot (byte `0x800` + slot × 8 of the fence page), so the 64-bit fence slot stays whole. A request is 6 dwords longer; the ring bound (static_assert) still holds (65 × 4 × 88 < 32 KiB) |
| 5 | Execlists: tail that does not move | `execlists_update_context()`: `intel_ring_direction(ring, tail, prev) <= 0` → `CTX_DESC_FORCE_RESTORE` (WaIdleLiteRestore) | `FORCE_RESTORE` only on the first submit after a rebuild; a wrapped ring was lite-restored | **Changed:** force restore when the new tail is not past the tail in the image |
| 6 | Kernel context priority | Kernel context descriptor `0xfffe651d` in the trace: `GEN12_CTX_PRIORITY_HIGH` (bit 10), set on Gen 9 render too (`I915_ENGINE_HAS_EU_PRIORITY`) | Normal (`0x31d`) | **Changed:** high (`0x51d`). File contexts stay normal (`0x…231d` in the trace) |
| 7 | Reset with stop | Trace 133.543604 to 133.544723: full reset + CSB ×2 per engine; GuC `GDRST` `0x20`; per engine `MI_MODE` stop + CSB ×2; full reset; CSB ×2 per engine | Stop all, full reset, GuC, CSB | **Changed:** the trace's order (`intel_gpu_reset(gpu, true)`). The `HWSTAM` and error-register clear stays in front, as `intel_gt_handle_error()` clears them before a hang reset |
| 8 | WAC6entrylatency:cfl | `cfl_init_clock_gating()`: `FBC_LLC_READ_CTRL` `0x9044` \|= bit 30; trace `0x400000ff` | Not written ("display") | **Changed:** in the GT list, read back ("GT workarounds: 8 of 8" plus the GTT ones). It is a GT power item (RC6 entry), not display |
| 9 | RC6 | `gen9_rc6_enable()`: `GUC_MAX_IDLE_COUNT` `0xc3e4` = `0xa` after the engines' `RING_MAX_IDLE`, also without GuC; trace 133.547495 | Not written | **Changed:** written in `intel_gpu_power.cpp` (only with `intel_power`) |
| 10 | Hang dump | i915 error capture: `ACTHD_UDW`, `BBADDR`/`_UDW`, `BBSTATE`, `DMA_FADD`/`_UDW`, `INSTPS`, `RING_MODE`, `HWS_PGA`, `PDP`, `EMR`, `ERROR_GEN6`, `DONE_REG`, `SC_INSTDONE`, fault TLB data, and the batch contents | Ring registers, `EXECLIST_STATUS`, CSB, ESR/EIR, fault | **Changed:** all of those, plus the space's fence, started word, emit and tail, and for `BBADDR` and `ACTHD` the PML4E/PDPE/PDE/PTE and the first eight dwords (or "scratch: reads zeros") |
| 11 | Probe, MCR steering, GGTT PTE | `intel_uncore` init, `gen9_mcr` steering from the fuses, `gen8_ggtt_pte_encode()` | Same | Matches |
| 12 | GT workarounds, GTT workarounds | `gen9_gt_workarounds_init()`, `cfl_gt_workarounds_init()`, `gtt_write_workarounds()`; trace values | Same values, read back | Matches |
| 13 | Engine workarounds, whitelist | `rcs_engine_wa_init()`, `cfl_whitelist_build()` | Same six registers, same twelve slots | Matches |
| 14 | Context workarounds | `gen9_ctx_workarounds_init()` (the debugfs list) | Same ten in one LRI | Matches |
| 15 | MOCS, L3CC, PAT | `skl_mocs_table`, l3cc, `bdw_setup_private_ppat()`: `0x40e0` = `0x00030907`, `0x40e4` = `0x3b2b1b0b` | Same | Matches |
| 16 | PPGTT entries | PDE `PPAT_CACHED_PDE` (index 0), data `PPAT_CACHED` (bit 7, index 4), scratch PTE read-only and uncached, scratch PDEs uncached | Same | Matches |
| 17 | Context image | `gen9_rcs_offsets`, `CTX_CONTROL`, indirect context (`gen9_init_indirectctx_bb()`), PDP0 = PML4, `R_PWR_CLK_STATE` `0x80000088`, default image from the record-defaults context | Same (I3c) | Matches |
| 18 | Engine start | `RING_IMR` `0xfffff6f7`, `HWSTAM`, `RING_MODE` execlists, `MI_MODE`, `HWS_PGA`, `EMR` | Same | Matches |
| 19 | Flush and batch | `gen8_emit_flush_rcs()` with the Gen 9 null PIPE_CONTROL, `gen8_emit_bb_start()` (`BIT(8)` PPGTT), `gen8_emit_fini_breadcrumb_rcs()` with the preempt busywait and `gen8_emit_wa_tail()` | Same | Matches |
| 20 | Interrupts | GT banks: `GEN8_GT_IER(0)`/`(1)` `0x09090909`, `IMR(2)` ~0, `IER(2)` 0; `gen8_irq_handler()`: master off, handle, master on | Same | Matches |
| 21 | Shutdown | `i915_driver_shutdown()` → `intel_gt_suspend_late()` | Same order (I5) | Matches |

Still different on purpose:

- **User interrupt always armed.** Linux unmasks it only while someone waits; R5 keeps it on while the interface runs. More interrupts, not other results.
- **One ELSP port, no preemption, no timeslicing.** Fairness between programs, not correctness; nothing in the hang points at it.
- **Full GT reset, no engine-only reset.** Only rcs runs, and the restart redoes the whole start; Linux's engine reset falls back to the same full reset (#5282).
- **Hang time 10 s, not Linux's 2.5 s heartbeat.** The core's watchdog and the M10 hang policy are shared with AMD and stay as they are.
- **Fence registers `0x100000`… not cleared.** They only matter for the CPU aperture's tiling; the display driver owns them.
- **Display lines of `cfl_init_clock_gating()`** (`CHICKEN_PAR1_1`, `GEN8_CHICKEN_DCPR_1`, `DISP_ARB_CTL`) belong to the display driver (#5263).
- **`fw_domains_reset` written once, the trace writes it twice.** The second write is Linux's own re-init path; the first is the documented step.
- **The default image is taken after R5's test batch too.** That batch only stores `0xDEADBEEF` to memory; it changes no register in the image.
- **The ccid numbers differ** (`0x20`, `0x21` + slot). The hardware only needs them unique.
- **No clflush of user batches.** Linux does not flush them on an LLC part either; the buffers are write-back and snooped.
- **`BTCR` and the other engines' TLB registers** are not written: those engines are not started.

The stick checks for piece A (with the I3c switches, `boot-next i3c`): `GT workarounds: 8 of 8 read back` (not 7); no `forcewake … fallback` line, or one that ends in `done`; no `rcs0 TLB invalidate timed out`; VulkanTeapot, the window stages and GLTeapot through Zink without `gpu hang ring`. If a hang comes back, the dump now says it: `BBADDR … (scratch: reads zeros)` means the batch's page is not in the space (library side, piece B, or a mapping the kernel lost); a mapped `PTE` with real packets in the eight dwords means the batch runs and waits on something. With `boot-next i6` (`intel_power`): the power line's RC6 count grows. A restart and a power off, then the next start passes the fence.

### I7 on the X1: compositor and Skia on ANV (boot i7, 14 Dec 2026, not built yet)

**In plain words:** on boot i7 the desktop ran on the Intel GPU for the first time. Four things went wrong: the GPU ran out of buffer slots, the compositor fell back to copying every frame (59 fps instead of zero-copy), Deskbar crashed in its menu thread, and the first start stalled three times while shaders compiled. All four have one fix in this change; AMD keeps its numbers.

| # | What the X1 showed | Cause | Linux 6.18 | Change |
|---|---|---|---|---|
| 1 | app_server: `GEM_CREATE_EXT` refused with `B_NO_MEMORY` after 512 handles; a 128593920-byte `BO_CREATE` refused; Skia `vkCreateImage` -2 | ANV makes a kernel buffer for most objects, so app_server's file reached AMD's 512-handle limit. The 128 MB request is Skia Graphite's VMA block: for a heap of 1 GB or less VMA takes heap/8, and ANV reports 981 MB (RAM/4 from `gpu_gtt_limit()`, halved by ANV) | i915 keeps handles in an idr with no per-file cap; a buffer is limited only by its memory region | Buffer limits are per vendor and come from the driver (`buffer_limits` op, `r5_share_limits` in `r5_share.h`, host-tested). Intel: 8192 slots, 4096 per file, the same reserve of 64 for app_server, a buffer up to the GTT limit (RAM/4, at least 64 MB). AMD passes no op and keeps 1024/512/64/64 MB. The core allocates its tables at start. When a file hits its limit the core logs once what it holds (count, KB, and how many are small, medium, large) |
| 2 | `zero-copy off: import`, frames copied (59 fps); `DRM_IOCTL_GEM_CLOSE … errno -2147483643` after the GPU draw restart | ANV's `anv_device_import_bo()` takes the size with `lseek(fd, 0, SEEK_END)`. On R5 the local fd of a shared buffer is a `/dev/null` stand-in, so the size is 0 and the import fails with `VK_ERROR_INVALID_EXTERNAL_HANDLE` | `lseek` on a dma-buf gives its size | Mesa patch `haiku-anv-import-size.patch`: on Haiku the size comes from `r5_drm_import_bytes(fd)`, as the libdrm patch already does for the amdgpu path. The `GEM_CLOSE` lines came only after the restart, when the slots were gone; their exact source is not proven |
| 3 | Deskbar: segment violation in thread "DeskbarMenu cached menu" | `Pebble()` kept one cached bitmap. The bar (about 22 px) and the menu (16 px) asked for different sizes from two threads, and each deleted the other's bitmap while it was drawn. The GPU stalls only made the window wider | — | A locked cache per size (16 sizes, kept until Deskbar quits). Not a GPU result that went unchecked |
| 4 | First start: pipeline cache none, warm-up timed out after 29 s, three long pauses | Warm-up already ran in the background, but draws compiled their pipelines one at a time on the drawing thread | — | On a cold start (no usable Skia pipeline cache) on any GPU: the parallel pipeline executor, warm-up in parts, and the splash waits for warm-up (when there is a splash). With a cache nothing changes. Lavapipe keeps what it had |

**VulkanTeapot and GLTeapot at 59 fps.** Both come from point 2. In the ANV session (from 08:50:53) app_server wrote `zero-copy off: import` for every Vulkan window and for GLTeapot's Zink window (the Zink share goes through the same import), so both took the copy path, where app_server draws each frame as a view bitmap. `VulkanTeapot --window` in the self-test is FIFO by design (CHANGELOG, 13 Dec 2026, "VulkanTeapot draws faster": the stick checks compare at the refresh rate), so its 59.7 fps is right on every vendor; the 1900 fps on AMD was the title counter of the default mode without a swapchain. The sessions of that boot before 08:50 had the compositor on Lavapipe (`gpu not available`), where sharing is off. Next X1 boot: no `zero-copy off` in the ANV session, GLTeapot well above 60, `VulkanTeapot --mailbox` above 60.

**GPU settings (folded in from #5134).** libdrm and the Vulkan WSI read the switches of the driver whose render node is in use (`intel_extreme` here) with `load_driver_settings()` and `get_driver_boolean_parameter()`, as the kernel driver does, instead of their own line parsers.

**Boot i7b (build of #5447): blue screen, one core busy.** No run after 09:44:09, no warm-up line, compose 0 frames, kernel `submits 0`, team CPU one whole core. Graphite's run thread waits for a compile on the executor without a timeout (`PipelineManager::potentiallyWaitOn()`), so one compile that does not end stops the desktop; boot i7, without the executor, reached it. On a GPU the executor is now opt-in (`gpu_draw_parallel_compile true`), with a line every 10 s naming a compile thread that has been busy over 5 s. The Mesa call that hangs is not known yet; the first suspect is ANV's state pools, whose concurrent allocations wait in loops on R5's futex.

**Boot i7c (second boot of that stick): the GPU drawing restarted and went off.** At 10:01:45 ANV's `EXECBUFFER2` failed with `ENOENT` (stderr: `errno -2147459069`, `B_ENTRY_NOT_FOUND`), Skia's `QueueSubmit` failed with -4 (device lost), and that started the ladder; the restart's new device hit the same `ENOENT` within the second, so restart 2 went to Skia CPU. The cause is a race in libdrm's `GEM_CLOSE`: the i915 front end let `sI915Lock` go between the kernel's `BO_FREE` and the clear of the handle's entry, and the kernel hands the lowest free handle out again at once. A `GEM_CREATE` or import on another app_server thread that got the same number in that gap had its new entry wiped, and the next batch naming it failed. Linux has no such gap (the handle table is updated under the file's lock). Fix: both steps under the lock, in the i915 front end and in the common close (the share records, every vendor). One desktop's restart failed at `frame`, most likely because its screen had no back buffer at that moment (`R5OutputHWInterface` and a desktop without one return NULL) and `_MoveToShared()` counted that as a failure, while the first start waits for the buffer; it now waits too. New lines: `gpu draw failed: <reason>` before the ladder, `EXECBUFFER2 handle N (object i of n) unknown here`, `GEM_CLOSE handle N refused`, the fence result when the compositor objects are kept, and `frame WxH not made`. Not proven from the log: which thread made the wiped handle, and which desktop had no back buffer; the new lines say both on the next boot.

**A dark wait on the first start (boot i7d, stick 6aeb9a396b5).** On ANV without a pipeline cache one `vkCreateGraphicsPipelines()` took 0.3 to 3.2 s of wall time on the one draw thread (RADV about 0.1 s, ANV with its cache 4.5 ms). The warm-up held the splash for 28.9 s, and the Sign in windows after Try R5 waited 9.6 s for 3 pipelines with only the background on the screen. The `wait for the GPU ended without a run` line was a draw throttle that saw no run for 5 s, because the run thread was compiling. Changes: a cold GPU no longer holds the splash for the warm-up, and its warm-up starts after the first desktop frame. A slow pipeline logs wall and thread CPU time. RPS was compared with Linux 6.18 `gt/intel_rps.c`. Interrupts, thresholds, unpark and the up step match. Linux has the waitboost (`i915_fence_wait()` with `I915_WAIT_PRIORITY`, then `intel_rps_boost()` to RP0 for a request that has not started), and its park lowers by 2 steps, not 1. Both are now in: backend op `wait_boost`, called by the core before a program sleeps on unfinished work. Open: why ANV compiles so slowly here, and a first start without seconds of background (a parallel compile that does not hang, see i7b, or a pipeline cache per supported GPU).

**Slow cold pipelines: the same shaders on Linux, and a profile (boot 54).** The clock now rises (1083 to 1100 MHz) and the desktop is smooth, but one cold Skia pipeline still takes 4 to 10 s, about 80 % in user time with the CPU at full speed. Two tools find where. With `gpu_debug`, app_server writes every pipeline of 250 ms or more to `/boot/system/var/log/r5-gpu/pipelines/` (SPIR-V and the whole create info, `PipelineDump.cpp`), and `scripts/anv-replay-wsl.sh` compiles exactly those with Mesa 26.3.2's ANV for Linux on the intel_noop drm-shim, as device 0x9b41, in WSL (`distro/mesa/replay/`). `boot-next i7p` adds `intel_profile true`: the boot job `gpu-profile` runs Haiku's `profile` on every thread for the first 90 s; ANV keeps its symbol table, so the hot functions of the draw thread have names (a brw pass, or libroot's malloc). Settings › Information and ActivityMonitor now count a GPU as drawing when app_server draws on it (`gpu_compositor true` on a GPU that is not release-supported), not only when it is release-supported.

**Park after idle, boost on sync object waits (review of boot i7d).** The GT parked after every batch, and each park took 2 bins off the request, so RPS never rose above 300 MHz (boot 53: 12 to 14 up events a second, no down event). The GT now parks after one down evaluation interval of idle time (32 ms, a one-shot kernel timer that wakes the retire thread). Linux parks after the engine's switch to the kernel context has retired, plus `intel_engine_pm_put_delay()`. The waitboost now also runs on `R5_GPU_SYNCOBJ_WAIT_LIST`, once per wait, while any request is unfinished. Linux boosts only in `i915_request_wait()`; R5's ANV and compositor waits are sync object waits. PTE writes are flushed once per PT page before a submit or a TLB invalidate, not per page.

**Why a cold ANV pipeline is slow (boot i7d, part 2).** Proven from the log: the compile is compute (team CPU 9.9 s against 9.6 s of pipeline wall time), and the kernel saw 14 BO creates in that window. ANV's pipeline path has no ioctl: the shader goes by `memcpy` into a write-back, coherent instruction-pool mapping, with no `clflush`, `SET_DOMAIN` or wait, and no libdrm lock. Ruled out from code: the state table (one reservation, no file), debug variables, the disk cache (the same as RADV's), thread priority, and HWP (EPP 0). Open: which part of ANV's compile takes the time. The one OS difference in that path is the C library's malloc (OpenBSD malloc with `PagesAllocator`), which RADV also uses. `gpu draw pipeline slow` is now logged on every boot (wall, thread CPU, kernel time), and with `VK_EXT_pipeline_creation_feedback` also the driver's time per stage, so the next boot can tell malloc and page faults (kernel time) apart from the compiler (user time), and see which stage takes the time.

**No start splash on the X1 (boots i7, i7b, i7c, also on Lavapipe).** app_server takes the splash from the screen as the boot loader left it, before its first mode switch (`_CopyBootPicture()`): it asks the accelerant for the current mode and frame buffer. The intel_extreme accelerant answered with `current_mode`, which is all zero until its first `intel_set_display_mode()` (the kernel never fills it), so the copy stopped at `space != B_RGB32`. The fallback, the screen after the switch, is the new frame buffer that the switch cleared to black, so the corner test failed. Every boot on this machine, whatever drew the desktop. radeon_hd answers with the firmware's mode and frame buffer, which is why AMD had the splash. Fix, after Linux's `skl_get_initial_plane_config()`: until the first mode set, the accelerant reports the plane the EFI GOP left on (generation 9 to 12, linear XRGB 8888, `PLANE_CTL`/`PLANE_SURF`/`PLANE_STRIDE`/`PLANE_SIZE`). Its surface is in stolen memory, which intel_gart leaves mapped as the firmware set it, and the first allocation there is app_server's own frame buffer at the mode switch (boot i7c: `base ffffffffa0000000, size 7e9000` at 7.252 s, after the copy). The splash itself is unchanged: the picture the generator made for the boot loader, the pebble only fading. Not verified: that the X1's GOP surface is linear XRGB at an offset nothing touched; if not, the log still says `no boot picture (none taken, …)`.

**A cold start that always reaches the desktop** needs the compiles off the draw thread's path. Two ways, both a design step: draw with Skia on the CPU (the raster path) until the warm-up has compiled the common pipelines, then switch to the GPU; or ship a pipeline cache for each release-supported GPU with the Mesa of the image, so the first start is not cold.

What changes on AMD: only point 4, and only on a start without a pipeline cache (the first boot, or after the cache is removed): the executor runs and the splash waits for warm-up, as on Lavapipe.

Not verified: nothing is built or booted. The Mesa package revision has to go up (-4 to -5) and be rebuilt; the kernel drivers (`radeon_hd`, `intel_extreme`), app_server and Deskbar too. A buffer leak in app_server is not ruled out: the new limit line will show it. The stick checks for the next X1 boot: no `zero-copy off`, no `GEM_CREATE_EXT … B_NO_MEMORY`, no Deskbar crash, `gpu draw pipeline cache cold: executor` on the first start and not on the second, no `buffer limit:` line.

### The screen on the Intel GPU, and X1 stick 1 (15 Dec 2026, not built yet)

**In plain words:** the compositor can now put each frame on the X1's screen with the Intel GPU, as it does on AMD. And the X1 start of the first stick of 15 Dec had no Intel GPU because that stick had no Intel settings file; the driver now says so in the log.

**X1 stick 1.** The X1 start (`generated/boot-5625u-68/syslog` from line 19440) has no `intel_ring: legacy ring off` line: the driver read no switch, so it set up the legacy ring, the overlay and the status page and never started the render engine. The read of that stick found no `system/settings/kernel/drivers/intel_extreme`; the copy in that folder is from the read of stick 68 at 11:31. The stick was planted for the 5625U starts only. The settings path (`read_settings()`, `intel_gpu_switch()`, the kernel's `load_driver_settings()` from `/boot/system/settings/kernel/drivers`) was read and is right. New line: `intel_extreme: intel_gpu: switches ring N fence N kernel N (…)`, which names a missing file.

**The scanout (#5434, point 1; A1 removed 17 Dec 2026, see #5649).** What Linux does, from the X1 trace and Linux 6.18, against R5 (historical design of the removed A1 path):

| What | Linux / trace | R5 now |
|---|---|---|
| Where the plane reads | `PLANE_SURF` `0x7019c` = 0 (seven writes): GGTT offset 0 | `frame_buffer_offset` of the accelerant, checked against the GGTT size; read twice around the GGTT walk and refused if it changed in between (the accelerant writes it, and the kernel cannot take its lock) |
| The pages | GGTT entry 0 `0x7a800001`: the firmware's frame buffer in stolen memory from `0x7a800000` (dmesg `stolen-system`). A frame buffer i915 makes itself is a normal GEM object in RAM, bound into the GGTT | With `gpu_app_server true` and `gpu_compositor_scanout true` on graphics version 9 the accelerant allocates the frame buffer in RAM, one physical run below 4 GB (`B_APERTURE_NON_RESERVED \| B_APERTURE_NEED_PHYSICAL`); the kernel flushes that run from the CPU caches once (i915 `flush_if_display()`), because intel_gart cleared it through the cached map. It falls back to stolen memory as before if that fails. The kernel reads each page from the GGTT (BAR 0 upper half, `gen8_gmch_probe()`, BAR size per device), wants them present and one physical run, and refuses a range in stolen memory; each refusal is a log line |
| The GPU's mapping | An object pinned for display is `I915_CACHE_NONE`; `gen8_pte_encode()` makes that `PPAT_UNCACHED` | `PPAT_UNCACHED` for the scanout range (the core's VRAM path, `system` 0); ANV writes an imported buffer with the PTE's MOCS (`mocs.external`, index 1) |
| After a GPU write | `intel_frontbuffer_flush()`: PSR and FBC | Nothing: PSR (`0x6f800` read `0x100001`) and FBC (`0x43208` read 0) are off at hand-over, and R5 enables neither |
| The copy | — | The compositor's Vulkan copy (scanout through Vulkan, M11 step 3b); the PM4 copy stays AMD-only, a frame the compositor does not copy goes by the CPU |

**Why not stolen memory (review of #5584, point 4).** Nothing in Linux 6.18 or the public record shows the render engine writing stolen memory through a per-process page table (PPGTT). i915 reaches stolen memory only through the GGTT: the firmware frame buffer it takes over (`initial_plane`), and objects it makes there itself (`i915_gem_stolen.c`), which the display and the CPU use through GGTT offsets. The only PPGTT bind of stolen memory in the i915 tree is a selftest that pins and does not touch it (`selftests/i915_gem_gtt.c`, `misaligned_case()`). The 2016 series that let user space create stolen objects also used them through the GGTT, and a later patch for virtual machines says a GPU access to stolen memory needs its own IOMMU mapping, which tells that it is not ordinary memory for the GPU. Sources: https://blog.ffwll.ch/2012/10/i915gem-crashcourse.html, https://patchwork.kernel.org/project/intel-gfx/patch/1491358106-26329-1-git-send-email-xiong.y.zhang@intel.com/, https://www.mail-archive.com/intel-gfx@lists.freedesktop.org/msg332869.html. So R5 does what i915 does with a frame buffer it makes: ordinary memory, mapped into the GGTT for the plane, and the same pages mapped into the file's PPGTT for ANV. The kernel refuses a stolen range rather than guess.

**Mode changes.** The Intel accelerant frees and allocates the frame buffer on every mode set, also for the same mode, so its place can move. app_server lets go of the scanout before each mode set (`GPUCopy::FrameBufferGone()`, after the compositor has finished its frame): the buffer is freed and the generation moves on, so the compositor asks again and gets the new place. AMD does the same, which costs one more `R5_GPU_SCANOUT_BO` after a real mode change; a set of the mode already shown returns before it.

Still different on purpose: Linux pins a frame buffer object per mode set and keeps it in its own GEM handle; R5 mapped the accelerant's frame buffer and asked again after each mode set. Switches (intel_extreme settings, off on Intel): `gpu_app_server true`, `gpu_compositor_scanout true`, with `gpu_compositor true`. The app_server side was #5567's A1: on a non-AMD GPU, `BackBuffer()` asked `R5_GPU_SCANOUT_BO` first and put the back buffer on the GPU only for a scanout of the same size; the copy stayed on the CPU. **Removed on 17 Dec 2026 (see #5649):** Intel now answers `B_NOT_SUPPORTED` to `R5_GPU_SCANOUT_BO` and ignores `gpu_compositor_scanout` and the P6 switches.

Points 2 and 3 of #5434 were already in: the waitboost (`wait_boost`, above) and Settings › Information on any vendor (`r5_is_gpu_accelerated()`).

**Stick 2 (`boot-next p6`, #5570), the X1 starts x1a and x1b.** Each start plants the `intel_extreme` file itself (`intel_ring`, `intel_fence`, `intel_kernel`, `gpu_render`, `gpu_selftest`, `gpu_present`, `gpu_opengl`, `intel_power`, `gpu_compositor`, `gpu_debug`; x1b also `gpu_app_server` and `gpu_compositor_scanout`), and `check-pre-stick.py` fails a plant without it. The checks, from the syslog and the self-test:

| Proves | Line |
|---|---|
| The switches were read | `intel_gpu: switches ring 1 fence 1 kernel 1 (intel_extreme settings)` |
| The fence lands | `intel_fence: result PASS` and `intel_fence: default context: recorded` |
| The render node is published | `intel_kernel: R5 GPU interface on: /dev/gpu/intel_extreme/0` |
| vulkaninfo names the Intel GPU | stage vulkaninfo: `Intel(R) UHD Graphics (CML GT2)`, and `llvmpipe` |
| VulkanTeapot draws through ANV | stage VulkanTeapot: `Intel(R) UHD Graphics` and `pixels ok max 2` |
| The compositor is on ANV | `app_server: gpu compositor on anv (Intel(R) UHD Graphics` |
| No Lavapipe fallback | none of `gpu compositor on lavapipe`, `gpu draw off:`, `gpu hang ring`, `intel_kernel: (fault 0x|GT reset|restart )` |
| x1b: the screen through the GPU | `intel_kernel: scanout GGTT 0x… phys 0x…` with a `phys` that is not in stolen memory (not `0x7a800000` to `0x7e800000`), and `scanout through vulkan 1920x1080`; no `scanout refused`, no `no frame buffer in RAM` and no `scanout through vulkan off` |

### The whole path once more, before I8 (23 Dec 2026, not built yet)

The kernel driver, the shared core, the DRM library's Intel front end and the display code were read once more against Linux 6.18 and the trace. Fixed: the engine error interrupt, the engine stop when the GPU goes off, the guilty file after a hang, register reads after the shutdown hook, waits on a buffer another program uses (#5586), and three faults in the display code (a VBT with a bad signature, a VBT with an entry size of 0, a frame buffer freed twice after a mode change without memory). `docs/GRAPHICS.md`, "Hang and off, against Linux 6.18", has the rules.

Left as it is: Linux orders two submits on the same buffer by itself unless the program says `EXEC_OBJECT_ASYNC`; R5 only orders what the program asks for with sync objects. The case where that matters is not found yet. #5649 is not needed for I8.

### The X1 freeze on stick 2 (16 Dec 2026, not built yet)

**What happened.** The X1 froze hard twice on start `x1a` of stick 2: no mouse, nothing moved, and the owner had to power it off. That start has no `gpu_app_server` and no `gpu_compositor_scanout`, so the RAM frame buffer and the scanout of this branch were off; the freeze is in the shared path. The first time it froze in the 60 s of idle desktop after G5. The syslog stops at 342.766 s with no error, and the load had ended at about 315 s. The second time it froze at about 80 s, right after `p6-measure: start x1a`, while the script was still only waiting for the warm-up line. The last line is the power line at 82.982 s. Neither boot has a hang, reset or fault line. In both, the GT went idle and woke up many times a second: about 216 submits per 10 s on the idle desktop, each followed by a park after 32 ms. In boot 2 a file's address space was freed at 68.6 s and a new one got the same context GGTT address (`0x04081000`) with another PML4.

**The whole path against Linux 6.18** (`gt/intel_engine_pm.c`, `gt/intel_gt_pm.c`, `gt/intel_rc6.c`, `gt/intel_rps.c`, and the X1 trace `generated/trace-x1-gpu-1`):

| # | Area | Linux | R5 before | Now |
|---|---|---|---|---|
| 1 | Park | `switch_to_kernel_context()`: before the engine's wakeref is put, an empty request on the kernel context. Every park leaves the engine holding the kernel context. The trace submits ccid `0x20` on every engine (133.548085 to .548375), then reads `GEN8_RC6_CTX_INFO`, then parks into RC6 (.548382) | Parked with the last file context loaded | **Changed:** `intel_gpu_kernel_switch()`, an empty request (invalidate, breadcrumb into the status page, wa tail) on the kernel context with a forced restore. `intel_rest()` sends it after the 32 ms of idle time and parks only once its `ACTIVE_IDLE` is in the CSB. A timer brings the retire thread back for a 1 s timeout. If the switch is not done by then, the engine state is dumped once, and nothing is submitted or parked. The next job then times out in the core's watchdog (10 s), which runs the usual reset, restart and self-test. The restart frees the closed spaces |
| 2 | A freed context the engine still holds | `ce->state` stays pinned until the switch away from it has retired (the kernel context's barrier) | A destroyed address space was freed when it was not `sActive`, and `sActive` is cleared at `ACTIVE_IDLE`. The engine still held that context and saves it into its image at the next switch, into freed GGTT and system memory. In boot 2 that address went to a new context | **Changed:** `sLastLoaded` is the last file context the engine got. At each submit the one before becomes `sOutgoing`, and it stays until the CSB shows the new context ran to idle, as Linux's schedule-out in `process_csb()` (review of dda2f62bc1: it was released at the ELSP write). That covers file close, stage spaces and `intel_progress()`. A reset, the selftest, the restart and the stop clear it |
| 3 | RC6 power context | `NEEDS_RC6_CTX_CORRUPTION_WA` (graphics version 9): `pctx_corrupted()` reads `GEN8_RC6_CTX_INFO` at enable and at every park. If it reads 0, RC6 goes off (CVE-2019-0154). The X1 reads `0x0fc004c3` | Not checked | **Changed:** checked at the start (logged) and at every park; on 0, `RC_CONTROL` 0, RC6 off until the next start, one log line |
| 4 | Interrupts at park | `rps_disable_interrupts()` ends with `intel_synchronize_irq()` before the wakeref goes | Forcewake was put while a GT interrupt handler could still be reading GT registers on another CPU | **Changed:** the handler counts itself in `irq_busy`. The park waits until that count is 0, at most 1 ms, before the forcewake put |
| 5 | DC states | Not used on this machine (`DC_STATE_EN` 0, "Setting DC state from 00 to 00") | Not touched | Same |

**Logging that survives the freeze.** On the X1 starts (`x1*`), `p6-measure` writes the file cache to disk every 2 s while it runs. The kernel's power line once a second now also gives the parks and unparks since the last line, and `(RC6 off)` when the check of row 3 turned RC6 off.

**What the next X1 boot shows.** If the freeze is gone, the parks keep coming without a stop. If it stays, the log goes up to about 2 s before the freeze, and the park count says whether the GT was parking. That points at the power path or away from it.

### The X1 freeze on stick 3 (#5614, 16 Dec 2026, not built yet)

**What the three freezes have in common, and how they differ.** All three froze the whole machine hard (pointer stopped, nothing moved, `ieee80211_notify_scan_done`, `syslogd` and the 2 s sync all stopped with no hang, reset, fault, forcewake-fallback, TLB-timeout or RC6-corruption line, and no KDL). All three ran `x1a` (`intel_power true`, `gpu_compositor true`, `gpu_app_server` and `gpu_compositor_scanout` off).

| Boot | Last 30 s window (`syslog`) | Workload and VM/BO traffic | Power / RPS / RC6 in the last seconds |
|---|---|---|---|
| Stick 2, boot 1 | `stick2/syslog:28668–28976` (310.3–342.766 s; no 2 s sync) | Idle desktop ~30 s after `godot-g5` ended (`311.074`). Zero `va maps`, zero `bo creates` (`28917`), zero `AGP:` (GGTT) calls, ~216 submits per 10 s | `0 up and 5..8 down events, 4..7 boosts, 19..26 requests`/s, RC6 +~800 ms/s (parking 5–8×/s). Last power line (`28975`, 342.764 s): 1100 MHz (300 MHz on the two seconds before, `28972–28973`) |
| Stick 2, boot 2 | `stick2/syslog:32120–32451` (50.2–82.982 s; no 2 s sync) | Idle desktop right after `p6-measure: start x1a` (`32439`). Last `AGP:` / `vm_create` / `vm_free` was 14 s earlier (`32360–32375`, 68.686 s) | `0 up and 6..7 down events, 6..7 boosts, 22..26 requests`/s, RC6 +~750–980 ms/s (parking ~6×/s). Last line (`32451`, 82.982 s): request 1050 MHz, actual 300 MHz |
| Stick 3 | `stick3/syslog:27472–28022` (435.7–466.966 s; with stick-2 park fixes and 2 s sync) | Godot window test (`g1_window.gd`): `640x360` → `800x450` → `1660x1047` → `800x450` → `1920x1080` (`28020`), `animation close 128 ms frames 7` (`28021`) | Last 4 s (`27994, 28006, 28010, 28022`): **0 parks, 0 unparks**, RC6 constant at `222026 ms`, actual `1083 MHz`, **`0 up and 31 down events, 31 boosts, 62 requests`/s**. Freeze happened within ~2 s of `466.966 s` (either while awake, or on the first park after `MODE_MINIMIZED`) |

**The whole Intel kernel path against Linux 6.18 and the X1 trace** (`drivers/gpu/drm/i915/` tag v6.18, `generated/trace-x1-gpu-1/out-intel/`):

| # | Area | Linux 6.18 / trace | R5 (`3193a1eec8`) | Change |
|---|---|---|---|---|
| 1 | RPS IRQ & `GEN8_GT_IMR(2)` / `pm_iir` locking | `gt/intel_gt_irq.c:45-48`, `gt/intel_gt_pm_irq.c` (`gen6_gt_pm_mask_irq()` / `gen6_gt_pm_unmask_irq()`), `gt/intel_rps.c:1866-1878`, `932-1010`: `gen6_rps_irq_handler()` masks only the PM event bits in `GEN8_GT_IMR(2)` (preserving GuC bits via `gt->pm_imr`) under `spin_lock(gt->irq_lock)` **before** `GEN8_GT_IIR(2)` is cleared; `rps_work()`, `rps_enable_interrupts()` and `rps_disable_interrupts()` all take `spin_lock_irq(gt->irq_lock)` around `pm_iir` and `GEN8_GT_IMR(2)` | `intel_gpu_irq.cpp:128-133` clears `IIR(2)` before calling `intel_gpu_power_interrupt()`; `intel_gpu_power.cpp:559-603` has no spinlock/interrupts-off lock serialising `pm_iir` and `GEN8_GT_IMR(2)` between IRQ and thread context | **Fixed:** `sIrqLock` (`spinlock` + `disable_interrupts()` in thread context) around `pm_iir` and shadow `sRps.pm_imr` (`GEN8_GT_IMR(2)` masks/unmasks only `kRpsEvents`, preserving GuC bits); call `intel_gpu_power_interrupt()` before clearing `GEN8_GT_IIR(2)` in `intel_gpu_irq.cpp` |
| 2 | RPS waitboost vs `DOWN` | `gt/intel_rps.c:966-995` (`rps_work()`), `intel_rps_boost()` / `intel_rps_dec_waiters()`: `client_boost = atomic_read(&rps->num_waiters)` stays non-zero while any client waits, so `else if (client_boost) adj = 0` blocks `GEN6_PM_RP_DOWN_THRESHOLD` across passes | `intel_gpu_power.cpp:578-613`: processes `DOWN` first (lowering to 1083 MHz) and then immediately applies one-shot `boost_wanted` (raising back to 1100 MHz), driving 62 `RPNSWREQ` triplets/s on stick 3 (`27994–28022`) | **Fixed:** track a live `sRps.waiters` count (`wait_boost` / `wait_boost_end` via `GpuWaitBoostGuard` in `r5_gpu_core.cpp`), boost to max while `waiters > 0` and block `DOWN` across passes while `waiters > 0`; print `waiters N` on the 1/s power line |
| 3 | Park IRQ synchronisation | `gt/intel_gt_pm.c:114-121` (`__gt_park()`), `gt/intel_rps.c:756` (`rps_disable_interrupts()`): `rps_disable_interrupts()` masks `PMINTRMSK` and bank 2 `IMR`/`IER`, calls `intel_synchronize_irq()` and `cancel_work_sync()`, and **then** clears `IIR(2)` and `pm_iir`; `__gt_park()` calls `intel_synchronize_irq()` again after `intel_rc6_park()` before dropping `POWER_DOMAIN_GT_IRQ` (Linux holds no forcewake across the GT wakeref) | `intel_extreme.cpp:408-424`, `intel_gpu_irq.cpp:92`, `intel_gpu_r5.cpp:288-295`: `irq_busy` is only incremented inside `intel_gpu_handle_gt_interrupt()` (after `GEN8_MASTER_IRQ` is read), waited on only after `intel_gpu_power_park()` already enabled RC6, and a 1 ms timeout is not logged | **Fixed:** increment `gpu->irq_busy` at the entry of `gen8_interrupt_handler()` and decrement after re-enabling `GEN8_MASTER_IRQ`; in `rps_interrupts_off()` follow Linux's order (mask → sync `irq_busy == 0` → clear `IIR(2)` and `pm_iir`), and sync again before `intel_gpu_forcewake_put()`, logging any timeout |
| 4 | CSB read barrier & consumption | `gt/intel_execlists_submission.c:1865` (`process_csb()` / `csb_read()`): `rmb()` (`lfence`) between reading `*csb_write` and `csb_status[head]`, and `WRITE_ONCE(*csb, -1)` to consume each entry (`invalidate_csb_entries()` was removed in 6.18; Gen 9 has coherent LLC so no `clflush` is needed) | `intel_gpu_execlists.cpp:678-687` (`intel_gpu_csb_events()`): no read barrier between `hwsp[CSB_WRITE_INDEX]` and `hwsp[CSB_BUF0_INDEX + head * 2]`, and entries were not marked consumed | **Fixed:** `asm volatile("lfence" ::: "memory")` after reading `write`, mark each consumed CSB dword `0xffffffff` and log once if a read entry is still `0xffffffff` (no `clflush` needed on Gen 9 coherent LLC) |
| 5 | CSB context ID check | `gt/intel_execlists_submission.c:1875-2040`: matches CSB context ID against the active port | `intel_gpu_r5.cpp:395-413`: checks only `(last & INTEL_CTX_STATUS_ACTIVE_IDLE) != 0` without checking the CSB context ID | **Fixed:** return `lastId` from `intel_gpu_csb_events()` and compare against shared `INTEL_GPU_KERNEL_CTX_ID` / `INTEL_GPU_FIRST_FILE_CTX_ID`, logging once if `ACTIVE_IDLE` arrives for an unexpected context ID |
| 6 | Gen 9 clock-gating quirk | `intel_clock_gating.c` (`cfl_init_clock_gating()`): never writes Gen 4 registers `0x6204` or `0x7408` | `intel_extreme.cpp:955` → `power.cpp:58-62` (`intel_en_gating()`): Gen 9 falls into the `else` ("i965 quirk") branch and writes `0x6204` and `0x7408` (render forcewake range `0x5200..0x7fff`) without forcewake at init | **Fixed:** return `B_OK` early in `intel_en_gating()` on Generation ≥ 8 |
| 7 | GGTT TLB flush (`wbinvd`) | `gt/intel_ggtt.c:218` (`gen8_ggtt_invalidate()`): writes `GFX_FLSH_CNTL_GEN6` (`0x101008`) = 1 only; never executes `wbinvd` | `intel_gart.cpp:1011-1022` (`intel_flush_tlbs()`): executes `asm("wbinvd;")` on every GGTT bind/unbind (`vm_create`/`vm_free`), stalling the CPU and flushing the shared LLC while the GPU runs | **Fixed:** remove `asm("wbinvd;")` on Gen 8+ and do a posting read of `GFX_FLSH_CNTL_GEN6` |
| 8 | Unhandled display pipe IIR | `display/intel_display_irq.c` (`gen8_de_irq_handler()`): clears every read pipe IIR bit | `intel_extreme.cpp:185-217` (`gen8_handle_interrupts()`): only clears `regIdentity` when `PCH_INTERRUPT_VBLANK_BDW` is set; any other bit on Pipe A/B/C would stay asserted and storm | **Fixed:** clear `identity` in `regIdentity` on the unhandled branch too |
| 9 | Forcewake & RC6 while unparked | `intel_uncore.c` (`__gen9_fw_ranges`), `gt/intel_rc6.c:118-121, 694`: forcewake taken per MMIO with ~1 ms auto-release; `intel_rc6_unpark()` writes `RC_CONTROL = 0x88040000` (HW RC6) | `intel_gpu_forcewake.cpp:116-138`, `intel_gpu_power.cpp:55-58, 508`: holds all three forcewake domains (`gt`, `render`, `media`) continuously while unparked and writes `RC_CONTROL = 0` on unpark | **Left as is:** holding forcewake while unparked is strictly safer for MMIO and avoids HW RC6 transitions mid-batch; every MMIO path in `intel_gpu_r5.cpp` was audited and verified to hold `sAwake` (or touch only `0x40000+` uncore registers) |
| 10 | Execlists submission, PPGTT, TLB (`RTCR`), context lifetime, kernel waits/locks | `gt/intel_execlists_submission.c`, `gt/gen8_ppgtt.c`, `gt/intel_tlb.c`, `gt/intel_engine_pm.c`, Haiku `timer.cpp` | `intel_gpu_execlists.cpp`, `intel_gpu_ppgtt.cpp`, `intel_gpu_r5.cpp`, `r5_gpu_core.cpp`: all MMIO polls have bounded timeouts; `sParkTimer` one-shot unlinks before callback; `sLastLoaded`/`sOutgoing` hold dead contexts until `ACTIVE_IDLE` | **Matches / verified** |

**What is still unknown (narrowed by earlier X1 boots).** No earlier X1 boot ever ran with `intel_power` active: stick 1 (15 Dec, `boot-5625u-68/syslog`) had no `intel_extreme` settings file (Lavapipe, no freeze), and the 11–13 Dec `boot-x1-*` logs have no `intel_kernel: power:` line. Stick 2 was the first X1 boot with both `intel_power true` and the composed ANV desktop (Zink, Godot) active, and it froze twice; stick 3 froze once. That narrows the suspects to the power path (`intel_power`: RC6/RPS/park/unpark/forcewake put) and the composed ANV desktop, without yet proving which of the two (or which of rows 1–8) caused all three freezes.

**Diagnostics and the `x1p` bisection step (no syslog flood).** The existing 1/s `intel_kernel: power:` line now also reports `waiters` (live waitboost waiters), `kswitch` (kernel-context switches), `rtcr` (MMIO TLB invalidates), `fw_to` (forcewake timeouts) and `irq_to` (park IRQ sync timeouts), plus rare one-shot lines for a park IRQ sync timeout or an unexpected CSB context ID. In `boot-next`'s `p6` X1 order, `x1p` (`intel_power false`, all other switches identical to `x1a`) now follows `x1a` (`x1a` → `x1p` → `x1b` → `done`). If `x1a` freezes before `checks.txt` is written, the next `boot-next` after power-cycling detects the incomplete `x1a` run (`touch.txt` present, no `checks.txt`) and advances straight to `x1p`, so the owner still only types `boot-next`. `p6-measure` and `check` verify `intel_power false` and the absence of `intel_kernel: power: on` on `x1p`.

### The X1 freeze on stick 4, round 3 — power path ruled out (#5614, 16 Dec 2026)

**What stick 4 proved.** Both `x1a` (`intel_power true`, froze at 311 s during Godot G5, `egl: zink zero-copy on 640x360`) and `x1p` (`intel_power false`, froze at 128 s right after `step drag` / `step scroll`) froze hard with no panic, no fault, no reset and no timeout line. `x1p` had zero `intel_kernel: power:` lines (vs 292 on `x1a`), proving RC6, RPS, park/unpark and waitboost are not the cause. In the last 10 s before `x1p` froze (`syslog-x1p.txt`, `[128.562]–[128.786]`): 569 submits (523 direct, 55 queued, `queue depth max 1`, `failed 0`), **`va maps 0 bo creates 0`**, 1337 syncwait wakes (1012 spurious, `exact 0`), `gpu lock wait max 1370 us`. All five X1 freezes (sticks 2, 3, 4) happen 1–6 minutes into a desktop sending work to the Intel ring; stick 1 (Lavapipe, no render node) never froze.

**Full active-path comparison against Linux 6.18 i915 (`drivers/gpu/drm/i915/`):**

| # | Area | Linux 6.18 / trace | R5 (`9d3fee3ecf`) | Status |
|---|---|---|---|---|
| 1 | Per-context ring space check | `gt/intel_ring.c` (`intel_ring_begin()`): checks `ring->space` against `RING_HEAD` before writing commands so a context never overwrites unexecuted ring commands | `intel_gpu_execlists.cpp:783-820` (`intel_gpu_vm_request()`), `intel_gpu_r5.cpp:75,1413`: `static_assert` at `:75` + `kMaxJob = 64` (`r5_gpu_internal.h:38`) already keep 64 jobs × 352 B inside 32 KiB; `kMaxPending = 128` is never reached by the core | **Fixed (defensive, not the cause):** track per-VM `pending_bytes` (including wrap padding), return `0` from `intel_as_bind()` (`B_WOULD_BLOCK` in `gpu_job_write()`) and reject in `intel_queue()`. Note: Intel always uses per-file VMs (`intel_vmid_per_file() == 1`); a hypothetical shared-VM job (`tree == NULL`, no `as_bind`) would fail at once in `intel_queue()` instead of waiting |
| 2 | Ring wrap to same `tail` offset | `gt/intel_execlists_submission.c` (`execlists_dequeue()`): tracks pending work by request/sequence, never by raw ring byte offset | `intel_gpu_r5.cpp:473`: `sHwTail[vm->slot] == vm->tail` skips submitting a context if its ring wraps back to the exact same byte offset | **Fixed (defensive, not the cause):** replaced `sHwTail` with `vm->submitted_seq < vm->last_seq` |
| 3 | CSB draining & `ACTIVE_IDLE` handling | `gt/intel_execlists_submission.c` (`process_csb()` / `gen8_csb_parse()`): always drains CSB `head..write`; on Gen 8/9 `gen8_csb_parse()` does not gate completion on the context ID (context-ID gating is Gen 12+ only) | `intel_gpu_r5.cpp:396-425`: only read CSB when `sActive != NULL \|\| sKernelSwitch`; a mismatch must log + dump trace without stalling `sActive` (the engine is already idle on `ACTIVE_IDLE`) | **Fixed:** drain stray CSB entries while idle; on `ACTIVE_IDLE` mismatch, increment `diag_csb_mismatch`, log once + dump `sTraceRing`, and still release `sActive`/`sKernelSwitch` |
| 4 | `GEN8_RTCR` TLB invalidate timeout | `gt/intel_tlb.c` (`mmio_invalidate_full()`): waits 4 ms for `GEN8_RTCR` bit 0 to clear and accounts timeouts | `intel_gpu_r5.cpp:1369-1380`: logged timeout without counting or reporting active slot | **Fixed:** count `diag_rtcr_timeouts`, log active slot, report cumulative `diag_rtcr_total` + `rtcr_to` in 1/s timer trace line |
| 5 | Unhandled display / PCH / PCU interrupts & ISR `dprintf()` | `display/intel_display_irq.c` (`gen8_display_irq_reset()`, `gen8_de_irq_handler()`) and `i915_irq.c` (`gen8_irq_reset()`, `gen8_irq_handler()`): reset/mask Pipe A/B/C, `GEN8_DE_PORT`, `GEN8_DE_MISC`, `SDE` (PCH) and `GEN8_PCU` at init, and acknowledge every pending `IIR` (`GEN8_DE_MISC_IIR` `0x44468`, `GEN8_PCU_IIR` `0x444e8`, `GEN8_DE_PORT_IIR`, `SDEIIR`, Pipe A/B/C) with no blocking console output in ISR | `intel_extreme.cpp:182-297,605-624`: on Gen 8/9 never reset/masked Pipe C, `GEN8_DE_PORT`, `GEN8_DE_MISC`, `SDE` or `GEN8_PCU` at init; `gen8_handle_interrupts()` never acknowledged `GEN8_DE_MISC_IRQ` (bit 22) or `GEN8_PCU_IRQ` (bit 30), leaving an asserted level/MSI bit to re-fire continuously; called unconditional `dprintf()` inside the ISR | **Fixed (freeze candidate):** mask & clear Pipe C, `DE_PORT`, `DE_MISC`, `SDE` and `PCU` at Gen 8/9 init (`gen8_reset_irq_bank()`); acknowledge `GEN8_DE_MISC_IIR` and `GEN8_PCU_IIR` in `gen8_handle_interrupts()`; cap ISR `dprintf()` and count every unhandled bit in `diag_disp_unhandled` / `diag_disp_last_iir` printed on the 1/s timer trace line |
| 6 | BO create/free/park & PPGTT/GGTT unbind | `i915_gem_object.c`, `i915_vma.c`, `gt/intel_ggtt.c`: pages stay pinned until VMA unbind + TLB/GGTT flush + fence signalled | `r5_gpu_core.cpp:1592-1619, 2064-2092, 2262-2280, 2778-2816`, `agp_gart.cpp:614-639`, `intel_gart.cpp:984-1026`: BOs park until `client->lastSequence` retires; `gpu_bo_unmap()` clears PTEs + `intel_vm_flush()` (`clflush` + `GEN8_RTCR`) before `delete_area()`; `Aperture::UnbindMemory()` calls `intel_flush_tlbs()` (`GFX_FLSH_CNTL_GEN6`) before `delete_area()` | **Not needed (matches):** no page is freed while mapped or in-flight; `r5_gpu_core.cpp` untouched so AMD (`radeon_hd`) is unchanged |
| 7 | Fence/syncobj waits & wakeups | `i915_request.c`, `drm_syncobj.c`: wait queues under mutex, woken on fence signal | `r5_gpu_core.cpp:3871-3965, 5650-5715`: `gpu_lock()` dropped during `entry.Wait()` with timeout; `r5_gpu_retire_wake()` uses `release_sem_etc(B_DO_NOT_RESCHEDULE)` | **Not needed (matches):** spurious wakes on `x1p` are from `gpu_sync_wake_exact false` |
| 8 | Spinlocks, IRQ-off sections & MMIO poll loops | `gt/intel_gt_irq.c`, `intel_uncore.c`: leaf spinlocks only, all MMIO waits bounded | `intel_gpu_power.cpp:139` (`sIrqLock`, inactive on `x1p`), `intel_gpu_device.cpp:94`, `intel_gpu_execlists.cpp:708` (10 µs), `intel_gpu_r5.cpp:1371` (4 ms), `intel_gpu_power.cpp:614` (1 ms) | **Not needed (verified bounded)** |
| 9 | Root cause of the 1–6 min X1 freeze | Unknown whether an unacknowledged `DE_MISC`/`PCU` IRQ, the ANV/Skia compositor workload, or the Intel kernel ring triggers the full-machine hang | `x1p` froze with `intel_power false`, `va maps 0`, `bo creates 0`, and zero 1/s kernel trace lines | **Open (bisecting on stick 5):** 1/s periodic `sTraceTimer` (no lock, no MMIO, runs even when idle) prints `intel_kernel: trace:` with cumulative `rtcr` and per-second `disp_unh`/`disp_iir`; `x1c` (`intel_power false`, `gpu_compositor false`) follows `x1p` (`x1a` → `x1p` → `x1c` → `x1b` → `done`), with automatic freeze-advance and Bluetooth fallback on `x1c` if `x1p` froze before asking |

**AMD (`radeon_hd`) safety:** zero shared C++ files were modified (`r5_gpu_core.cpp` is untouched); all kernel C++ changes are inside `intel_extreme/`. The shared stick scripts (`boot-next`, `p6-measure`, `check`, `check-pre-stick.py`) leave the HP/AMD starts unchanged (`p6 hp starts ok`).

## Testing, and the estimate

QEMU cannot test any of this: it has no Intel GPU. QEMU and the 5625U only show that nothing else broke. Every Intel claim needs the X1. Per `AGENTS.md`, a hardware step is compared with the whole trace before the boot, and all differences are fixed in one round.

| Phase | AI sessions (estimate) | X1 boots (estimate) |
|---|---|---|
| T trace kit and trace | 1 to 2 | 1 to 2 (Linux stick) |
| K Mesa 26 check and front-end table | 1 | 0 |
| I1 | 3 to 4 | 1 to 2 |
| I2 (a and b) | 4 to 6 | 1 to 2, plus 1 on the 5625U |
| I3 | 4 to 6 | 2 to 3 |
| **Phase 1** | **13 to 19** | **5 to 9**, plus 1 on the 5625U |
| I4 to I7 | 5 to 8 | 4 to 6 |
| I8 | 1 | 4 (one round) |
| **Phase 2** (I4 to I7 approved 13 Dec 2026, I8 waits) | **6 to 9** | **8 to 10** |

The bottleneck is the boots, not the code. With the X1 updater (`docs/design/X1-TEST-UPDATER.md`) a boot costs a restart instead of a stick write and read; it is built in parallel with I1a (decision 4), so that it is ready before I1b. This plan's own estimate is phase 1: 13 to 19 sessions and 5 to 9 X1 boots, plus 1 on the 5625U.

## Risks and open questions

1. **ANV and Gen 9 in later Mesa versions.** Checked: Mesa 26.3.2 and `main` (11 Dec 2026) still take Gen 9 in ANV (step K). Intel calls Gen 9 "legacy" in its own drivers, so a later Mesa may move it out, as Gen 7 and 8 went to `hasvk`. Each Mesa update checks `anv_physical_device_try_create()` and the PCI ID list again.
2. **The accelerant drives the render engine's old ring.** Checked: the `intel_extreme` kernel driver reserves a 16-page ring in the aperture (`intel_extreme.cpp`, `primary_ring_buffer`). On every Intel generation the accelerant programs the render engine's legacy ring registers (`INTEL_PRIMARY_RING_BUFFER` `0x2030`) in `intel_init_accelerant()` (`accelerant.cpp:524`, `setup_ring_buffer()` in `engine.cpp`). Its 2D hooks (`B_SCREEN_TO_SCREEN_BLIT`, `B_FILL_RECTANGLE`, `B_INVERT_RECTANGLE`, `hooks.cpp`) and the overlay write commands into that ring. With execlists on (`RING_MODE` run-list bit), that ring is not used by the GPU, so a blit would wait forever, and the writes to `0x2030`… could disturb the engine. Fix in I1a: with the render backend on, the kernel driver does not reserve that ring, the accelerant does not set it up, and the 2D hooks and the overlay return `NULL` (app_server then draws in software, as it already does on a composed R5 desktop). Before that change: check whether R5's app_server still calls those hooks. air/OS shows the opposite case: two drivers on one Intel GPU stop the machine.
3. **The common core still leans on AMD.** Checked: `r5_gpu_core.cpp` includes `r5_cs.h` (AMD PM4 and amdgpu job rules), `r5_vmid.h` and `r5_defer.h` from `src/add-ons/accelerants/radeon_hd/common`. Its 35 log lines start with `radeon_hd:`. It runs the VMID allocator itself. It takes the file's 1024 table pages from the VRAM reserve. Intel has no VMIDs and no VRAM, and needs its own log prefix (its node name, `gpu/intel_extreme/0`, is set by its own driver, as `radeon_hd/driver.cpp` sets AMD's). So I2 starts with **I2a, the core made vendor-neutral**:
   - move the AMD parts behind the backend table (new entries at the end);
   - move the shared headers to `headers/private/r5gpu`;
   - take the log prefix and the node name from the backend;
   - take page-table pages from the backend.

   AMD's fixed sequences in `docs/GRAPHICS.md` do not change. The proof is the 5625U's self-test and VulkanTeapot unchanged, on one boot.

   Written on 11 Dec 2026 (not booted yet), as `docs/GPU-ARCHITECTURE.md`, "The common core and the vendor", describes. A grep of the whole core found more than the four points above: it also called five `r5_gfx9_*` functions directly (the ring-wait debug lines and the interrupt counters), decoded PM4 packets to flush chained job buffers, checked VA ranges and job buffers with AMD's rules (`r5_vm_va_fits`, `r5_ib_span`), read fields of AMD's page-table struct (`used`, the root page), got the interface header `r5_gpu.h` only through `r5_vm.h`, and took its lock from `radeon_hd/lock.h`. All of these are now backend entries or vendor-neutral headers, and the check `gpu-core-neutral` keeps it that way. The node name was already set by the driver. What stays as it was, with the reason: the backend entries that already shipped keep their AMD names (`vmid_prepare`, `reset_mode2`, ...), because the table is only added to; the debug lines `vmid1 reused` and `gfx9 cu` keep their text, so the AMD log stays the same; the context number 1 and the `vmids` field of `GET_COUNTERS` are part of the shipped interface; the CPU cache flush (`clflushopt`) depends on the CPU, not on the GPU vendor.
4. **Workarounds.** Gen 9 has many required register settings, and some only show up as rare hangs. The trace's `i915_wa_registers` is the list; a missed one is a hang in I3c or I7, not a build error.
5. **MOCS mismatch.** If the kernel programs another cache table than ANV assumes, images are wrong or slow without an error. The table comes from the trace and is checked by readback.
6. **Sync files.** ANV wants dma-buf sync-file export and import, and Haiku has no dma-buf. The library imitates them on syncobjs. If ANV uses them in a way that does not fit, it is a new library call, not a kernel change.
7. **Power.** Without RPS the GPU may sit at its lowest clock: slow but correct. Phase 1 does not depend on it.
8. **The X1's display work (#5263)** touches the same driver. I1a is the shared base; the display work and the render work do not edit the same files in parallel.
9. **Thunderbolt Assist (#5274).** If a stick boot on the X1 needs Assist off, that stays the setting for these boots.
10. **Open: user pointers** (`VK_EXT_external_memory_host`) wait until after phase 1, with their own issue.
11. **Open: the video and blitter engines** (video decode, a transfer queue) are not in this plan. Video decode has its own: `docs/design/VIDEO-DECODE.md`. ANV on Gen 9 needs only the render engine for graphics and compute.

## Follow-up issues (opened 11 Dec 2026, after the owner's yes)

- #5280: the RenkuOS `intel_extreme` security fix (`dd4c1fd9c7`). It applies to every Intel machine with Haiku's display driver, not only the X1, and may land before I1a.
- #5281: user pointers on Intel (`GEM_USERPTR`, a new vendor-neutral call at the end).
- #5282: the blitter and video engines.
- #4597 (comment): the template backend and the porting guide of the GPU Driver Kit (decision 2), and the core work of I2a.
