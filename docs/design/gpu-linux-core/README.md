<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# What the cores need: step L1, and AMD

28 Dec 2026, for `docs/design/GPU-LINUX-CORE.md`. Everything here is read or counted, unless it says otherwise. The lists are by name; the build in L2 decides whether they are complete. A first build by hand on 29 Dec 2026 found three files that the lists missed: `buddy.c`, `ttm_module.c` and `ttm_sys_manager.c`. Files of one module call each other without `EXPORT_SYMBOL`, and the script looked only at that. It is repaired, and the lists are written again. `gt/intel_ggtt_gmch.c` is left out since the same day: it is for cards from before 2010 and needs Linux's AGP code.

| File | What it is |
|---|---|
| `i915-7.3.11.tsv` | Every file of Linux 7.3.11 that `i915` needs without its screen code, with its licence: take it, or replace it |
| `i915-7.3.11-screen.tsv` | The same with the screen code |
| `amdgpu-7.3.11.tsv` | The same for `amdgpu`, with its screen code |
| `xe-7.3.11.tsv` | The same for `xe`, without its screen code |
| `i915-7.3.11-names.tsv` | The kernel names those files call, and whether air/OS, FreeBSD or OpenBSD has a free version. Written by a script that is not kept |

`scripts/linux-core.py list` writes the first four (`--driver amdgpu --screen` for AMD's, `--driver xe` for that of `xe`). `tree` copies the listed files to a folder, so that a build sees no other. `check` refuses a file that is not free. `deps` does the same for every file the compiler really read, and `selftest` shows that a planted GPL file fails. A file without a licence text is refused too, because Linux's `COPYING` puts it under GPL-2.0.

## The size

| | Without the screen | With the screen |
|---|---|---|
| Own files of `i915` | 158, 112,258 lines | 294, 276,418 lines |
| Shared source files, taken | 25, 20,305 lines | 64, 79,646 lines |
| Headers taken as they are | 362 | 543 |
| **GPL source files to replace** | **6** | **10** |
| Headers the layer answers for | 182 | 220 |

## The screen: left out first, then taken along

More than half of `i915` is screen code. The rest of `i915` uses 90 of its functions. The shared files without the screen are held to the screen half by one exported function (`drm_mode_config_reset()`), five names in `drm_file.c`, 24 in `drm_drv.c` and the table of calls in `drm_ioctl.c`, which the shell does not use.

**First the core without screen code.** `intel_extreme` keeps the screen. A small file of R5's own answers the names above with "there is no screen". This replaces patch P1, which kept the code in and led it to its `no_display` road. Code that is not built cannot write a screen register, and that was an open question. The layer is also smaller for the first start.

**Then the screen code, as a step of its own after L4 (owner, 28 Dec 2026).** It is not left out for good, because R5's Intel driver is weakest there:

- R5's extended desktop needs Display Core, which is AMD's. On Intel nothing in R5 offers a second screen, and an external screen on the Intel test computer has not been tried (#5263).
- Linux's code has HDMI, DisplayPort, docks with several screens and USB-C for every chip that `i915` knows. Writing that again is the work per card that this design wants to avoid.
- The trial of 28 Dec 2026 showed the built-in screen through this code. It did not try an external one.
- R5 took the same road on AMD: Display Core is AMD's own screen code, behind `R5Display.h`.

The price is five more GPL files and the DRM screen half in the layer. Only one of the two may drive the screen at a time, so `intel_extreme` steps aside for that card, and the driver falls back to it when the start fails.

**Built on 29 Dec 2026 (step L4b, first part): the built-in panel with one picture.** It is a second add-on, `intel_gpu_screen`, next to `intel_gpu`, which ran on the real card without the screen and stays as it was. On 31 Dec 2026 it ran on a card, with the panel and an HDMI screen, and it is on by default since then. What happens when it fails is in `distro/graphics/gpu-driver/README.md`. The PC test has a made-up panel (`distro/graphics/linux-layer/README.md`).

**Left out, and why.** `CUT_SCREEN` in `scripts/linux-core.py` has the names; `i915_screen/r5_i915_left_out.c` answers for them. What has to come still is in [#6461](https://github.com/r5-operating-system/r5os/issues/6461).

| What | Why | What a person notices |
|---|---|---|
| Protected films (HDCP), 4 files and the shared one | DRM's helper for it is GPL and has no free version | A film that asks for protection does not play in full quality. The picture is there |
| Panels on DSI, 6 files | `drm_mipi_dsi.h` is GPL | Some tablets and small laptops. This driver says so and leaves the screen alone. `intel_extreme` has no part for these panels either, so R5 does not support them, and they are no reason to keep R5's own screen code. They are too rare to build it (owner, 29 Dec 2026) |
| `intel_lpe_audio.c` | Sound of Valleyview and Cherryview, which R5 does not start here | Nothing |
| `intel_ggtt_gmch.c` | Cards from before 2010 | Nothing: they are not started here |
| The memory that the firmware keeps for graphics | R5's first picture is in it. `i915` hears that there is none | No compressed picture in memory (FBC), so a little more power used |

## The GPL files and what takes their place

| Linux file | Lines | Replacement | Licence |
|---|---|---|---|
| `dma-fence.c` | 1,230 | FreeBSD `drm-kmod`, 675 lines | BSD-2-Clause |
| `dma-fence-array.c` | 332 | FreeBSD, 276 | BSD-2-Clause |
| `dma-fence-chain.c` | 288 | FreeBSD, 270 | BSD-2-Clause |
| `dma-fence-unwrap.c` (called by `drm_syncobj.c` through a macro, so not in the list) | | FreeBSD, 194 | BSD-2-Clause |
| `sync_file.c` | 407 | FreeBSD, without its calls for programs. Done | BSD-2-Clause |
| `dma-buf.c` | 1,876 | FreeBSD, changed and without its calls for programs. Done. Mapping for the CPU is R5's own: FreeBSD's text of that is almost Linux's, word for word | BSD-2-Clause, MIT |
| `drm_managed.c`, `drm_managed.h` | 321, 153 | R5's own, `r5_drm_managed.c`. Done. OpenBSD's version (public domain) was read, but it has no lock while the device goes away. FreeBSD's file has no licence text and is not used | MIT |
| With the screen: `drm_gem_atomic_helper.c`, `intel_acpi.c` | 456, 363 | R5's own: `screen/r5_drm_picture.c`, and `i915_screen/r5_i915_left_out.c`. The second only gives names of screens to the firmware, which R5 does not use. Done | MIT |
| With the screen: `drm_sysfs.c` | 623 | R5's own, `drm/r5_drm_entry.c`. Done | MIT |
| With the screen: `drm_hdcp_helper.c`, `drm_writeback.c` | 421, 599 | **None free.** Both are left out: copy protection of films, and writing the picture back to memory. Their callers get "not supported" | MIT |

A free licence at the top is not enough by itself: some functions in FreeBSD's files stand almost word for word in Linux's. R5 wrote its own for those (`distro/third_party/linux-layer/README.R5.md`).

Seven names of `dma-fence.h` are in none of the free versions and are written by R5: `dma_fence_enable_signaling()`, `dma_fence_driver_name()`, `dma_fence_timeline_name()`, `dma_fence_lock_irqsave()`, `dma_fence_unlock_irqrestore()`, `dma_fence_spinlock()` and `dma_fence_assert_held()`. Section 17 of the design named three, of which two are not called here.

`dma_buf_fd_install()` is new in 7.3 as well. `include/drm/drm_device.h` has no licence text, so R5 has its own (`distro/graphics/linux-layer/include/drm/`), written from what the MIT files use. Done on 29 Dec 2026: a script listed the fields that `i915`, `amdgpu`, TTM and the shared files use, with and without the screen, and `amdgpu` needs none that the others do not. None of the 181 source files of the list complains about a field when it is compiled. The first 30 lines of Linux's file were opened during this step, to look for a licence; whoever writes the new one does not open it.

`i915_trace.h` and `intel_uncore_trace.h` are empty macros (`distro/graphics/linux-layer/i915/`). `intel_uncore_trace.h` is written from the calls in `intel_uncore.c`.

**`i915_trace.h` was written by another session**, the one that leads this work, on 29 Dec 2026. It wrote the names and arguments from the calls in the MIT files of the list, did not open Linux's file, and did not have it in its folder. The file is in the tree as it was delivered. On 29 Dec 2026 the session that writes the layer opened the first 40 and the last 30 lines of Linux's `i915_trace.h`, which is GPL-2.0. That was a mistake against the rule of this proof, so that session did not write the replacement and does not change it. The same session also opened the first two lines of the three `Kconfig` files of `i915`; `r5_i915_config.h` has its names from the MIT files that use them. Since then a script shows Linux's files and refuses one that is not free.

Five files of `i915` counted on Linux's `i915_trace.h` for another header: `gem/i915_gem_shrinker.c`, `gt/gen6_ppgtt.c`, `gt/gen8_ppgtt.c`, `gt/intel_gtt.c` and `gt/intel_ppgtt.c`. They use `struct drm_i915_private` and names such as `GRAPHICS_VER()`, and `i915_drv.h` is the MIT header that defines those. The build gives it to these five (`-include`, in `scripts/linux-layer-files.sh`). `intel_ips.h`, about a chip of 2010, is an empty file.

## The kernel names

The files call **1,114 names** that Linux defines in headers the layer answers for.

| | Names |
|---|---|
| A free version exists (air/OS's layer, FreeBSD's `linuxkpi`, OpenBSD) | 1,010 |
| None found | 104 |

The 104 are smaller than they look. Some are plain C (`memcpy()`, `va_start()`) or types that the script took for a function. Real work are `list_lru` (8), pages and `vm_area` (about 10), `debugobjects` (8, empty in a normal build), the auxiliary bus (5, for a security chip that R5 leaves alone) and the fence names above.

**A name is not proof.** A free version can have the same name and do something else, or miss an argument that 7.3 added. air/OS's version is for 6.18. That is compared per function when the layer is written, and tested (section 17 of the design).

**air/OS's layer could not be taken as it is.** Its own files are MIT, but when it is built it reads 171 headers of Linux, and 170 of those are GPL or have no licence text (measured on 28 Dec 2026 with the compiler's `-M` for five of its files, on Linux 7.3.11). R5's base reads none.

**The layer is for AMD too** (the section "AMD's core" below). By a rough count of names, `amdgpu` with its scheduler, without its screen code, calls 1,034 kernel names. 550 of them are in the Intel list.

air/OS's column counts only files that carry their own licence text. Of its 285 layer files 241 do not; its `COPYING` puts them under MIT, except `linux/string.h`, which is GPL-2.0 and is not used.

## AMD's core

Built on 29 Dec 2026, before step L4, to see whether the same layer carries it. It compiles with Haiku's compiler and links against Haiku's kernel. **Nothing of it has run.** On new cards AMD's driver runs the screen as well (owner, 29 Dec 2026; section 6 of the design), so since 29 Dec 2026 its screen code, Display Core, is in the build: 963 files, 11.6 MB of code, no file refused of the 2,794 that the compiler read.

| | Without the screen (before) | With it |
|---|---|---|
| Own files of `amdgpu` | 363, 393,875 lines | 958, 937,214 lines: since 30 Dec 2026 with GCN 1, GCN 2 and the screens of the cards before Raven |
| Shared source files, taken | 31, 23,891 lines: the 25 of Intel's list, and AMD's scheduler | 67, 81,687 lines: DRM's screen half comes along |
| Headers taken as they are | 1,033, most of them lists of registers | 1,852 |
| **GPL source files to replace** | **7**, all of them answered for Intel already (`dma-fence-unwrap.c` is in this list and not in Intel's) | **13**: also `drm_sysfs.c`, `drm_writeback.c`, `drm_gem_atomic_helper.c`, `drm_gem_framebuffer_helper.c`, `drm_gem_ttm_helper.c` and `drm_hdcp_helper.c` |
| Headers the layer answers for | 185 | 213 |

Two more GPL files are missing from the table because the script leaves them out by name or does not see the call: `amdgpu_vkms.c`, a screen that is not real, and `ttm_range_manager.c`, which gives out addresses in a row. The second has a version of R5's own, `src/r5_ttm_range.c`, on Linux's MIT `drm_mm.c`. It is written from the MIT header and from how `amdgpu_gtt_mgr.c` does the same.

**What is left out, and why.** `CUT_AMD_SCREEN` in `scripts/linux-core.py` has the names.

| Part | Reason |
|---|---|
| The screen code of before Display Core (`dce_v*.c`, `atombios_crtc.c` and what goes with it) | Only for old cards, and only when Display Core is off. **Step L7 has to look at it for analog screens on old cards** |
| `amdgpu_dm_wb.c`, `amdgpu_dm_debugfs.c` | A screen that is memory, and files to find faults |
| `dmub_abm_cacp.c` | No licence text (`AMD-START.md`) |
| `dc_fpu.c` | Counts per processor; R5's `r5_dc_fpu.c` counts per thread (`KERNEL-FLOAT.md`) |
| `amdkfd` | Programs that calculate through `/dev/kfd`. R5 has no such call |
| `amdgpu_pm.c` | Only files in sysfs. The clocks themselves are in `pm/` and are built |
| The cards from before 2015 (SI, CIK) | Off in Linux's own build too, unless one asks |
| ACP and ISP | Sound and camera inside the chip |
| `amdgpu_acpi.c` | Lid, brightness, wall power. See the gaps below |

**`CONFIG_ACPI` is off, except in `amdgpu_bios.c`.** That file finds the card's own BIOS in a table of the firmware (VFCT), which laptops need. The layer hands out such tables through Haiku's ACPI module.

**Gaps, for step L5:**

- Nothing tells the core whether the computer is on wall power.
- When the card is much too hot, the core asks Linux to turn the computer off. R5 only gets a line in the log.
- When a program closes its file, Linux's core first waits for the work of that program in a call (`flush`) that the layer does not make. The release that follows cleans up too; whether that is enough has not been tested.
- A card in partitions, as in servers, is refused.
- Memory of a program that the card uses directly (`userptr`) is refused. The shell does not offer it.
- Sleep is written, as for Intel: `AMD-START.md`, "What R5 still has to write". Nothing of it has run on a real card.
- Linux's lists of computers whose panel needs something else are not there. Such a panel can stand on its side or have a wrong brightness.
- Protection against copying (HDCP) is not offered.
- On an OLED or mini LED panel of newer chips AMD can lower the power with what it calls CACP. That is not done; the ordinary brightness goes another way.

## Intel's second core, `xe`

30 Dec 2026, for step L6. The answers to the questions of that step are in section 18 of the design.

| | Without the screen | With the screen |
|---|---|---|
| Own files, with those of `i915` that `xe` builds along | 119, 83,128 lines | 239, 231,020 lines |
| Shared source files, taken | 32, 27,097 lines | 71, 88,238 lines |
| Headers taken as they are | 379 | 622 |
| **GPL source files to replace** | **6 shared ones**, all answered for `i915` already | 12: the same as with `i915`'s screen, and `drm_gem_ttm_helper.c`, which was answered for AMD |

Beside those, the script leaves these GPL files of `xe` out by name:

| Linux file | What R5 does |
|---|---|
| `xe_pt_walk.c`, `xe_pt_walk.h` | R5's own walker through a page table, written from the MIT file that calls it, `xe_pt.c`, and from `xe_pt_types.h` |
| `xe_trace*.c`, `xe_trace*.h` | Empty macros, as for `i915` |
| `xe_vsec.c`, `xe_amc.c` and their headers | Sensors and parts outside the graphics chip. "Not there" |
| `xe_heci_gsc.c`, `xe_nvm.c` | They give the security processor and the flash memory of an Arc B to two other drivers of Linux, and without those the start fails. Nobody asks for them, so `r5_xe_support.c` says "not there" |
| `xe_wa_oob.rules`, `xe_device_wa_oob.rules` | No licence text. R5 writes its own list. For Lunar Lake and Arc B **eleven repairs are open**, and R5 can reach seven of them: section 18, "The list of repairs" |

## What is left of L1

- **Done on 28 Dec 2026: the base of the layer,** in `distro/graphics/linux-layer/` and `distro/third_party/linux-layer/`. Small headers, locks, waiting, threads, timers, work queues, RCU and the fences, with tests on a PC. Not built for Haiku yet.
- **Done on 28 Dec 2026: memory,** with pages, mappings, giving memory back, scatter lists, ordered trees, trees of ranges, and the tables behind xarray, IDR, IDA and radix trees. Linux 7.3's own `drm_mm.c` builds on it unchanged and gives the right answers. On a PC only.
- **Done on 28 Dec 2026: the part that reaches a card,** devices, PCI, registers, addresses of memory for a card and interrupts, tested on a PC with a made-up card. The addresses go through Haiku's `<DMA.h>`: air/OS gives a card the plain address in RAM, which stops working when the IOMMU is on, and R5 wants that on by default later. No real card was used.
- **Done on 29 Dec 2026: the rest of the layer:** files, sharing buffers, buffers in a program's memory, the side that calls Haiku's kernel, and the small names.
- **Done on 29 Dec 2026: "there is no screen",** in `distro/graphics/linux-layer/no_screen/`. Linux's own DRM core runs on it on a PC. `i915` compiles and links with it, and has not run.
- **Done on 29 Dec 2026: the replacement for `i915_trace.h`** (see above). All 158 files of `i915` now compile with Haiku's compiler from this repository's scripts and link against Haiku's kernel. Nothing of `i915` has run.
- **Done on 29 Dec 2026: `i915` under R5's shell** (`r5_core.h`), on a PC and on a made-up card. It starts, makes buffers and addresses, runs jobs with fences, repairs a hang and stops with work still running, with Linux's files unchanged. Not in R5's kernel and not on a real card.
- **Done on 29 Dec 2026: tests of TTM,** on a PC.
