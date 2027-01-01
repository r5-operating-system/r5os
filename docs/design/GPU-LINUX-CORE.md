<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# A Linux graphics core inside an R5 driver

Technical design, 28 Dec 2026. It answers the two questions that `docs/design/GPU-DRIVER-CHOICE.md` left open: who drives the screen, and how R5's own parts talk to such a driver. Two outside reviews of 28 Dec 2026 were checked in the source and worked in; section 15 says what was taken over and what was not. What has been built since is in section 12. "Read" means read in the source; "not established" means that nobody has checked it.

Sources: Linux 6.18.52 as in `airos-works/linux-drm` (`c3868fd`), and R5 at the commit of this document. **R5 starts on Linux 7.3** (owner, 28 Dec 2026; section 17). The file and line facts below were read in 6.18.52; section 17 says which of them were read again in 7.3.11. Paths without a prefix are R5's, and where R5 has its own version of a Haiku file in `distro/`, that version counts; `i915/` and `amdgpu/` stand for `drivers/gpu/drm/i915/` and `drivers/gpu/drm/amd/amdgpu/`.

## 1. What was asked

The owner, 28 Dec 2026:

- As little work per graphics card as possible, without borrowing computers.
- No licence that spoils R5.
- **It stays native.** Nothing of Linux may be visible outside the driver.
- The code that knows the card may be a one-to-one copy, as long as everything around it is R5's.

- **A person who uses R5, and every program, sees one R5 driver.** Nothing shows that something is translated (section 3, "What a person sees").
- In the end every card goes this way (section 17).
- **Haiku compatible.** Haiku applications run unchanged; its APIs and, on the same processor, its ABI stay. Haiku's own graphics drivers keep working for the cards that use them.
- **No Linux kernel.** R5 runs on its own kernel, from Haiku. No Linux kernel runs in it, under it or beside it, also not in a virtual machine. What this design takes from Linux is the MIT driver files, built into an R5 driver. The owner confirmed on 28 Dec 2026 that this is allowed.
- Little work for a new card: mostly data and a test.

The owner, 29 Dec 2026: **compatibility goes before nativeness for now.** Where the two are at odds, more cards and more functions that work come first. For the boundary that means "calls of Linux, where needed" in section 3. The other points above stay. Speed is measured last, when everything works.

The words used below:

- **Core:** the MIT files of Linux's `i915` or `amdgpu`, and the shared DRM files they need.
- **Layer:** the kernel calls the core expects, made from Haiku kernel calls.
- **Shell:** R5's own driver code around it: the device node, the R5 calls, the settings, the log.

## 2. Answers in short

| Question | Answer |
|---|---|
| Can `i915` leave the screen alone? | **Yes, by its source.** It has a state "this chip has no display", and then skips its display code. Four things are still shared with R5's screen driver and need a rule each, and `intel_extreme` itself has to change first: today it lets go of the card when app_server closes it (section 5). |
| Can `amdgpu` leave the screen alone? | **It can be built without its display part,** but R5's screen code then needs services that only the owner of the card can give, and R5's screen code knows one AMD display generation. For new AMD cards that is the wrong split (section 6). |
| Can the compositor and the sensors stay as they are? | **Almost.** The shell answers R5's own calls. Three places in R5 recognise a card by the driver's name and must ask for the vendor instead (section 8). |
| Does anything of Linux come out of the driver? | For programs no. Since 29 Dec 2026 the R5 DRM library and Mesa may use a call of Linux where R5's own call stands in the way (section 3). |
| Is it as fast? | Not measured. The drawing is done by the same card and the same Mesa. Section 9 names where time can be lost and how the proof measures it. |

## 3. The shape

```
Applications       BView, BGLView, Vulkan          unchanged
                   app_server, Mesa, sensors
                   R5 DRM library
------------------ R5 GPU interface (r5_gpu.h) ---- /dev/gpu/<driver>/0
Shell              node, calls, sharing, limits,    R5, MIT
                   settings, log
Core               i915 or amdgpu                   Linux's MIT files, pinned
Layer              locks, memory, timers, PCI       MIT and other free licences
------------------ Haiku kernel -------------------
Screen driver      intel_extreme                    R5's, owns the PCI device (Intel)
```

One kernel add-on per vendor, with core, layer and shell in it. The two add-ons share source, not code in memory: a Haiku add-on's symbols are resolved against the kernel only, so what two add-ons share goes through a kernel module.

### The boundary

| Rule | How it is checked |
|---|---|
| The only nodes are `/dev/gpu/<driver>/<n>` and `/dev/sensors/gpu/<driver>/<n>`. No `/dev/dri` | Host test on the published names |
| The calls are those of `r5_gpu.h`, and the calls of Linux on the list below. Every other DRM call number is refused | Host test that sends DRM numbers |
| No program, library or other driver includes a header of the core or the layer | A policy check in `scripts/check-pr-policy.py` |
| The add-on exports only the driver hooks and its one module | A check of the symbol table after the link |
| Settings are R5's: `gpu false` and the like. Linux's module parameters are set in the shell's source, never read from a file | Review |
| Log lines start with the R5 driver's name. The core's own messages come out only with `gpu_debug true` | Review |
| The kernel gets no change that only the layer needs | Review |
| R5 starts and draws without the add-on: with R5's own driver, or in software | Test in QEMU, with and without the package |

### Calls of Linux, where needed

The owner's choice, 29 Dec 2026: Mesa and the R5 DRM library may use Linux's calls directly where that is needed. Needed means that a card or a function does not work, or not well, because R5's call lacks something. What works already is not rebuilt.

- **One call at a time.** Each has a line in the table below, with what did not work without it. A call that is not in the table is refused.
- **The same node,** `/dev/gpu/<driver>/<n>`. There is still no `/dev/dri`.
- **The same checks.** The shell takes the call first: the rights of the file, the limits on memory, every address and size that comes from a program. Only then does the core get it. A call that cannot be checked that way is not let through. Each has a host test with wrong values.
- **Only Linux's MIT headers** describe the calls (`i915_drm.h`, `amdgpu_drm.h`, `drm.h`).
- **Programs do not see it.** They use OpenGL, Vulkan and Haiku's kits. A program that wants to run on R5 does not call the driver itself.

| Call | Maker | What did not work without it |
|---|---|---|
| None yet | | |

### What a person sees

The owner's words, 28 Dec 2026: "ik wil dat het voor de eindgebruiker niet te zien is dat er vertaald wordt. het moet dus native lijken ook voor alle apps die gebruikt worden".

| Place | What it shows | How it is checked |
|---|---|---|
| Programs | The same APIs, files and results. No program is built again or asks which driver is there | Today's programs, unchanged, on both drivers |
| Device Manager | An R5 driver name and the name of the card. It takes the name from the driver's file, so the file has an R5 name | Search for `linux`, `i915`, `amdgpu` and `drm` in what it shows |
| Settings, "Information", sensors, ProcessController | The same lines as with R5's own driver | The two put side by side |
| Messages and the log | R5's words. An error of the core becomes an R5 error code and an R5 sentence | The same search in the syslog, without `gpu_debug` |
| Settings files, folders, packages | R5 names | The same search in the image |
| Start, sleep, a program that hangs | As with R5's own driver, and as fast (section 9) | The steps of L4 |

When this driver takes the place of `radeon_hd` or `intel_extreme` for a card, it takes over that name too: node, settings file and log stay the same.

Two things stay visible, on purpose. **The licences:** MIT asks that the notices go with the driver, so they are in License info under About R5, as for Mesa. **A crash of the kernel:** the list of functions for developers has the core's own names.

Register names inside the core are the card's own, from its maker. R5's drivers use the same registers.

The layer does lean on the inside of the kernel: air/OS's `Haiku.cpp` uses `VMCache`, `vm_page_allocate_page_run()`, `gCPU` and more from Haiku's private headers. So the add-on is built with R5's own kernel headers, by Jam, in the same build as the kernel, never apart from it. air/OS's hooks for shutdown and sleep are weak symbols that R5's kernel does not have; on R5 they would silently do nothing. They are replaced by R5's `r5_register_shutdown_hook()` and `r5_register_sleep_hook()`.

**AMD64 only.** The cards, the layer and its floating point are written for it. ARM64 and RISC-V keep software drawing, or a driver of their own.

### Firmware

`request_firmware()` in the layer looks in one place, R5's firmware directory, and gives the core a file only when its SHA-256 is in a table made at build time, as `r5_gfx9_firmware.h` is today. No match means: no file, a line in the log, and the check "firmware" of `r5_gpu_checks.h` fails, so R5 draws in software. A file whose licence does not allow passing it on does not go into the image.

### Changes to the core

The files are pinned to one Linux version and fetched by a script, as `fetch-dc.sh` does for Display Core. The changes R5 needs are a **numbered list of small patches**, each with its reason. The build fails when a patch no longer applies. The list as far as this study found it is in section 10; how the pin moves is in section 16.

### How native

The owner, 28 Dec 2026: R5 has to do this better than air/OS, so more native. air/OS shows that the way works on Haiku's kernel, but it gives programs Linux's own node (`/dev/dri`) and Linux's calls.

| Step | What | |
|---|---|---|
| 1 | Everything outside the driver is R5's: the node, the settings, the names, the log, and the calls but for the list above | **Required** |
| 2 | The layer is Haiku code. Waiting, memory, timers and interrupts use what Haiku's kernel has. It holds only what the core calls, has no GPL file and has its own tests (section 17) | **Required** |
| 3 | Sharing out memory and jobs moves from the core to R5's own code | Later, and only if a measurement shows a gain: it cuts into the core, and every update has to be fitted to it |
| 4 | The core is written again as a Haiku driver | No: that is a driver per family again |

Code from air/OS may be used in the layer where it is MIT and meets step 2. Its driver as a whole is under the GPL and does not become part of R5.

## 4. What the screen side is today

| | Intel | AMD |
|---|---|---|
| Kernel | `intel_extreme`: PCI, registers, the global page table (through `agp_gart` and `intel_gart`), the interrupt | `radeon_hd`: PCI, registers, video memory, the PSP firmware start, the interrupt ring |
| Setting the picture | The accelerant, beside app_server, for 147 active device rows (144 PCI IDs) up to Alder Lake | Display Core beside the accelerant (`docs/DISPLAY-CORE.md`), built for DCN 2.1 only; older cards through Haiku's code |
| How the composed picture gets there | A copy by the processor. Buffers for the display are refused (`scanout: NULL`, #5649) | The GPU copies or flips between buffers in video memory |
| Waiting for the screen | Vertical blank interrupt in `intel_extreme` | A thread that reads the position; hot plug is polled every 500 ms |

**On Intel the drawing side and the screen side share no buffer.** app_server draws with the GPU into its own memory and the processor copies the result to the frame buffer. So a new drawing side does not have to give the screen anything.

## 5. Intel: the core draws, `intel_extreme` keeps the screen

### The core without a display

Read in `i915/display/intel_display_device.c`: `intel_display_device_probe()` jumps to `no_display` for a chip without display. The table is then empty, `HAS_DISPLAY()` is false, the display version is 0 and no platform is set. After that:

- `intel_display_driver_probe_noirq()` returns before it makes any queue; `_probe_nogem()` and `_probe()` return at once.
- `intel_power_domains_init_hw()` reaches none of its branches, because the version is 0 and no platform is set.
- `gen9_set_dc_state()` returns. So do the interrupt reset and the interrupt start of the display part.
- `DRIVER_MODESET` and `DRIVER_ATOMIC` are taken off the driver.

**The parameter `disable_display` is not this.** Linux says about it: "Disabling display means taking over the display hardware, putting it to sleep". That would turn R5's picture off. The patch (P1) therefore takes the `no_display` road, early in the probe, so that version and platform stay empty.

`intel_opregion_setup()` and two writes at sleep (`SOUTH_CHICKEN1`, when the PCH is Cannon Point or later) do not ask for a display. They are skipped by P2.

### What both sides share

**1. The global page table (GGTT).** `intel_gart` fills it with a scratch page and gives out the aperture; the frame buffer is in there. The core manages the same table as if it were alone.

- Good: on Gen 8 and later the core's `clear_range` for this table is empty (`nop_clear_range`), at the start and at a wake-up. It writes only what it hands out itself, the error-capture pages (which it wants at address 0) and one guard page at the end.
- Rule: `intel_extreme` tells the core which range belongs to the screen. The core reserves it before it hands out anything, at the place where Linux does the same for a guest in a virtual machine (`intel_vgt_balloon()`, called before the error-capture page is chosen). Point P3 of section 10.
- Simple split: **the whole CPU aperture stays R5's, the core gets the rest.** P3 sets the core's CPU-visible window to zero (`mappable_end`), so it does not map that memory a second time (`ggtt_init_hw()` asks for it). Error capture has a path for that; mapping through the aperture is refused, and R5 has no call for it.
- This fits what `intel_gart` does in R5: on Gen 8 and later it writes scratch entries inside the aperture only (`intel_create_aperture()`), not in the core's part.
- A GPU whose table is not larger than the aperture cannot be split this way. The shell refuses it.

**2. Stolen memory.** The firmware's memory for graphics holds R5's first frame buffer. The core would use it for its own rings. Linux turns it off for a guest (`i915_gem_init_stolen()`); P4 does the same. The cost: `intel_rc6.c` reads this memory on Broxton, Gemini Lake and Meteor Lake, so the first two lose the deepest sleep state of the GPU (RC6). Other chips of Gen 9 and later do not need it for that.

**3. The interrupt.** There is one interrupt with one master register for drawing and screen. Two handlers that both turn the master off and on would lose events. R5's `gen8_interrupt_handler()` already splits it: the bits of the GT go to R5's drawing side, the rest to the screen.

- Rule: `intel_extreme` keeps the only handler and calls the core's `gen8_gt_irq_handler(gt, master)` for those bits. `gen11_gt_irq_handler()` is the same for Gen 11 and later, where R5's handler needs that split added.
- **As built (29 Dec 2026):** a lock of the layer can sleep, so the core's handler cannot run inside the interrupt. `intel_extreme` turns the master off and passes on what it said; a thread of the core's side runs `gen8_gt_irq_handler()` and then says that the master may go on. The screen's interrupts wait for that thread too.
- P5: the core does not install a handler, and `intel_irq_reset()` and `intel_irq_postinstall()` are left out as a whole. They also write the master register, the PCU bank and, from Gen 11, the `GU_MISC` bank, which `intel_extreme` uses. In their place stand the GT's own reset and start (`gen8_gt_irq_reset()`, `gen11_gt_irq_reset()` and their `_postinstall()`), for every caller: `intel_irq_install()`, `_uninstall()`, `_suspend()` and `_resume()`. Those four still set `irqs_enabled`, which the rest of the core asks for, and leave out `request_irq()` and `free_irq()`.
- Chips from graphics version 12.10 on have another master register (`DG1_MSTR_TILE_INTR`). `intel_extreme` knows none of them, so they are outside this split.

**4. Sleep, reset and power.**

- A GPU reset leaves the screen alone from Gen 5 on. Only the tables for Gen 2, 3 and 4 have `gpu_reset_clobbers_display`. **This split is for Gen 8 up to 12.0.** Older chips are refused: their page table and their start work differently.
- `intel_extreme` stays the owner of the PCI device and turns it on.
- **Sleep.** R5's kernel has a hook for old-style drivers, `r5_register_sleep_hook()`, and `radeon_hd` uses it. `intel_extreme` has none, and then the kernel refuses to sleep and says why (`PCI::_CheckSleep()`). That is safe, and it stays so for `intel_gpu`, which leaves the screen with `intel_extreme`.
- **Sleep as built for `intel_gpu_screen`** (30 Dec 2026; the card slept and woke four times in a test, a whole computer did not yet): the core has the screens, so it does both sides itself. The driver has a sleep hook of its own. It waits until the shell has no job left, and calls `i915`'s own steps, `i915_pm_ops`, in Linux's order: `prepare`, `suspend`, `suspend_late`; and `resume_early`, `resume`, `complete`. `i915` hears whether the card loses its power (S3) or keeps it (S0ix). R5's bus manager keeps the PCI configuration, and leaves the card in D0 where Linux uses D3hot. `amd_gpu` does the same with `amdgpu`'s steps since 31 Dec 2026 (`r5_amdgpu_suspend()`); it refuses for some cards, and `gpu-linux-core/AMD-START.md` says which and why.
- **Shutdown.** The core stops in `r5_register_shutdown_hook()`, before the screen driver. Both cores do now (`r5_amdgpu_rest()`, `r5_i915_rest()`).
- The mailbox to the power controller (PCODE) is used by the core. `intel_extreme` writes it on mobile Sandy Bridge and Ivy Bridge only (`intel_en_downclock()`), which are older than Gen 8.
- Runtime power-off of the whole device stays off, because the core does not know that a screen is lit.

**5. The render engine.** Unless the card is taken, `intel_extreme` reserves the old ring (`info.legacy_ring = !info.gt_taken`), and the accelerant then starts it (`setup_ring_buffer()`). That is the engine the core drives. When the core is chosen for a card, `legacy_ring` is false; the accelerant already leaves the engine alone then. This is settled when the driver starts, before app_server opens the screen.

### A fault in `intel_extreme` itself

From Gen 11, `init_interrupt_handler()` switches the `GU_MISC` interrupt on (`GEN11_GU_MISC_GSE`), and `gen11_interrupt_handler()` never clears it. When it comes, the master register keeps reporting it. Haiku has the same code. The second review found it by reading; it has not been seen on a computer. R5 has no use for this interrupt, so it stays masked. That repair is right without this plan.

### What `intel_extreme` must change first

Today it takes the card in the first `device_open()` (`intel_extreme_init()`: aperture, registers, interrupt) and lets go of everything in the last `device_free()` (`intel_extreme_uninit()`). So before app_server there is nothing to share, and when app_server stops, the registers and the interrupt would vanish under a running core.

- What the card needs goes under one counter, which `device_open()` and `acquire()` both raise. The last one to leave turns it off.
- What belongs to the screen alone, such as its frame buffer and the accelerant's data, stays with `device_open()`.
- A second start of app_server must not clear page-table entries or the interrupt settings of the GT.

This changes a driver that works today, so it is a step of its own (L2b), tested on the Intel test computer with R5's own drawing side first.

### The module between them

`intel_extreme` publishes a private kernel module. It is a BeOS-style module with a version in its name, in the shape of `agp_gart_module_info`:

| Call | Meaning |
|---|---|
| `acquire(index, &info)` | Raises the counter, and takes the card when nobody has yet. PCI address, mapped registers, the reserved GGTT range, the interrupt vector. Refused when another driver has the card, or when the screen runs the old ring |
| `set_interrupt_hook(index, hook, cookie)` | The function for the GT bits. It is called with the master interrupt off, and the master stays off until `interrupt_done()` |
| `interrupt_done(index)` | The core's thread has cleared the interrupt registers of the GT; the master may go on. Once for each call of the hook, from any thread |
| `release(index)` | Hook gone, no handler still running, counter down |

**As built (step L2b, 29 Dec 2026):** `intel_extreme_share.h` has the exact contract. Version 1 has no `set_power_hook()`: that comes when `intel_extreme` has a sleep hook. `acquire()` also refuses three things that were not foreseen here: Ice Lake, which the device table drove as a chip of version 9 (repaired the same day, #6404, and shared since then); Cherryview, whose page table gives its size in other bits; and a screen that is already open with the old ring.

So the screen works when the core is missing, refuses the card or fails to start.

### Which cards that gives

Cards that `i915` knows and whose screen `intel_extreme` drives. R5's own drawing side knew one of them, `9b41`, until it was taken out. Tiger Lake and older need no GuC firmware (`uc_expand_default_options()`); newer chips such as Alder Lake-P do. The screen code of `intel_extreme` has been tested by R5 on one computer; for the others Haiku's experience counts.

This first step leaves out everything before graphics version 8, Cherryview, the chips that `intel_extreme` has no row for, and everything from version 12.10 on: DG1, the first Arc cards, Meteor Lake, Arrow Lake, and all that needs `xe`. They come back in step L6 (section 12, "All cards, old and new").

## 6. AMD: why the same split is wrong for new cards

### It is possible

Without `CONFIG_DRM_AMD_DC`, `amdgpu_discovery_set_display_ip_blocks()` adds no display block. The card then starts with memory, firmware, interrupts, power and engines. The memory of the firmware's picture is kept at first (`amdgpu_gmc_get_vbios_allocations()`).

### What R5's screen code then still needs

Display Core in R5 asks its host for registers, memory in video memory, firmware, the video BIOS and time (`r5_display_host`). All of that is the card owner's, and the owner would be the core:

| Needed | Who has it on AMD | Consequence |
|---|---|---|
| Video memory for the picture | The core's memory manager (TTM) | The shell must hand out fixed buffers |
| Firmware of the display (DMCUB) | Loaded by the PSP, one firmware processor with one command ring | The shell must load it through the core. Without the display part the core does not load it itself |
| Clocks for the display | The SMU. Linux's display part uses 19 different calls for it (`amdgpu_dpm_*` in `amdgpu_dm`) | Each needed call goes through the shell |
| Hot plug, vertical blank | The one interrupt ring | R5 polls today, so not at first |
| Reset and sleep | The core resets the whole chip after a hang. In Linux 7.3 the family of our test computer is also reset when the driver is unloaded, no longer at every start (`gpu-linux-core/AMD-START.md`) | The screen side must stop before and set its picture again after. What the reset does to a lit screen is not established |

### And it would show a picture on one generation only

R5 builds 199 files of Display Core, for DCN 2.1. Linux has 452 source files in `dc` and `dmub`, with separate files for DCN 2.0, 2.01, 3.0, 3.01, 3.02, 3.03, 3.1, 3.14, 3.15, 3.16, 3.2, 3.21, 3.5, 3.51, 3.6 and 4.01. A new AMD card needs its own generation there, plus the part around it that R5 wrote for 2.1 and that Linux has in `amdgpu_dm` (some 30,000 lines). So "the drawing works" would still mean "no picture" for most new cards, and each generation would be new work. That is what the owner wants to avoid.

### What was chosen for AMD

**Chosen (owner, 29 Dec 2026): on new AMD cards AMD's own driver runs the screen as well.** The way below was the proposal and is now the plan of step L5.

**The core keeps its display part, and R5 keeps the interface to it.** `R5Display.h` already separates the two: an engine answers `probe`, `detect`, `commit`, `flip`, `cursor`, `hpd`, `power`. Today the engine is Display Core beside the accelerant. A second engine behind the same functions passes them to the shell, and the shell passes them to the core.

- app_server, the accelerant, Settings and the multi-monitor code do not change.
- The new calls are R5's (`R5_DISPLAY_*`, private, only for app_server's accelerant), not Linux's mode-setting calls.
- One owner of the card: memory, firmware, clocks, reset and sleep stay together, as AMD tests them.
- **It moves the screen code of these cards into the kernel.** Display Core uses floating point there, and **air/OS's way cannot be copied**: its `kernel_fpu_begin()` is empty, with the note that Haiku saves the state at every entry into the kernel. That is true for interrupts, not for a system call. `x86_64_syscall_entry` in R5's `interrupts.S` saves nothing, and only clears registers on the way out. Display Core would then calculate with the rounding and the error settings (MXCSR, x87 control word) of whatever program called, and leave its own behind. The layer has a real pair since the work for Intel: keep the settings of the caller, set the start values, put them back. With one file of AMD replaced, that is enough, and R5's kernel does not have to change: `gpu-linux-core/KERNEL-FLOAT.md`.
- The AMD computer that works today keeps `radeon_hd` and its Display Core as the default. There the new way is off, unless a setting asks for it. What `amdgpu` needs to start on it: `gpu-linux-core/AMD-START.md`.

This differs from the wish to keep the screen in R5's hands. What stays in R5's hands is the interface and everything above it. The design of the floating point (`gpu-linux-core/KERNEL-FLOAT.md`) is reviewed before it is written.

| | Split as on Intel | Display part inside the core |
|---|---|---|
| Picture on a new generation | After porting that generation | In the core already |
| Owners of one card | Two | One |
| Screen code in the kernel | No | Yes |
| New R5 code | Memory, firmware, clocks, reset between the two; per generation Display Core files | One engine behind `R5Display.h`, one set of private calls |

For **Intel cards whose screen `intel_extreme` does not know**, the same second engine is the way later.

## 7. The shell: how every R5 call is answered

The shell does not go under `r5_gpu_core.cpp`. That core keeps the buffers, page tables, queues and fences itself; so does Linux's. Two owners of one page table cannot work. The shell is a second, smaller answer to the same calls. It uses R5's header-only parts where the rule is the same: `r5_share.h` (tokens), `r5_gpu_book.h` (limits), `r5_gpu_checks.h` (support levels).

| R5 call | On `i915` | On `amdgpu` |
|---|---|---|
| `GET_INFO` | Common part and Intel block from the core's device info | Common part; the AMD block has the layout of Linux's `drm_amdgpu_info_device` |
| `CTX_CREATE`, `CTX_DESTROY` | A context in the file's one address space | A context |
| `BO_CREATE`, `BO_FREE`, `BO_MAP` | GEM object; mapping by `vm_clone_area()` or page by page in the calling team | The same |
| `VA_MAP`, `VA_UNMAP`, `VA_REPLACE`, `VA_CLEAR` | **No such call exists** (see below): a table in the shell | `amdgpu_gem_va_ioctl()`, which has the same operations |
| `CS_SUBMIT` | `i915_gem_do_execbuffer()` | The parser of `amdgpu_cs.c` |
| `FENCE_WAIT`, `SYNCOBJ_*`, `FENCE_PAGE` | The shell's numbers over Linux's fences | The same |
| `BO_EXPORT`, `BO_IMPORT`, `BO_PRESENT_MARK`, `BO_FENCE` | R5's tokens and checks over a reference to the GEM object | The same |
| `SCANOUT_BO` | Refused, as today | With the display part inside: a buffer fixed in video memory |
| `GET_SENSORS`, `GET_ACTIVITY`, `GET_CLIENTS` | Section 8 | Section 8 |
| `READ_REG` | The allow-list of today (the timestamp) | The core's own allow-list |
| Self test, debug and stage calls | Refused | Refused |

**When a program ends**, by itself or by a crash, the shell calls `lx_files_team_gone()` with its team. The layer keeps the numbers a program has for files (sync files, shared buffers) and cannot see a program end; without this call they, and the memory behind them, stay until the driver is unloaded. Today only the tests call it. L3 is not done before a test ends a program in the middle of its work and finds nothing left.

### Four places where the models differ

**1. Addresses on `i915`.** R5 maps a buffer at an address once and it stays. `i915` has no call for that; Linux's header for it does not contain `VM_BIND`. There, every job brings the list of all its buffers with their addresses. The shell keeps the file's table of mappings and builds the list for each job.

- Without help, the list has to name every mapped buffer of the file, because the kernel does not know which ones a job uses. Keeping the list between jobs saves little: the core looks up, locks and marks every buffer in it for each job (`eb_lookup_vmas()` and the loops after it).
- ANV does hand over a list per job. The R5 DRM library turns it into `VA_MAP` calls and drops it (`r5_i915_execbuffer2()`).
- **So `CS_SUBMIT` gets an optional list of buffers,** which the library fills on Intel. It holds R5's own handles and says nothing about Linux. A driver that does not need it ignores it. The two fields come into `r5_gpu_cs` itself, zero buffers meaning "no list", with every caller and `docs/GPU-ARCHITECTURE.md` in the same pull request, as `AGENTS.md` says for the time before the first release candidate. The kernel takes only the exact size of a call (`gpu_copy_in()`), so kernel and library change together. A buffer that a program leaves out can only make that program's own job fail. The measurement of section 9 is done with and without it.
- `VA_PRT` (memory without contents) is refused.

**2. Nested pointers.** The core reads parts of a job from the program's memory (`copy_from_user()` in `i915_gem_execbuffer.c` and `amdgpu_cs.c`). The shell has already copied and checked them and has them in kernel memory. A general switch "accept kernel addresses now" is unsafe and is not made. Instead the patches add an entry behind the copy. `i915_gem_do_execbuffer()` already takes the list of buffers from kernel memory, with room behind it for its own notes. Its fences it finds by handle, in Linux's sync objects or a file, and it gives none back. P6 gives it the fences themselves and returns the fence of the job, and `amdgpu_cs.c` needs the same for its chunks (P7).

**3. Job numbers.** R5 gives every job of the device a number, and app_server waits for numbers of other programs. Linux gives a fence per job. The shell counts, keeps number and fence together, and drops the pair when the fence is done. A program may wait only for a number that was handed out. `retired` in the fence page is the highest number of that file with nothing older still running, as `r5_gpu.h` says.

**4. Sync objects.** R5's rules differ from Linux's in details: a binary object follows the latest job, and a wait can be for "submitted" or for "done". The shell keeps R5's objects and uses Linux's fences only underneath.

R5 also accepts a job that waits for a point nobody has submitted yet (`CS_SUBMIT` keeps it as `waitAt`). The core refuses that (`add_timeline_fence_array()`). So the shell has a queue of its own: a job goes to the core when everything it waits for has been submitted, in the order of its context. The rules are those of `r5_sched.h`. One test gives the same random calls to R5's own core and to the shell and compares the answers (`scripts/test-r5-shell.cpp`); it decides whether the rules are the same. Today's test of the rings cannot run against the shell, because it looks inside R5's own core.

### What the interface lacks for new cards

`r5_gpu.h` was made for two cards. Until the first release candidate it may change, with every caller in the same pull request (`AGENTS.md`). Seen so far:

- **Intel block:** the only platform is Comet Lake and the only cache table is Gen 9's. It needs the core's platform number, more engines, memory on the card, and the hardware description that newer firmware hands to Mesa.
- **Buffers:** cache mode and tiling for newer Intel chips.
- **AMD:** the block fits. User queues and video stay off.
- **The R5 DRM library** needs these passed on. Its Intel part answers "no" or "not here" today to a number of Linux's questions, such as scheduler priorities and the state of the HuC firmware. Which of them a newer chip needs is not established.

## 8. The parts of R5 that talk to the driver directly

Searched in `distro/` for every use of an R5 GPU call outside the drivers and the library.

| Part | Uses | With the shell |
|---|---|---|
| Compositor, `Compositor.cpp` | `GET_INFO`: version, "available", "lost" | Unchanged |
| Shared windows, `CompositorShare.cpp` | Tokens, job numbers, `FENCE_WAIT` | Unchanged. The import goes through the R5 DRM library |
| GPU copy, `GPUCopy.cpp` | Buffers, addresses, jobs, `SCANOUT_BO`, with a packet of AMD's | **Only on GC 9.3,** where it was tested; elsewhere the processor copies, as on Intel today |
| Page flip, `CompositorScanout.cpp` | Buffers of the GPU copy | Off, as on Intel today |
| Which Vulkan driver, `GPUNode.cpp` | **The driver's name:** `radeon_hd` is AMD, `intel_extreme` Intel | **Must change** |
| Mesa: EGL, Zink, windows | The node by `r5_gpu_node.h`; `GET_INFO`'s "available" | Unchanged |
| Settings of the GPU | The file with the driver's name (`r5_gpu_settings_driver()`) | Works with a new name; Login's boot check must know it |
| Sensors, `SensorRoster.cpp` | `/dev/sensors/gpu/…`, three calls | Unchanged |
| Test programs | `r5-gpu-selftest`, `r5-gpu-isolation` choose commands by vendor or name | Ask for the vendor; stages of R5's own rings are skipped |

**The places that go by name:**

| Place | What it needs |
|---|---|
| `GPUNode::IsAmd()`, `IsIntel()`; the boot check; `r5-gpu-selftest`, `r5-gpu-isolation` | The vendor, from `GET_INFO` |
| `GPUCopy.cpp`, `is_graphics_9_3()` | **Done: the generation,** from the family and revision in the AMD block of `GET_INFO`, as Mesa does it. The version in `hw_ip` does not work: `radeon_hd` says 9.3 there and `amdgpu` 9.0. The vendor alone would switch the copy on for every AMD card. The driver's name is not enough either: `radeon_hd` may drive GFX8 one day (`GPU-GFX8.md`) |
| `AccountAdmin.cpp:3619`, the drivers whose settings an administrator may write | The new driver's name, when there is one |
| `R5OutputHWInterface.cpp`, `DisplayScreens.cpp`, `DriverSettingsAdmin.cpp`: the places of several screens are stored under `radeon_hd` | Only when the new AMD driver drives screens (L5) |
| `user_boundary_test.cpp`; the word list of `r5_pstate_log.cpp` | The new name, when there is one |

The first row is right without this plan too, and is a small pull request of its own.

**A computer with two GPUs:** `r5_gpu_node.h` takes `radeon_hd` first and then the order of the directory, which is not a choice. Before such a computer is supported it needs a rule, for example the GPU whose screen is lit. That is not part of this plan.

**As built for Intel (29 Dec 2026):** the new driver uses the nodes and the settings file of `intel_extreme` (`distro/graphics/gpu-driver/README.md`), so none of the places above has to change for it. The two drawing sides are never there together.

**Two nodes for one card must never exist.** `r5_gpu_node.h` takes `radeon_hd` first and then the first other driver it finds. `acquire()` refuses a card that another driver has.

### Sensors

| R5's value | `i915` | `amdgpu` |
|---|---|---|
| Temperature, clocks, load | The clock (`intel_rps_read_actual_frequency()`). `i915` reads a temperature on DG1 and DG2 only (`i915_hwmon.c`); graphics inside the processor have the processor's sensor, so R5 shows no second line for them | `AMDGPU_PP_SENSOR_*`: temperature, clocks, load, power |
| Activity per engine | `intel_engine_get_busy_time()`, only for an engine with `intel_engine_supports_stats()`; otherwise from the fences | From the jobs' fences, as R5's core does |
| Per program | The shell counts per open file: time from fences, memory from its own buffers | The same |
| Reason for slowing down | Left out at first | The core's throttle status |

A value the card does not give is left out. That is already the rule of the interface. Reading a sensor must not wake a sleeping card, and `amdgpu_dpm_read_sensor()` does not look at that itself. So the shell keeps the state "awake", set by the sleep hooks, and answers "not now" without calling the core.

## 9. Speed

Nothing was measured. The card, its commands and Mesa's compiler are the same, so the time in the GPU should be equal at equal clocks. Differences can come from:

| Where | Expected | Measured by |
|---|---|---|
| A job: library, shell, core | Slower than R5's own driver. The list of buffers on `i915` is the main suspect | Time of `CS_SUBMIT` with 10, 100 and 1,000 buffers |
| Clocks | Can be better or worse; the core steers them itself | Same scene, clock and frames recorded together |
| Mapping memory | Unknown | Time of `BO_CREATE` and `BO_MAP`, 4 KB to 64 MB |
| Waiting | The same, if the fence page works | Calls into the kernel per frame |
| Picture to the screen | The same on Intel: the same copy | Time of the copy |

The proof runs the same programs with both drivers on the same computer, three times each, after the same warm-up: VulkanTeapot, GLTeapot, WavePebble 3D, the desktop with ten windows, and the tests above. It reports the middle value and the slowest frames. **Proposed limit:** at most 5% fewer frames in the 3D programs and no dropped frames on the desktop that R5's driver does not drop. The owner may set another one.

## 10. Patches found so far

**P1 to P6 need no change in Linux's files** (29 Dec 2026). R5's own files do them, in `distro/graphics/linux-layer/`: they include the file of Linux as it is and give one function another name, or answer instead of a file that is not built. So a new version of Linux has nothing to patch there. Of P2, three places are in screen files that are not built, and the call for the aperture gets its answer in `r5_i915_config.h`. P7 is for `amdgpu`.

| # | Core | What | Why |
|---|---|---|---|
| P1 | `i915` | The screen code is not built; a file of R5's own answers "no screen" (L1, `gpu-linux-core/README.md`). Before L1 this was: take the `no_display` road | The screen is `intel_extreme`'s |
| P2 | `i915` | No OpRegion, no `SOUTH_CHICKEN1` at sleep, no `aperture_remove_conflicting_pci_devices()`, no entry in the VGA list (`intel_vga_register()`) | These do not ask for a display |
| P3 | `i915` | Reserve the screen's range in the GGTT; no CPU-visible window for the core. Done in `i915/r5_i915_place.c` | Two users of one table |
| P4 | `i915` | No stolen memory | It holds the first picture |
| P5 | `i915` | No own interrupt handler; only the GT's part of reset and start, also at stop, sleep and wake-up. Done in `i915/r5_i915_irq.c` | One interrupt, one owner |
| P6 | `i915` | An entry for a job with its list in kernel memory, which takes fences and returns one. Done in `i915/r5_i915_execbuffer.c` | No user pointers from the shell |
| P7 | `amdgpu` | The same for its chunks. Done in `amdgpu/r5_amdgpu_cs.c`; `r5_amdgpu_info.c` does it for the questions about the card | The same |

Points P1 to P5 all say one thing: "you are not alone on this card". Linux has that idea for guests in a virtual machine, so most of the places exist.

## 11. The other way: a small driver of R5's own per family

The owner asked for this next to it. R5 writes the driver and takes over MIT tables and functions of Linux, with their notice, where they fit. That is how today's two drivers were made.

| | The Linux core inside | A small driver per family |
|---|---|---|
| How native | Outside completely, inside not | Completely |
| Lines in the kernel | About 292,000 (Intel) or 711,000 (AMD), with parts that are never used | About 7,300 (AMD) and 7,500 (Intel) today, on a shared core of 7,658 |
| Cards | All that the core knows, after a test each | The family that was built |
| New family | Mostly there | A backend. For AMD GC 10 to 12, Linux itself has 12 to 14 files of 15,700 to 18,200 lines per generation, on top of its shared part |
| Repairs for a card | Come with a new Linux version | R5 finds them |
| R5 can explain every line | No | Yes |
| Screen on a new card | Intel: R5's. AMD: in the core | R5's, per generation |
| Can start now on hardware the project has | Yes, to compare | No: a new family needs its card from the first day |
| A fault | In code R5 did not write | In code R5 wrote and few computers have tried |

They do not exclude each other: both answer the same R5 calls, so a card can move from one to the other later without a change for programs.

A third way, taking over a native MIT driver that already works, is in `docs/design/GPU-GFX8.md`. It comes first where such a driver exists.

**Advice:** the core for cards that R5 does not have, a driver of R5's own where it exists or where the project really wants to know the hardware. Rewriting all of the core as Haiku code is not advised: the card gets the same commands, but every repair in Linux would have to be translated by hand again.

## 12. The proof

It replaces steps L1 to L4 of `GPU-DRIVER-CHOICE.md`. The numbers are guesses, in AI sessions.

| Step | What | Passed when | Sessions |
|---|---|---|---|
| L0 | R5 recognises a card by vendor, and the GPU copy asks for GC 9.3 (section 8) | Nothing changes on the two test computers | 1 |
| L1 | The layer read file by file and brought to Linux 7.3 (section 17); a free replacement for each GPL file, by name; the report with nine points that `docs/LICENSING.md` asks before a component comes in; a check that refuses a GPL file | The list is complete, the report is there and the check fails on a planted GPL file | 3 to 5 |
| L2 | `i915` and the layer build for R5, with P1 to P6 | No GPL file and no unknown symbol | 2 to 3 |
| L2b | `intel_extreme` shares the card (section 5) | With R5's own drawing side: app_server stops and starts, the picture and the drawing stay | 1 |
| L3 | The shell, on a PC first, with a made-up card under it | The same random calls get the same answers from R5's own core and from the shell; the boundary tests of section 3 pass; a program that ends or crashes leaves no file open (section 7) | 2 to 3 |
| L4 | On the Intel test computer, off by default | The picture stays; Vulkan draws; two programs are kept apart; a hang is repaired; app_server can restart; the computer refuses to sleep and says why, as today; the limits of section 9 | 2 to 3, and a few starts by the owner |
| | **The owner chose on 29 Dec 2026, after the first start of L4:** go on, for AMD too | | |
| L4b | Intel: Linux's screen code comes along, behind `R5Display.h`, for external screens too (`gpu-linux-core/README.md`) | The built-in and an external screen, pulling the cable, app_server restart, falling back to `intel_extreme` | Estimated after L4. The first part, the built-in panel with one picture, was built on 29 Dec 2026. On 31 Dec it ran on `8086:9b41` with the panel and an HDMI screen together, and since then it is in the image and on by default for the Intel cards of `r5_gpu_maker.h`. Pulling the cable and a restart of app_server were not tried |
| L5 | AMD, with the screen in the core (section 6): the core without its screen code built on the layer of today; what a start needs, from the source; the floating point in the kernel; the screen part behind `R5Display.h`; then the AMD test computer. Off by default | As L4, and the picture: the built-in and an external screen, and back to `radeon_hd` with one setting | Not estimated yet |
| L6 | Intel, the other cards ([#6398](https://github.com/r5-operating-system/r5os/issues/6398)), after L4. First find out what Linux's `xe` needs, for Lunar Lake, the Arc B series and later; and what `i915` needs for the cards that the first step leaves out, new (Meteor Lake, Arrow Lake, the first Arc cards) and old. Then build it, in that order | The eight questions below are answered in section 18, with the steps; then each family starts on a real computer | Section 18 |
| L7 | AMD, the other cards ([#6400](https://github.com/r5-operating-system/r5os/issues/6400)), after L5. The other families of `amdgpu`, old and new; and first find out what Linux's `radeon` needs, for the cards before GCN | Each family starts on a real computer. The cards before GCN have a way of their own, or it says here why not | See the steps in `gpu-linux-core/AMD-FAMILIES.md` |

**What L6 finds out first.** The answers are in section 18.

1. Which cards `xe` drives in Linux 7.3, and where it overlaps with `i915`. The first answer is in the table below.
2. The licence of every file that `xe` needs. The files looked at carry the MIT text; nobody has gone through all of them.
3. What `xe` asks of the layer that `i915` and `amdgpu` do not.
4. How the picture works. `intel_extreme` has no rows for these cards, so the split of section 5 may not fit; the way of section 6 may.
5. Which firmware the cards need, its licence, and how it gets into the image.
6. What the Intel block of `r5_gpu.h` and Mesa need for these generations, also for cards with memory of their own.
7. Which real computers can test it.
8. For the older chips: what the drawing and the picture need, and which Mesa driver covers them.

**What L7 finds out first:**

1. All AMD families, their driver, display generation and step. The first answer is in the table below.
2. What `radeon` needs: the licence of every file, what it asks of the layer, and which Mesa driver covers those cards.
3. For GCN 1 and 2, which driver suits R5 best, since both know those cards.
4. Which firmware each family needs, its licence, and how it gets into the image.
5. What the AMD block of `r5_gpu.h` and Mesa need per generation, also for cards with memory of their own.
6. Which real computers can test it.

**L7, the answers of 30 Dec 2026:** `gpu-linux-core/AMD-FAMILIES.md` has all six, with the steps in order. In short: `amdgpu` covers every card from GCN 1 on; eleven kinds start on a PC with a made-up card, and one of them, Renoir, on a real one too; the firmware is in the image already; `radeon` is not taken over (the owner, 30 Dec 2026), so the processor draws on the cards from before 2012.

**L5 on 29 Dec 2026.** `amdgpu` compiles and links on the same layer, with its screen code (`gpu-linux-core/README.md`, "AMD's core"), and is connected to the shell. The add-on `amd_gpu` starts it. On 30 Dec 2026 it ran on a card, with the picture, the desktop and films, and since then it is in the image and on by default for that card, for a test stick (`gpu-linux-core/AMD-START.md`). R5's part for the first picture is written: the node for app_server (`gpu-driver/Screen.cpp`), the engine behind `R5Display.h` (`distro/display/lib/r5_display_kernel.c`) and the accelerant `r5_screen`. Its private calls are called `R5_SCREEN_*`, because `R5_DISPLAY_*` are already numbers of app_server's accelerant hooks. What a first start asks, and what R5 still has to write for it, is in `gpu-linux-core/AMD-START.md`. What R5 checks at each start, and when it turns the maker's driver off for a card: `gpu-linux-core/START-CHECKS.md`.

It stops when L2 cannot be built without GPL code, when the screen cannot be kept apart in L4, or when the speed limit cannot be met. R5's own drivers then stay as they are, and L0 stays useful.

**L1 began on 28 Dec 2026.** The list of files, the replacements and the check are in `docs/design/gpu-linux-core/README.md`; the licence report is in `docs/LICENSING.md`. The base of the layer, its memory part, the part that reaches a card, files and sharing are in `distro/graphics/linux-layer/`, tested on a PC only. The part that calls Haiku's kernel is there too; it compiles and links against the kernel, and first ran with L4 (below). The rest is still to be written. For L2: no file of the core may define a name that Haiku's kernel has, because an add-on then gets the kernel's (`scripts/check-linux-layer-haiku.sh` looks for them in the layer).

**L3 on 29 Dec 2026.** The shell is in `distro/graphics/gpu-shell/`; its README says how it differs from R5's own core and what it leaves out. On a PC, with a made-up card, the row above passes, but for one part. Of section 3, two tests are there: a call of Linux is refused, and `scripts/check-pr-policy.py` refuses a program that includes a header of the layer (`layer-inside`). The rest needs a driver, so it comes with step L4. The shell compiles with Haiku's compiler and links against the kernel. It ran in R5 for the first time with L4, below. Since 29 Dec 2026 Linux's own `i915` runs under the shell on a PC too, with a made-up card. The part that loads it in R5 is not written yet. The optional list of buffers in `CS_SUBMIT` (section 7) is not in it yet, because that changes the interface.

**L4, the first start on a real card, 29 Dec 2026.** Intel's core drew the desktop on Comet Lake (8086:9b41), at the first try, while `intel_extreme` kept the screen: about five and a half minutes, with the compositor, Skia, VulkanTeapot and Zink, and a normal shutdown. The log has no hang, reset or panic. `CHANGELOG.md` has the numbers.

**Video on the same card, 29 Dec 2026.** With `gpu_maker_video true` the video engine decoded ten test films: H.264 with 8 bits, and H.265 and VP9 with 8 and 10 bits, each in 1920x1080 and 3840x2160. All 120 pictures of every film were the same as the processor's, while the card also drew the desktop. Since then it is on by default on this card. What was left is in `VIDEO-DECODE.md`, section 9, "What is left before MediaPlayer uses it by itself".

**On by default.** The owner, 29 Dec 2026: Intel's own driver does not have to wait for sleep. The switch is per card (`r5_gpu_maker.h`, section 16). A test stick with hangs, a restart and a power off came first; after it the owner said yes to Comet Lake (8086:9b41), with video. Since then `intel_gpu` is built with the image and is part of it (`distro/graphics/gpu-driver/README.md`).

| Asked of L4 | State | The smallest way to show it |
|---|---|---|
| The picture stays, Vulkan draws | Seen | |
| Enough buffers for a long session | Repaired, not seen on a card yet: memory is the limit now. Before, app_server stopped at 512 buffers after 49 and 66 seconds | No "no room" and no "BO_CREATE refused" in the log |
| Two programs are kept apart | Open | `r5-gpu-isolation`, `r5-gpu-isolation pair` |
| The computer refuses to sleep and says why | Open | Choose Sleep once |
| The speed against R5's own driver | Not possible any more on Comet Lake: R5's own driver is off there, and no setting brings it back | |
| A hang is repaired | Seen on a test stick, 29 Dec 2026: three hangs of 3D and two of video, and each time only the program that hung was stopped | A program that sends a job without an end; after it a normal job has to finish and the desktop has to go on |
| app_server can start again | Open | Stop app_server from outside, as the last test; the desktop has to come back on the card |
| No register of the screen is written by the core | Open (section 14) | A list of the writes, compared on a PC |

**One start for the open rows,** in this order, so that a failure costs as little as possible. A normal image will do, because the driver is on by default on this card.

1. Use the desktop, then run `r5-gpu-isolation` and `r5-gpu-isolation pair`. Both have to say that they passed.
2. Choose Sleep once. The computer stays on and says why.
3. Note the speed of GLTeapot without its limit and of one Vulkan program.
4. Stop app_server from outside. The desktop has to come back on the card. Then shut down normally.

The log must have no "BO_CREATE refused" and no panic. The writes to registers of the screen are compared on a PC and need no start.

### All cards, old and new

The goal is every AMD and Intel card (section 17). These tables say which driver knows a family, in which step it comes, and what is missing. They were read on 29 Dec 2026 in Linux 7.3.11 (`i915_pci.c`, `intel_uc_fw.c`, `xe_pci.c`, `radeon_family.h`, `amdgpu_drv.c`, `amdgpu_discovery.c`, `dc_resource.c`), in Mesa 26.3.2, in the device table of `intel_extreme`, and in its check for sharing a card (step L2b). A family counts as supported only after it has started on a real computer. "Not looked up yet" means just that.

**Mesa** in the tables is what exists. R5 builds only `anv` (Intel), `radv` (AMD), and OpenGL on top of those with Zink. Every other driver named there still has to be built and connected to R5's calls. What that takes is not looked up yet.

**Intel** ([#6398](https://github.com/r5-operating-system/r5os/issues/6398))

| Family | Graphics version | Driver | Step | Picture | Mesa | Firmware | Test computer |
|---|---|---|---|---|---|---|---|
| i830 to i865 | 2 | `i915` | L6 | `intel_extreme` has rows | None: `i915g` begins at version 3 | None in `i915`'s table | None |
| i915 to G33, Pineview | 3 | `i915` | L6 | `intel_extreme` has rows | `i915g`, OpenGL only | None in the table | None |
| i965 to GM45 | 4 | `i915` | L6 | `intel_extreme` has rows | `crocus`, OpenGL only | None in the table | None |
| Ironlake, Sandy Bridge | 5, 6 | `i915` | L6 | `intel_extreme` has rows | `crocus`, OpenGL only | None in the table | None |
| Ivy Bridge, Valleyview, Haswell | 7 | `i915` | L6 | `intel_extreme` has rows | `hasvk`, Vulkan | None in the table | None |
| Broadwell | 8 | `i915` | L4, when a computer is there | `intel_extreme` has rows | `hasvk` | None in the table | None |
| Cherryview | 8 | `i915` | L6 | One row. Sharing is refused: its page table gives its size in other bits | `hasvk` | None in the table | None |
| Skylake, Broxton, Gemini Lake, Kaby Lake, Coffee Lake | 9 | `i915` | L4, when a computer is there | `intel_extreme` has rows | `anv` | GuC and HuC exist; `i915` starts without GuC | None |
| **Comet Lake** | 9 | `i915` | **L4** | `intel_extreme`, tested by R5 | `anv` | The same | **Yes** |
| Ice Lake | 11 | `i915` | L4, when a computer is there | `intel_extreme` has rows for six models, and treats them as version 11 since 29 Dec 2026 (#6404) | `anv` | GuC and HuC exist; starts without GuC | None |
| Jasper Lake | 11 | `i915` | L4, when a computer is there | `intel_extreme` has rows | `anv` | The same | None |
| Elkhart Lake | 11 | `i915` | L6 | No row | `anv` | The same | None |
| Tiger Lake | 12.0 | `i915` | L4, when a computer is there | `intel_extreme` has rows | `anv` | The same | None |
| Rocket Lake | 12.0 | `i915` | L6 | No row | `anv` | The same | None |
| Alder Lake-S, Raptor Lake-S | 12.0 | `i915` | L6 | No row | `anv` | Raptor Lake-S needs GuC. Alder Lake-S loads it only for HuC | None |
| Alder Lake-P and -N, Raptor Lake-P | 12.0 | `i915` | L4 for three models, when a computer is there; the others L6 | Three rows | `anv` | Needs GuC | None |
| DG1 | 12.10 | Not decided: section 18, "Arc A on `xe`" | L6 | No row | `anv` | Needs GuC | None |
| Arc A series (DG2) | 12.55 | `xe` in R5 (the owner's choice, 31 Dec 2026); Linux takes `i915` | L6 | No row; `xe`'s own screen code, display 13 | `anv`, which calls it experimental with `xe` | Needs GuC. HuC only with `i915` | None |
| Meteor Lake, Arrow Lake | 12.70 to 12.74 | `i915` | L6 | No row | `anv` | Needs GuC; a GSC file exists | None |
| Lunar Lake | 20 | `xe` | L6 | No row; `xe`'s own screen code, display 20 | `anv`, through calls that R5 does not answer yet | Needs GuC. HuC and GSC exist | None |
| Arc B series (Battlemage) | 20 | `xe` | L6 | No row; `xe`'s own screen code, display 14.1 | The same | Needs GuC. HuC exists | None |
| Panther Lake, Wildcat Lake | 30 | `xe` | L6 | No row; `xe`'s own screen code, display 30 and 30.02 | The same | Needs GuC. HuC and GSC exist | None |
| Nova Lake | 35 | `xe`; the model NVL-P only when it is told to | L6 | No row; `xe`'s own screen code, display 35 | `anv` refuses above version 30 | Needs GuC. GSC exists | None |

- `xe` also has rows for Tiger Lake up to Arrow Lake, but takes those only when it is told to. So `i915` is the driver for them. R5 makes one exception, Arc A.
- Data-centre cards without a screen are left out of the table. `xe` knows them.
- What each family still needs before it can start is in section 18, "The families that are left".
- "L4, when a computer is there": the split of section 5 fits the family, so what is left is a start on a real computer and what that shows.

**AMD** ([#6400](https://github.com/r5-operating-system/r5os/issues/6400))

| Family | Driver | Display generation in Linux | Step | Mesa | Firmware | Test computer |
|---|---|---|---|---|---|---|
| R100 to R200 | `radeon` | Before DCE | Not taken over; the processor draws | None in Mesa 26.3.2 | In the image, MIT | None |
| R300 to R500 | `radeon` | Before DCE, AVIVO, DCE 2 | Not taken over; the processor draws | `r300`, OpenGL only | In the image, MIT | None |
| R600, R700, Evergreen, Northern Islands | `radeon` | DCE 2 to 5; Aruba DCE 6.1 | Not taken over; the processor draws | `r600`, OpenGL only | In the image | None |
| GCN 1: Tahiti, Pitcairn, Verde, Oland, Hainan | `amdgpu`; `radeon` knows them too | DCE 6; Hainan has no screen | L7 | `radv` | In the image | None |
| GCN 2: Bonaire, Hawaii, Kaveri, Kabini, Mullins | `amdgpu`; `radeon` knows them too | DCE 8 | L7 | `radv` | In the image | None |
| GCN 3 and 4: Topaz, Tonga, Fiji, Carrizo, Stoney, Polaris | `amdgpu` | DCE 10 and 11; Topaz has no screen | L7 | `radv` | In the image | None |
| Vega 10, 12 and 20 | `amdgpu` | DCE 12 | L7 | `radv` | In the image | None |
| Raven, Raven 2 | `amdgpu` | DCN 1.0, 1.01 | L7 | `radv` | In the image | None |
| **Renoir and the chips like it** (graphics 9.3) | `amdgpu` | DCN 2.1, which R5 has | **L5** | `radv` | In the image | **Yes** |
| RDNA 1: Navi 10, 12, 14 | `amdgpu` | DCN 2.0 | L7 | `radv` | In the image | None |
| RDNA 2: Navi 21 to 24, Van Gogh, Rembrandt, Raphael, Mendocino | `amdgpu` | DCN 3.0 to 3.03, 3.1, 3.15, 3.16 | L7 | `radv` | In the image | None |
| RDNA 3: Navi 31 to 33, Phoenix | `amdgpu` | DCN 3.14, 3.2, 3.21 | L7 | `radv` | In the image | None |
| RDNA 3.5: Strix, Strix Halo, Krackan | `amdgpu` | DCN 3.5, 3.51, 3.6 | L7 | `radv` | In the image, but for 11.5.4 and 11.5.6 | None |
| RDNA 4 | `amdgpu` | DCN 4.01 | L7 | `radv` | In the image | None |
| Graphics 11.7 and 12.1 | `amdgpu` | DCN 4.2 for 11.7 by its number; 12.1 is a compute card | L7 | `radv` has both | For 11.7 in the image; for 12.1 not published | None |

- For GCN 1 and 2 both drivers know the card. Linux 7.3 takes `amdgpu` unless it is told otherwise.
- `amdgpu` keeps its display part (section 6), and every row from GCN 1 on has its screen code there. `radeon_hd` has rows for older and newer cards too and stays the driver until then.
- The compute cards without a screen (Arcturus, Aldebaran and later MI cards) are left out of the table. `amdgpu` knows them.

### The trial before it

The owner, 28 Dec 2026: only a trial of this way, not one of a driver outside the kernel. It answers one thing: does Linux's `i915` run on Haiku's kernel on the Intel test computer? That computer has a Comet Lake graphics chip (`8086:9b41`). air/OS takes it by default because a Kaby Lake iMac worked; no report of a run on Comet Lake was found.

| Part | What | Passed when |
|---|---|---|
| T1 | air/OS's own published live image of 27 Dec 2026 (`linux-drm` `c3868fd`, Linux 6.18.52), started from a USB stick. R5 builds and changes nothing, and nothing is installed | The driver has the card, the desktop is on it, a 3D program runs, and the computer switches off |
| T2 | The same driver built against R5's kernel, on the Intel test computer only | The same. Asked for separately, only after T1, and only if T1 leaves a question that needs R5's kernel |

Limits: files under the GPL are run on the test computer only. They do not come into the repository, an R5 image or a download.

**One cause must be kept out of T1.** R5 froze on this computer under load because the processor's own speed control (HWP) was switched on without telling the firmware (#5614). R5 repaired that (#5626). In air/OS of 27 Dec 2026 `intel_pstates` switches it on in the same way, and no `_OSC` or `_PDC` call was found in its `intel_pstates`, `x86_acpi_cstates`, `BusManager.cpp` or `arch_cpu.cpp`. So `intel_pstates` is switched off in the boot menu ("Disable system components"). A freeze with it on says nothing about the graphics driver.

What T2 meets, read and not built:

- air/OS changed the kernel's area table, address space, cache and page headers. The published driver file does not fit R5's kernel; it has to be built against R5's headers.
- R5's shutdown hook is `r5_register_shutdown_hook()`. air/OS's driver looks for `register_shutdown_hook()` and does without it when it is missing, so the card would not be brought to rest at power off. Its power hook is missing in the same way.
- Its settings and its start marker are in `/boot/home/config/settings/kernel/drivers`, a place where R5 has no driver settings.
- `intel_extreme` must leave the card alone. air/OS's own version steps aside by itself; R5's does not.
- The desktop needs air/OS's accelerant `amdgpu_kms`. 3D programs need air/OS's Mesa, because R5's speaks R5's calls.

**Result of T1, 28 Dec 2026: passed, a short run.** Reported by the owner, with `intel_pstates` switched off: the desktop came up with a good picture, `i915_drm_…` was in `/dev/graphics`, GLTeapot showed 60 frames per second, nothing froze and the computer switched off by itself. So Linux 6.18's `i915` takes a Comet Lake card on a kernel that comes from Haiku.

What it does not show: long use (the run was under ten minutes, and the owner leaves out the test of an hour), and how fast it is. GLTeapot holds itself to the screen's rate unless that is switched off, so 60 is a limit and not a measurement. Nobody read which renderer drew it. No log was kept, because the live image writes only to memory. Long use is tested by a script in L4, on R5's own version.

T2 is left out: T1 leaves no question that needs it, and L4 runs on R5's kernel.

T1 says nothing about R5's own layer, which has no GPL file and starts on Linux 7.3. L4 tests that.

### The files under the GPL that every job needs

In `drivers/dma-buf/` six files are GPL-2.0-only; `dma-resv.c` is MIT. Two free systems have their own version. Licences read in the files, functions by name only:

| Linux | FreeBSD, `drm-kmod` | OpenBSD, `drm_linux.c` |
|---|---|---|
| `dma-fence.c`, `dma-fence-array.c`, `dma-fence-chain.c` | Files of the same names, BSD | ISC |
| `dma-buf.c`, `sync_file.c` | The same | ISC, small versions for its own files. R5 gives programs tokens; inside the driver the makers' own code for sharing stays, on FreeBSD's files |
| `dma-fence-unwrap.c` | The same, with first, next and merge | **Nothing:** an empty structure in a header. `drm_syncobj.c` calls the merge |

**FreeBSD is the first choice,** because it has all six and they belong together.

Whether they behave as Linux 7.3 expects is the main question of L1. Section 17 has what is missing by name.

Sleep on Intel is not in the table. `intel_gpu_screen` has it (section 5); beside `intel_extreme` it would need a sleep hook and a returning screen there.

Decision 4 of `docs/GPU-ARCHITECTURE.md` and the GPU part of `AGENTS.md` say that Linux's drivers are not ported. The owner opened a temporary exception for this proof on 28 Dec 2026; it is written in both files.

## 13. Risks

- **A fault in the core stops the computer.** It runs in the kernel. R5's safe mode and "one failed start, then without it" must hold before anyone outside tries it.
- **The layer promises Linux's behaviour,** also for locks, memory pressure and threads that end. Faults there are rare and hard to find. air/OS's log shows several of that kind.
- **Security.** More kernel code reads what programs send. The shell checks sizes, handles and addresses before the core sees them, and one open file has one address space.
- **Updates.** A new Linux version means: patches again, licence check again, both test computers again. Section 16 says what a machine can do of that.
- **Two ways to maintain** as long as R5's own drivers stay.

## 14. Not established

- Whether the free replacements of the GPL files behave as Linux 7.3 expects, and how many sessions it takes to bring air/OS's layer from 6.18 to 7.3.
- Whether Meteor Lake still gets its deepest sleep state without stolen memory.
- Whether something in the core still writes a display register without a display. Since L1 the screen code is not built, so only the rest of `i915` can. L4 records all writes and compares them with a list of the screen's registers.
- What the reset at the start does to a lit screen on the AMD test computer.
- How many buffers a real program has mapped at the moment of a job.
- The firmware of newer Intel chips and its licence.
- How much more of the core is never used by R5 and can be left out of the build. The screen code is out (L1).

## 15. The review of 28 Dec 2026

An outside reviewer read commit `0bd7166a77`. Each finding was checked in the source before anything was changed.

| # | Finding | Checked | What was done |
|---|---|---|---|
| 1 | `intel_extreme` takes and frees the card with app_server; no sleep hooks | **Right**, with two exceptions. R5's kernel does have a sleep hook (`r5_sleep.h`). And R5's own `intel_gart.cpp` clears only the aperture on Gen 8 and later, so the core's entries stay | One counter for the card, step L2b; sleep out of L4 |
| 2 | air/OS's empty `kernel_fpu_begin()` is unsafe | **Right**, also in R5's own `interrupts.S` | Section 6 |
| 3 | The old ring is started; PCODE is written | **Right.** PCODE only on two chip families that this split refuses | Section 5, point 5; the statement corrected |
| 4 | Cost per job; fences; waiting for what is not submitted | **Right** | A list with the job, P6, a queue in the shell |
| 5 | Interrupts, start without display, old and new generations | **Partly.** `GU_MISC`, version 12.10 and the missing lower limit: right. `intel_bios_init()` leaves by itself without a display, and `intel_vga_register()` only enters a list | P2, P3 and P5 sharper; Gen 8 up to 12.0 |
| 6 | The layer uses private kernel parts | **Right.** It does not break the rule of section 3, which is about changes to the kernel | Built with the kernel; R5's hooks |
| 7 | Sensors without a guard | **Right for AMD.** On Gen 8 and later both ways of handing in work set the function, so Intel's call is safe there; the guard costs nothing | Section 8 |
| 8 | More places go by the driver's name | **Right.** The rule for the GPU copy was here, but not in L0 | Table in section 8, L0 |
| 9 | Licence plan | **Right.** `linux/string.h` was already named in `GPU-DRIVER-CHOICE.md` | L1 larger, table in section 12 |
| 10 | Firmware, AMD64, two GPUs, the number of rows | **Right** | Sections 3, 4 and 8 |

### The second review

It read commit `821ed5a970`, R5's own code first. Checked in the same way. It found the first corrections right. Its points about this document:

| # | Finding | Checked | What was done |
|---|---|---|---|
| 2 | The GPU copy must ask for the generation, not the driver's name | **Right** | Section 8, L0 |
| 4 | `GU_MISC` is switched on and never cleared | **Right** by the source, also in Haiku | Section 5; a repair of its own |
| 6 | P5 forgot stop, sleep, wake-up and `irqs_enabled` | **Right** | Section 5, P5 |
| 7 | OpenBSD has nothing for `dma-fence-unwrap.c` | **Right.** FreeBSD has all six files under BSD | Table in section 12 |
| 8 | How the buffer list comes into the call | **Right** | Section 7 |

Findings 1, 3, 5 and 9 are about `docs/design/GPU-GFX8.md`, which says there what changed.

### The third review

It read commit `5336c22b81`, and found that this design meets the owner's four requirements. About this document:

| # | Finding | Checked | What was done |
|---|---|---|---|
| 5 | L1 asks more since the choice for 7.3; the licence of `drm_ras_nl.c` | **Both right** | L1 is 3 to 5 sessions; section 17 |
| 6 | `GU_MISC` and the 64 MiB limit in the R5 DRM library are not repaired | **Right.** This pull request changes no driver | `GU_MISC` has to be repaired before or in L2b |

Findings 1 to 4 are about `docs/design/GPU-NVIDIA.md`, finding 7 about `docs/design/GPU-GFX8.md`.

## 16. Updates, and a repository of its own

Added on 28 Dec 2026, at the owner's question. Nothing of it exists yet.

### How often

The pin follows one Linux series with long support: 7.3 (section 17). As a measure of the pace, 6.18 went from 6.18.52, which this design was read with, to 6.18.71 on 28 Dec 2026. Since 1 Nov 2026 it got 40 changes under `drivers/gpu/drm/i915` and at least 100 under `drivers/gpu/drm/amd`.

- **Proposed: one update a month,** and at once for a security fault that R5 can be reached by.
- A move to another series is a project of its own, with the audit of L1 again for what changed.

### What a machine does

| Step | By itself? |
|---|---|
| See a new version of the series, fetch it, check the signed tag and the commit | Yes |
| Licence check: a GPL file, or a file without a licence text, stops the update | Yes. Somebody looks at a doubtful file |
| Put the patches on it, if there are any (section 10) | Yes, while they apply. When one does not, it stops there and the patch is made again by hand, or in an AI session |
| Build, the check for unknown symbols, the host tests and the boundary tests of section 3 | Yes |
| Open a pull request with the list of changes for the cards R5 supports | Yes, as a draft |
| **Start both test computers, with the tests of L4** | **No.** Somebody has to do that |
| **Merge and release** | **No.** The owner decides |

A change that only touches cards or parts that R5 does not build is listed, and needs no start on hardware by itself.

### Where it lives

| A repository of its own | The R5 repository |
|---|---|
| The pin (tag and commit) and the script that fetches it | The shell and `r5_gpu.h` |
| The patches, numbered, each with its reason | `intel_extreme` and its module |
| The layer, with its notices | One reference to a fixed commit of the other repository |
| The licence check, the table of free replacements and the monthly job | The firmware table, the settings, the tests on hardware |

The core's files are fetched, not copied, as `distro/display/amd/fetch-dc.sh` does for Display Core. `docs/AOMI.md` describes the same shape for the browser engine: a repository of its own and a reference to one state of it.

**The driver is still built with R5, not apart from it.** The layer uses the inside of the kernel (section 3), so a driver from one build does not belong in another. People get a new driver with an R5 update. When a computer does not start well after it, the earlier state is in the boot menu.

### R5's own drivers

**Chosen (owner, 29 Dec 2026): when the makers' drivers work, R5 goes on with those only.** R5's own drivers are phased out and kept, so that this way stays open.

- **Per card, not all at once.** The old driver of a card goes when the new one meets the conditions in section 17 on the same computer. Until then the old one is the default.
- **Never both, and no setting to go back** (owner, 29 Dec 2026). `r5_gpu_maker.h` says per card whether the maker's driver is the default. From that moment R5's own drawing driver is off for that card. When the maker's driver does not start or stops, the processor draws, and the log and Settings, Display say why. `gpu false` turns all use of the card off.
- **Then the old drawing driver of that card leaves R5,** in a change of its own right after, and goes to the archive. There is no release in between. First the archive, then the removal.
- **On Intel that is one step.** R5's own drawing side knew one Intel card, Comet Lake `9b41`. When that card went over, all of it left `intel_extreme`.
- **No new functions** in `radeon_hd`, `intel_extreme` and `r5gpu` from now on, only repairs. The memory limit of the shell also goes into them, after it has worked on a computer. The monthly job can list Linux's repairs for the chips they drive. Taking one over stays work per repair, with the Linux trace first (`docs/HARDWARE-BRINGUP.md`).
- **What is kept,** in an archive of its own on GitHub: the last version that works, the image in which it was tested, and the documentation with its measurements. With it stands which R5 build and which version of `r5_gpu.h` it belongs to. Nobody builds an archive, so going back takes work.
- **What must not go with them:** the screen code of `intel_extreme` as long as the new driver leaves the screen to it, what `r5gpu` has that `radeon_hd` needs, and the test that compares the shell with R5's own core, until that test has something else to compare with.
- **Software drawing stays** in every case.

### Which cards it is on for

**Decided (owner, 31 Dec 2026): a maker's driver is on by default on every card that it knows.** A test on one computer says little about another card, and an owner cannot test every card. So R5 looks at each start whether the card works (`gpu-linux-core/START-CHECKS.md`), and nobody sees that. When it does not work, the processor renders.

Built on 31 Dec 2026. **Only two cards have run on a real computer:** Comet Lake GT2 (`8086:9b41`) and Barcelo (`1002:15e7`). For every other card there is at most a made-up card on a PC (section 12, `gpu-linux-core/AMD-FAMILIES.md`).

- **What the drivers know** is in `r5_gpu_cards.h`. `scripts/gpu-cards.py` writes it from the tables of `amdgpu` and `i915` themselves and from R5's two tables for the picture on Intel, and the build of the image stops when it is not the same any more. `r5_gpu_maker.h` has only the families that are off, each with its reason.
- **RDNA 3 and newer have no number in `amdgpu`.** It takes every graphics card of AMD that it has no row for and reads on the card what it is. R5 does the same, so an AMD card with a number that nobody knows is on too. An unknown Intel card is off.
- **Intel, on:** Skylake, Broxton, Gemini Lake, Kaby Lake, Coffee Lake, Comet Lake, Ice Lake, Jasper Lake, Tiger Lake and Alder Lake-P, and of those only the models that have a row in both `intel_extreme` and `intel_gart`. `intel_extreme` keeps the screen.
- **AMD, on:** every family from GCN 1 on, except those below.
- **Video** is on where the shell can check a job: on AMD VCN 2 and newer. On Intel it is on for every card that is on; `i915` says what the card can play.

**Not on:**

| Cards | Why | Until |
|---|---|---|
| Lunar Lake and Arc B | The way around seven faults in the chip is built, on the owner's choice, but it has run on no real card. One of the seven can damage memory. R5 has two guards against it and no proof that they are enough, and a check at the start does not see that fault (section 18) | A real card has shown that the way around holds, or Intel has said what the fault is; and `intel_xe` is in the image |
| The other cards of `xe`: Arc A, Panther Lake, Nova Lake | `intel_xe` is in no image | It is in the image, and one of them starts on a real computer |
| Intel from before Skylake | R5 does not build the Mesa drivers they need (`hasvk` for Broadwell), and no made-up card has started. Cherryview cannot be shared either | Both are there |
| Elkhart Lake, Rocket Lake, Alder Lake-S, Raptor Lake, Meteor Lake, Arrow Lake, and models of other families without a row | No driver of R5 shows their picture | They have a row, or Intel's screen code is on |
| DG1 | It has memory of its own, which R5's part of `i915` does not give out | That is there |
| AMD from before GCN (2012) | `radeon` is not taken over | They stay with the processor |
| The first Cyan Skillfish | Its file `cyan_skillfish_gpu_info.bin` is not published | It is |
| Arcturus and Aldebaran | Cards for computing: no screen, and nothing to render with | |

Three newer kinds of AMD card (graphics 11.5.4, 11.5.6 and 12.1) have no published firmware in the image and no number to put on a list. `amdgpu` asks for those files before it touches the screen, so such a card keeps the firmware's picture and the processor renders.

**When a card does not pass,** the picture is the firmware's from the third start on, in one size, and the processor renders until R5 or the firmware has a new version. The one or two bad starts before that can be dark: `gpu-linux-core/START-CHECKS.md`, "What a person sees in a bad start". That counts for this card only. The same disk in another computer, or another card in this one, begins again. `radeon_hd` never takes such a card, also not for the screen alone (owner, 31 Dec 2026: one way). On newer AMD cards that is what `radeon_hd` showed before too, except on `1002:15e7`. **On GCN 1 and 2 it is less:** there `radeon_hd` could change the resolution.

**Two cards in one computer:**

- Two of AMD: `amd_gpu` takes the one that the computer's firmware shows its picture on, or else the first on the bus. The other one is not used.
- **One of AMD and one of another maker: the card that shows the firmware's picture renders** (31 Dec 2026). When that is the other card, `amd_gpu` does not take the AMD card and no other driver does, so **the second card is not used**. That is the laptop with an Intel processor and a small AMD chip without a screen: Intel renders, and the processor does not have to copy every picture. `gpu_maker_core true` in the settings of `radeon_hd` still turns the AMD card on. Programs and the desktop then render on it (`r5_gpu_node.h`), and the processor copies each picture over.
- When the picture is on the AMD card, or there is no picture, or it is in the memory of no card, each card has its own driver, and programs and the desktop render on the AMD card.
- No computer with two cards has been tried.

**R5's own driver for a card** leaves only after the maker's driver has worked on that card, on a real computer. A passed start check on somebody's computer is not enough for that.

### When

The repository is made when the owner starts the proof, at L1. Not earlier: the proof may fail.

## 17. Linux 7.3 from the start, and the goal

Decided by the owner on 28 Dec 2026.

### Why 7.3

| | 6.18 | 7.3 |
|---|---|---|
| Long support until (kernel.org, 28 Dec 2026) | Dec 2028 | Oct 2028 |
| Newest AMD chips | | More, among them graphics versions 11.7 and 12.1 |
| Chips of `i915` | | Almost the same table: 8 lines differ |
| Free code made for it | air/OS's layer; OpenBSD (6.18.16) | None found. FreeBSD's newest long-term branch is 6.12 |

Starting on 7.3 saves a move later. The price: a new layer and a new core are tried at the same time, so a fault can be in either. The host tests of the layer (below) are there to tell them apart. If L2 still gets stuck on the layer, the same step is done once on 6.18, where air/OS's layer is known to work. That shows on which side the fault is; 7.3 stays the goal.

### What 7.3 asks more of the layer

Counted by a script over `i915`, `amd`, `ttm` and `scheduler` in 6.18.71 and 7.3.11.

- **Headers:** 234 names of `linux/` headers instead of 229. Nine are new, four are gone.
- **Functions of the six GPL files:** the drivers and the shared DRM files call 30 of them. By name, FreeBSD and OpenBSD together have all but three:

| Function | What it asks |
|---|---|
| `dma_fence_enable_signaling()` | A new name for `dma_fence_enable_sw_signaling()`, which both have |
| `dma_fence_check_and_signal()` | Called only by AMD's compute part (`amdkfd`) and a test, which R5 does not build |
| `dma_fence_dedup_array()` | Called only by `amdgpu`'s user queues, which R5 does not use |

- **New helpers in the header** for the lock of a fence, such as `dma_fence_lock_irqsave()`. They have to be written.
- **One new GPL file:** `dma-buf-mapping.c`, looked at in L1. `drm_ras_nl.c` and `drm_ras_nl.h` (error reports over a Linux socket) are also new, under the GPL or BSD-3-Clause by choice. R5 has no use for them and leaves them out.
- **The same names may work differently.** Between the two versions many lines changed in the memory manager, the job queue and the fences. The count above says nothing about that; L1 and the tests do.

### Whose code, and how it is changed

- FreeBSD's files (BSD) and OpenBSD's (ISC) may be taken and rewritten for 7.3. Their notices stay, and R5's changes are marked.
- What neither has, R5 writes itself, MIT.
- **Whoever writes a replacement does not open the GPL file it replaces.** The sources are the MIT drivers that call it, the two free versions and Linux's public documentation. A note with each file says what was used.

### Read again in 7.3.11

Still as described: the `no_display` road (section 5, P1), the guards on `mappable_end` (P3), what `gen11_irq_reset()` and `gen11_irq_postinstall()` touch and where the handler is asked for (P5), fences with a job on `i915` (section 7), and floating point in AMD's display code (section 6). The rest is read again in L1, before a patch is made.

### Tests of the layer

Every card will stand on this layer, so it gets tests of its own that need no card: locks, waiting and waking, memory and its limits, timers, threads that stop, fences and their order. Each runs on a PC and in QEMU, once plain and once with many threads for a longer time. A fault found later on a computer becomes a test here first.

### The goal

**The goal is every AMD and Intel card, old and new** (owner, 29 Dec 2026; [#6398](https://github.com/r5-operating-system/r5os/issues/6398) and [#6400](https://github.com/r5-operating-system/r5os/issues/6400)). In the end they all use this way, so that nobody writes a driver per card. L4 and L5 begin with one card each, L6 and L7 bring the others; section 12 has the list. It is reached per card, under these conditions:

1. On the same computer the new driver works as R5's own does: repair of a hang, the picture, and a start and a stop without a fault. Speed (section 9), sleep, and the GPU copy and page flip that `radeon_hd` has, come after that (owner, 29 Dec 2026: first that it works, then speed; Intel's does not wait for sleep). Until a card can sleep with it, the computer refuses to sleep and says why.
2. The screen then goes into the core as well, behind `R5Display.h`. So the split with `intel_extreme` (P1 to P5, L2b) is for the time between. It is still worth its work: the picture is safe while the new driver is being tried.
3. R5's own drawing code for a card goes to the archive as soon as the maker's driver is the default there (section 16, "R5's own drivers"); its screen code goes after step 2. Software drawing always stays.

It is less work per card, not none: every family is started once on a real computer. Linux's `xe`, for the newest Intel cards, is studied in section 18 (step L6). `radeon`, for the AMD cards before GCN, is not taken over (`gpu-linux-core/AMD-FAMILIES.md`, section 2). NVIDIA is a road of its own (`docs/design/GPU-NVIDIA.md`).

## 18. Linux's `xe`, and the other Intel cards

30 Dec 2026, for step L6 ([#6398](https://github.com/r5-operating-system/r5os/issues/6398)). Read in Linux 7.3.11, Mesa 26.3.2 and linux-firmware 20261224. Paths without a folder are in `drivers/gpu/drm/xe/`. **R5 has no computer with one of these cards, so nothing here says that a card works.**

### In short

`xe` fits the kit better than `i915` does. It has an address space of its own per program that it keeps itself, as `amdgpu` has, and R5's calls are already made for that. It cannot run without Intel's firmware (GuC), so a start on a real card needs more to go right than on Comet Lake. Two things stand between a driver that runs on a PC and one that may be tried on a card: a list of repairs that has no licence, and a computer.

### The eight answers

**1. Which cards.** `xe_pci.c` has a row for every Intel card from Tiger Lake on.

| Cards | What the row says | Driver in R5 |
|---|---|---|
| Tiger Lake, Rocket Lake, Alder Lake, Raptor Lake, Meteor Lake, Arrow Lake | `require_force_probe`: only when it is told to | `i915` |
| Arc A (graphics 12.55, media 12.55) | The same. Memory of its own | `xe`: R5 tells it to, for the numbers in `INTEL_DG2_IDS`. "Arc A on `xe`" below |
| DG1 (graphics 12.10) | The same. Memory of its own | None yet |
| Lunar Lake (graphics 20.04, media 20) | Taken | `xe` |
| Arc B, Battlemage (graphics 20.01 and 20.02, media 13.01) | Taken. Memory of its own | `xe` |
| Panther Lake and Wildcat Lake (graphics 30) | Taken | `xe` |
| Nova Lake S, U, H and HX (graphics 35) | Taken | `xe`, but Mesa does not know graphics 35 yet |
| Nova Lake P, and the data-centre cards Ponte Vecchio and Crescent Island | Only when it is told to | None yet |

So the two drivers never want the same card. R5's side of `i915` leaves every card with memory of its own alone, so an Arc A has one driver, too.

**2. The licences.** Read per file by `scripts/linux-core.py`; `gpu-linux-core/xe-7.3.11.tsv` has every file. All but a few of `xe`'s own files carry the MIT text. The GPL ones are the walker through a page table (`xe_pt_walk`), the trace headers, and two about sensors and parts outside the chip (`xe_vsec`, `xe_amc`). R5 has its own text for the first two and answers "not there" for the others. The shared GPL files are the same as for `i915`. One case is harder: "The list of repairs" below.

**3. What `xe` asks of the layer.** Measured by compiling it with the layer as it was: 10 of the 130 source files compiled. What was missing are small names, not large parts:

- the helpers of the preprocessor that count arguments (`COUNT_ARGS`), which most of `xe`'s tables are written with;
- names for errors, sizes and texts (`EREMCHG`, `SZ_128M`, `string_get_size()`), and searches in bitmaps;
- the state of the power management of a device, of which R5 has only "on";
- types for memory of a program that the card uses directly (`drm_gpusvm`, notifiers). R5 does not offer that, so the types are there and the calls refuse.

The shared files that `xe` needs and `i915` does not are AMD's: the job scheduler, `drm_exec.c` and `drm_suballoc.c`; the layer runs them under `amdgpu` already. New is `drm_gpuvm.c` with the way `xe` uses it.

**4. The picture.** `xe` has no screen code of its own. It builds that of `i915` (`i915/display/`) with 13 files of its own around it (`display/`), and `intel_display_device.c` has the rows: display 14.1 for Arc B, 20 for Lunar Lake, 30 and 30.02 for Panther Lake and Wildcat Lake, 35 for Nova Lake. `intel_extreme` knows none of these, so there is nobody to share the card with, and the split of section 5 does not fit. It is the way of section 6: one driver has the whole card.

- **First start: no screen code** (`CONFIG_DRM_XE_DISPLAY` off). The picture stays the one that the computer's firmware left, through the driver `framebuffer`. `xe` only draws. That does not happen by itself: without its screen code `xe` empties the table of addresses that the screen reads through, and the screen would be black. `r5_xe_picture.c` sets the picture and its place in the table aside before that, and `xe` does not start when it cannot find them. On Lunar Lake a stop of the driver resets the whole chip (`needs_flr_on_fini`), so there the picture can still go when the driver stops, or when it gives up late in the start.
- **Then `i915`'s screen code**, behind `R5Display.h`, as for the other Intel cards in step L4b. It is the same code, so that work is done once. A first look on 30 Dec 2026, without any work for it: of the 290 files with the screen code 180 pass the compiler. The rest first wants what `i915`'s screen code wants as well: panels on a DSI cable, the backlight by PWM, HDCP, and R5's own `intel_display_trace.h`. Nothing was linked. It asks for one more firmware file per chip (`i915/bmg_dmc.bin`, `xe2lpd_dmc.bin`, `xe3lpd_dmc.bin`, `xe3lpd_3002_dmc.bin`, `xe3p_lpd_dmc.bin`).

**5. The firmware** (`xe_uc_fw.c`). Without GuC `xe` does not start: jobs go to the card through it.

| Card | GuC, needed | HuC, for video | GSC, for protected content |
|---|---|---|---|
| Arc A | `i915/dg2_guc_70.bin` | None with `xe` | None |
| Lunar Lake | `xe/lnl_guc_70.bin` | `xe/lnl_huc.bin` | `xe/lnl_gsc_1.bin` |
| Arc B | `xe/bmg_guc_70.bin` | `xe/bmg_huc.bin` | None |
| Panther Lake, Wildcat Lake | `xe/ptl_guc_70.bin` | `xe/ptl_huc.bin` | `xe/ptl_gsc_1.bin` |
| Nova Lake | `xe/nvl_guc_70.bin` | None in the table | `xe/nvl_gsc_1.bin` |

All of them are in the package `r5_intel_gpu_firmware` of the regular image already (`distro/gpu-firmware/firmware.tsv`), under `LICENSE.xe`, and under `LICENSE.i915` for the one of Arc A. Both allow passing them on unchanged. GSC needs another driver of Linux (`mei`) for films with protection, which R5 leaves out. On Lunar Lake its file has to be there all the same: without it `xe` does not start.

**6. Mesa and R5's interface.** `anv` speaks to `xe` with other calls than to `i915`: `src/intel/vulkan/xe/`, `src/intel/common/xe/` and `src/intel/dev/xe/` in Mesa. It asks what the card is (`DEVICE_QUERY`), makes buffers, makes an address space and says itself what goes where (`VM_BIND`), makes queues and gives them jobs (`EXEC`) that wait for sync objects and set them.

**R5's interface follows `xe` and not `i915` here, and that needed no new call.** `VA_MAP` and `VA_CLEAR` are what `VM_BIND` does, and the shell already works that way for `amdgpu`. The road of `i915` in the shell, a list of buffers with every job, exists because `i915` has no such call. Taking it for `xe` would mean that every job hands over all addresses again, for nothing. The names of Linux's calls stay outside R5.

What was made in step L6d ("The road for Mesa" below):

| Part | What |
|---|---|
| `r5_gpu.h`, the Intel block | Numbers for the new chips; the table of memory types that goes with them (PAT index, which `VA_MAP` has to carry per mapping); the topology with more subslices and with masks for geometry and compute; how much memory of its own the card has and how much of that the processor can see; the hardware's own table of facts (hwconfig), which `anv` reads for these chips |
| The R5 DRM library | A front end that answers `xe`'s calls, `r5_translate_xe.c`, beside the one for `i915` |
| Mesa | Its present path chosen by the name `xe` that the driver gives, with one small patch, `haiku-anv-xe.patch` |

Answers that are "no", because `anv` then turns the feature off: memory of a program (`MAP_USERPTR`), counters (`OBSERVATION`), protected content (PXP). `anv` runs with only the engine for drawing: read in its code, it then has one kind of queue and needs no second one beside it.

**7. Which computers.** None. The first needs one with Lunar Lake or Panther Lake, or a desktop computer with an Arc A or Arc B card.

**8. The older chips.** Below.

### The list of repairs

Every chip has faults that a driver has to work around. For `xe` the list is in two files, `xe_wa_oob.rules` and `xe_device_wa_oob.rules`, and a small program turns them into code when Linux is built. The program is MIT. **The two lists have no licence text**, so Linux's `COPYING` puts them under the GPL, and R5 does not use them or open them.

R5 has its own two lists (`distro/graphics/linux-layer/xe/`). The names come from the MIT files that ask for them, 54 of them. For which chips each one is meant comes from free sources: the same repair in `i915`, Mesa's list (`mesa_defs.json`), or a comment beside the question.

| | |
|---|---|
| The chips are known from a free source | 23, and 16010904313 for version 12 |
| On for all new chips because it does no harm there, only costs speed or power | 5, and 16010904313 for version 20 |
| Off, because Lunar Lake and Arc B do not have it, or R5 never does what it is for | 13 |
| **Open: off, and marked so in the file** | 10. R5 goes around six of them, see below; the other four it does not reach |

**No real card is on by default while a repair is open for it** or while the way around it has not been tested. On a PC it makes no difference.

**What was looked at on 30 Dec 2026** for the 29 that were open then:

- **Intel's public manuals** end at Alchemist (graphics 12.55). There is none for Lunar Lake or Arc B. Intel wrote so in its own forum in December 2026, and its [list of manuals](https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html) says the same.
- **Mesa 26.3.2** and its `mesa_defs.json` have none of the 29 numbers. Mesa did settle one by what it does: from version 20 on it leaves out the spare page (22014953428).
- **`i915`** names one with its chip (1508761755), and does the work of two others on all chips of version 12, without their number (1607983814 and 16010904313).
- **Intel's own test programs** ([IGT](https://gitlab.freedesktop.org/drm/igt-gpu-tools), MIT, commit `62d92e8bc02e`) name two. One is only for counters. The other is 14026539277: a chip with that fault uses memory type 19, which version 20 and 30 do not have.
- **`xe`'s own MIT files** settled most of the others: a comment beside the code, a table that lacks the function, or code that R5 never reaches.
- **Intel's compute driver, media driver, `gmmlib` and compiler** were read on 31 Dec 2026, not only searched: `intel/compute-runtime` at `c2f99e23fcce`, `intel/media-driver` at `e3c1faa5148e`, `intel/gmmlib` at `9bb7b2c24ce5`, `intel/intel-graphics-compiler` at `0893000ab539`, all MIT. None of the twelve numbers is in them, with or without a prefix, also not in a comment. They do name about 120 other faults. What they say without a number settled one of the twelve (16029897822, below).
- **Intel's notes with its firmware** (the history of `linux-firmware`, all commits for `i915` and `xe` since June 2023) say only which version came when. `LICENSE.xe` and `WHENCE` say nothing about faults either.
- **The free headers of GuC's interface** (`abi/guc_klvs_abi.h`, `xe_guc_fwif.h`, MIT) give each request a name and a number, and no chip.

**The twelve, sorted by what R5 can reach** (31 Dec 2026). R5 gives a program one queue on the engine that renders. It uses no video engine, no compute engine and no memory that comes in by a page fault. The card does sleep: `xe` lets GuC do that as soon as nobody renders. The firmware of today (GuC 70.83.0) knows all of these requests. The last column is what may happen on a chip that has the fault and does not get the repair. It is drawn from the names and from the code around them, not seen.

*Not on these chips:*

| Repair | Why |
|---|---|
| 16029897822 | It is about a token of 64 bits that a job waits for. Intel's compute driver has that from version 35 on only (`availableSemaphore64` in `caps_xe3p.h`; off for Lunar Lake and Arc B). Its media driver has the old command under the new name for version 20, and in `xe`'s list for version 20 the token is one word. Off for good, and no longer open |

*R5 does not come there today:*

| Repair | What it is for | When R5 would come there |
|---|---|---|
| 16022287689 | No stop in the middle of a thread for jobs of the compute engine | When a program gets the compute engine. Then wrong results in computations. Intel's compute driver does stop in the middle of a thread on both chips, so the case is real there |
| 16026007364 | A register of the video side after sleep | When R5 has video on these cards. Then video may stop after the card slept |
| 16023683509 | Registers that are lost in MC6. In `xe` that is the sleep of the video half (`MTL_MEDIA_MC6`, `gt1-mc`), not of the whole chip, as this document said before | The same as the one above |
| 18024947630 | GuC looks itself whether a queue of page faults has moved | When R5 gives a program memory that comes in by a page fault (`FAULT_MODE`). A program with a wrong address may reach it today; then its job is ended by the clock instead of at once, and no other program notices |

*R5 does come there:*

| Repair | When | What it can do to a person | How R5 goes around it, without knowing the chip |
|---|---|---|---|
| **22022079272** | Every time a program gives memory back | **Damaged memory.** The card still uses an old address, so a job writes in memory that is somebody else's by now: a wrong picture, a program that stops, or a wrong file if it was about to be written | Never ask GuC to forget a range, always all addresses (`has_range_tlb_inval` off, a road that `xe` has for its older chips). And the engine forgets them itself before each job |
| 14022866841 | GuC writes to a part of the chip that sleeps | A hang: a write gets lost, and what it was for does not happen | The card does not sleep, see below |
| 13011645652 | The card wakes up and register `0xb04` is wrong | A wrong picture or a hang, after a pause without rendering | The same |
| 14020001231 | The card goes to sleep and an interrupt of Intel's own measuring comes | A hang on the way to sleep. R5 never turns that measuring on, so it is the least likely one | The same |
| 14022293748, 22019794406 | A job hangs, and another one shortly after it | A hang of the whole card instead of one program. `xe` then resets the whole renderer; programs that had a job running lose it. If that fails, software rendering or a restart | GuC may not reset one engine (`GLOBAL_POLICY_DISABLE_ENGINE_RESET`); `xe` resets the whole renderer each time |
| 16010904313 | A job goes on after another one had its turn | A hang that is seen too late, or a long job that is ended although it did nothing wrong. No damage. The repair writes only the lower half of the clock, and version 20 has a clock of 64 bits: probably it is not meant for these chips; not proven | It is on. It reads back what the card has just read itself, which does no harm on a good chip |

**The safe way around the seven, built on 31 Dec 2026 (the owner's choice).** Only for graphics 20.x, so Lunar Lake and Arc B; an Arc A keeps ranges, sleep and resets of one engine. The switch is `r5_xe_is_safe_way()` in `linux-layer/xe/r5_xe_safe.h`. Linux's files are unchanged. **None of it has run on a real card.** Why it covers each fault, from the code, and what the code cannot prove:

*22022079272, the one that can damage memory.*

- **What the fault is, nobody says.** `xe` asks GuC for the repair by a name, `REMAP_RANGED_TLB_INV` (`xe_guc_ads.c`), and that is all there is. R5 reads it as: a request to forget a range goes wrong.
- **First guard: no such request.** All requests for the addresses of programs go through `send_tlb_inval_ppgtt()` in `xe_guc_tlb_inval.c`. With `has_range_tlb_inval` off it asks for all addresses and names no range. R5 turns that off for each half of the card before the first request (`r5_xe_guc_tlb_inval.c`). The requests for the card's own table never had a range.
- **Second guard, without GuC.** The commands in front of every job of a program tell the engine to forget all addresses (`PIPE_CONTROL_TLB_INVALIDATE`, through `batch_invalidate_tlb`, set in `r5_xe.c`). So a job that starts after memory was given back cannot use an old address, even if GuC forgot nothing. A job that was running at that moment holds on to its memory until it is done.
- **Not proven:** that the reading of the name is right; that GuC makes no request for a range by itself; and that these chips do "all addresses" well when it is asked in this way. The free headers have that request, but on version 20 Linux always names a range. The second guard does not depend on the first two.
- **Left as in Linux, on every card of `xe`:** when GuC does not answer such a request in time, `xe` gives the memory free all the same (`xe_tlb_inval_fence_timeout()`). Then only the second guard is there.
- **So the cover is likely, and not certain. The cards stay off.**

*14022866841, 13011645652 and 14020001231, about sleep.* All three need a part of the card that goes to sleep or wakes up.

- After each load of GuC, so at the start and after a reset, R5 takes sleep back from it and clears the two registers for it (`r5_xe_guc_rc.c`), as `xe` itself does on Ponte Vecchio. When that letter cannot be sent, the start fails and the processor renders. The register for sleep in parts always gets 0 (`r5_xe_gt_idle.c`, the only file of `xe` that writes these registers). Both halves of the card get this.
- **Not proven:** that GuC and the computer's own firmware obey; no answer comes to that letter. Between the first load of GuC and that letter the card may sleep for moments when `xe` does not hold it awake. And a computer that sleeps is not covered: `intel_xe` takes no part in that yet.
- 14020001231 also needs a measuring mode of Intel that R5 never turns on.

*14022293748 and 22019794406, two resets of the engine that renders, soon after each other.*

- GuC reads in its settings that it may not reset one engine (`r5_xe_guc_ads.c`), at every load. When a job hangs, `xe` asks GuC to take it off the engine, hears nothing for 5 seconds, and resets that whole half of the card. The driver itself never resets one engine on these cards.
- **Who only waits keeps its queue.** A job that hangs keeps its engine until the reset, so the jobs behind it are too late as well. In `xe` the handler for late jobs and the reset stand in one row. A queue whose turn came between the hang and the reset was banned there and lost, although its job had never begun. Now it waits for the reset, which gives its jobs to the card again (`job_timed_out()` in `r5_xe_guc_submit.c`). A job that waits through three resets is given up, as in Linux.
- **A job that had begun cannot begin again.** Its program loses its queue, but is told that it was innocent. Guilty is the job whose own time was up, or that GuC named. When a reset comes before the time of the job that hangs is up, that one is called innocent, too: nothing says then who it was.
- The name of that setting speaks of a job that does not stop. It may not cover a wrong address of a program. So when GuC says that it did reset an engine, R5 resets the whole half right after it (`r5_xe_guc_submit.c`).
- **Not proven:** that GuC obeys the setting, and that it cannot reset an engine twice before the driver has heard of the first time. What is left then is a hang and not damage: if the full reset fails, the card counts as lost and the processor renders.

*16010904313, the clock.* The card reads its saved clock again at each start of a context, on every engine but the one for protected films (`xe_wa_oob.rules`). `xe` looks only at the lower half to see how long a job ran, and that is the half that is read again. **Not proven:** that version 20 has the fault. A very rare side effect: when the lower half runs over at that very moment, the whole clock jumps by about 223 seconds. The check for a hang does not see that, because it takes the difference of the lower halves.

**What it costs.**

| | In theory | On the made-up card |
|---|---|---|
| All addresses, each time | After memory is given back, every program looks its addresses up again in memory, not only the one that gave it back. The engine also does so before each job | In the run with six programs and an app_server: 74 requests on Lunar Lake and 60 on Arc B, none for a range, and 982 and 1139 jobs that forgot first. No time: the card has nothing to forget |
| No sleep | More power when nobody renders, on a laptop less time on the battery, and more heat | Nothing can be measured |
| The whole renderer after a hang | **Everything on that engine stands still for up to 10 seconds**, from the begin of the hang. With a reset of one engine that is about 0.65 seconds as soon as another program wants the engine (640 ms, `DRM_XE_PREEMPT_TIMEOUT`), and 5 seconds when nobody does. Any program whose job had begun, on any engine of that half, loses its queue. Jobs that had not begun are done after the reset | A job that hangs ends after 10.0 seconds. With the safe way switched off that is 5.0 on the same card, and 5.0 on the made-up Arc A. A program that wanted the engine one second after the hang began got it after 9.0 seconds, and kept its queue. After a wrong address the reset comes at once: the program heard of it after 12 to 16 ms, and after 6 ms the old way |
| The clock | Three reads of memory at each start of a context | Seen at each start; no time was measured |

The made-up card has no table of recent addresses, no sleep and no real speed. It shows that the driver keeps to the safe way, not that the way is safe or how slow it is. It calls it a fault when the driver asks for a range, lets the card sleep, resets a part of it, or starts a job of a program without forgetting first. With the safe way switched off in a copy, it reported a range, sleep, jobs that had not forgotten, a missing setting for the resets, and a clock that was not read again. A reset of one part did not happen there either: only GuC would do that, and it does not run here.

**What a hang does to the desktop.** From the code of `app_server`, not run on such a card. It waits up to 15 seconds for the card (`kRunFenceLimit`, `kFenceLimit`), so one hang is a picture that stands still for up to 10 seconds, and then it goes on. If its own job had begun at the reset, it loses its queue. It then starts again on the card, once (`_RebuildShared()` in `Compositor.cpp`). After a second loss the processor renders the desktop until the next start of `app_server`. Two hangs in a row, or a wait of more than 15 seconds, count as a loss as well. So one program that hangs does not take the desktop with it, but one that does it again and again takes it off the card.

**A proposal, not built: a shorter wait for GuC.** The 10 seconds are two times five. The first five are the time that a job may have the engine (`job_timeout_ms`). They stay: shorter would end jobs that are only slow. The second five `xe` waits for GuC to take the job off. That job has been given up by then, so a shorter wait does not end a slow job that would have lived. A job that lets go when it is asked is off within 640 ms. One second would bring the 10 seconds down to 6, and what the others wait after the first five from 5 to 1. The price: a job that would have let go between the first and the fifth second now costs a full reset, and with it the queues of the others whose jobs had begun. How long GuC needs on a real card is not known, so this is better decided after the first one.

An answer from Intel, or a free list, would give the costs back.

**Turning them all on is no way out.** GuC has an error for a request that it finds wrong, and then the card does not start.

**Ways to close them for good.** A manual from Intel for these chips; a question to Intel, who could also put its MIT line on two files where it seems to be forgotten; or somebody who writes down only the numbers and the chips from the list, which is a question of licence. All of these are the owner's choice. On 31 Dec 2026 the owner chose not to ask Intel yet, so nothing has been sent.

### Arc A on `xe`

31 Dec 2026. Linux gives an Arc A card to `i915`. **R5 gives it to `xe`: the owner's choice**, because then one driver has both series of Arc cards, and one driver is easier to keep. `xe` in the shell also had memory on the card already, and the shell's side of `i915` has not. Nothing was found that makes it impossible or unsafe. **It runs on a made-up card on a PC. No real Arc A has run it, and it is off, like all of `intel_xe`.**

R5 takes the numbers of the cards that people buy, for desktop computers and laptops (`INTEL_DG2_IDS`), not those for servers with the same chip (`INTEL_ATS_M_IDS`).

**What Linux and Mesa say about it, and what is given up:**

| | What it means for a person |
|---|---|
| `xe` takes the chip only when it is told to (`require_force_probe`), and says then that it is "not officially supported" in this version | Intel does not promise that it works. A fault that only this pair has is found later, or not at all. R5 has to test more itself |
| Mesa writes "Support for this platform is experimental with Xe KMD, bug reports may be ignored" for every chip before version 20 (`intel_device_info.c`) | The same, for Vulkan |
| No HuC: `xe` has no file for it for this chip (`xe_uc_fw.c`) | Some ways to make video files need it. R5 has no video on these cards yet. When it comes, that part has to be looked at again |
| `xe` lacks six repairs that `i915` has for this chip | R5 has five of them now, below |
| A repair for stopping an engine (22011802037) is in `xe` for its GuC half only, with a remark that more is to be done | A reset after a hang may fail more often; then the whole renderer is reset |
| Mesa cannot turn one shortcut for depth off for a single job (`genX_cmd_draw.c`); it goes around it, or takes the slower way | Some speed |
| No way to hand Mesa memory that the processor caches and the card does not look at | Some speed |

**The repairs for 12.55.** Linux's tables of registers for `xe` (`xe_wa.c`, `xe_tuning.c`, `xe_reg_whitelist.c`, MIT) have nearly all that `i915` has for this chip. Those that ask a question in the code come from R5's own list. The ones that are open there for Lunar Lake and Arc B are nowhere in `i915`, which is what Linux runs on an Arc A. So **no repair that we know of is open for Arc A**; whether Linux's own list has one that only `xe` does, R5 cannot see. Six were in `i915` only:

| Repair | What it does | Free source, all MIT | In R5 |
|---|---|---|---|
| 14010648519 | A bit in the register of the cache between memory and renderer | `i915/gt/intel_workarounds.c` | `r5_xe_wa.c` |
| 16018031267, 16018063123 | The engine that copies takes turns in another way, and does one tiny copy each time that a context starts | `i915/gt/intel_workarounds.c`, `intel_lrc.c` | `r5_xe_wa.c`, `r5_xe_lrc.c` |
| 16014892111 | A water mark for rendering, set each time that a context starts | `i915/gt/intel_lrc.c` | `r5_xe_lrc.c` |
| 16013000631, only for the chip G11 | Forget the cache of programs each time that a context starts | `i915/gt/intel_lrc.c` | `r5_xe_lrc.c` |
| 22011100796 | Reset the engines one by one before the whole renderer is reset | `i915/gt/intel_reset.c` | `r5_xe_gt.c` |
| 14022698537 | Lets the card go to a deeper sleep (G8) with some processors | `i915/i915_driver.c` | **Not taken.** It saves power when nobody renders, and does nothing else. The card may use more power at rest |

Two differences from `i915` are left. `i915` also stops the video part that two engines share before a reset; R5 has no video there. And the first context, with which `xe` starts the engine that copies, has no addresses, so it goes without the tiny copy.

**What R5's side needed beside those:**

- **Pieces of 64 KB.** This chip gives out its own memory in pieces of that size, and the picture of the firmware need not begin or end on one. R5 keeps the whole pieces, and does not start `xe` when the picture lies in another way.
- **Other numbers for types of memory, a clock of 36 bits, and units that are counted per eight.** The R5 DRM library passes on what the kernel says; it refuses the flag "do not compress" as Linux does before version 20.

- **A spare page behind empty addresses.** Mesa counts on it before version 20, and asks for it when it makes its address space. Without it Vulkan would not have started. A wrong write of a program goes nowhere then, and its job goes on; from version 20 on such a job ends.

**The made-up Arc A** has one GT with eight engines, 1 GB of its own, and tables with pieces of 64 KB. All nine runs of the made-up Arc B pass on it, as the chip G10, and once by hand as G11. It checks that own memory is never mapped in smaller pieces, that five of the repairs above reach it, and that the tiny copy lands in its own place. It cannot show whether the repairs help, nor speed, sleep, the fan, or what Intel's firmware does.

**DG1 is left out.** It is the one before Arc A, and few were sold, nearly all inside laptops and finished computers. `xe` would need other repairs there that only `i915` has: 16011227922 (addresses of 47 bits), 2207587034 (forgetting addresses), 22010465259 and 14012197797. It has no pieces of 64 KB and no compression by the hardware, so the made-up Arc A says nothing about it. It needs work of its own, when somebody has one.

### The road for Mesa

Step L6d, 30 Dec 2026. `anv` finds the driver's name `xe` and asks what it asks Linux's `xe`; `r5_translate_xe.c` in the R5 DRM library turns each question into R5's own calls. **Mesa itself has not run on it.** What ran is a program with `anv`'s calls, through the real library, R5's shell and the real `xe`, on the made-up cards.

| `anv` asks | R5 does |
|---|---|
| `DEVICE_QUERY` | Answers from the block `r5_gpu_intel_xe_info` of `GET_INFO`: the version that the card gives itself, the masks of its parts, the version of GuC, the memory, and Intel's table of facts, which the card gives and R5 passes on unread |
| `VM_CREATE`, `EXEC_QUEUE_CREATE` | A file of R5 has one address space and one queue of jobs. So there is one VM, and all queues of a program are the same one behind it |
| `VM_BIND` | `VA_REPLACE`, `VA_CLEAR` and `VA_UNMAP`, one by one. It waits first for what has to be waited for, and signals when it is done; the kernel lets every later job wait for the change |
| `EXEC` | `CS_SUBMIT` with one address. More than 8 things to wait for or to signal go around it, because one call takes 8 |
| Is my queue still alive? | The fence page, without a call to the kernel. Only when that says "gone" the kernel is asked |

**Three additions to R5's interface**, none of them a new call (`docs/GPU-ARCHITECTURE.md`): a mapping can name its type of memory (`R5_GPU_VA_MEMORY_TYPE`), because these cards take from it how they keep and compress the memory; a buffer can say that no program looks into it (`R5_GPU_BO_NO_CPU`), so all of the card's memory can be used and not only the part that the processor sees; and `VA_UNMAP` can take a buffer away from every address it has.

**What Mesa does without on these cards:**

- **More than one engine.** Drawing, computing and copying all go to the engine for drawing, one after the other.
- **Sparse resources through the kernel.** `anv` would give each page an address of its own, and R5's kernel keeps a few per buffer. The patch lets `anv` use the card's own table for it, as it does on `i915`.
- **Memory of the program itself as a buffer, counters, protected content, and a list of page faults.**

A buffer in the memory that the processor does not see was tried on 31 Dec 2026, on a made-up Arc B of which it sees a quarter.

**Before anybody turns `intel_xe` on,** the libdrm and Mesa of the image have to be built again with this. The ones of today do not know these cards.

### The families that are left

What `i915` needs for each, read in `i915_pci.c`, `gt/` and `gt/uc/intel_uc.c` of Linux. "Shell" is R5's side, `linux-layer/i915/`.

| Family | Its own memory of addresses per program | How jobs reach it | What is missing in R5 |
|---|---|---|---|
| Graphics 2 to 4, and 5 | None | Ring | Linux's AGP code, which R5 left out (`intel_ggtt_gmch.c`). **All programs share one address space, so R5 could not keep them apart.** Mesa has only OpenGL there, and none for graphics 2 |
| Sandy Bridge, Ivy Bridge, Haswell, Valleyview (6 and 7) | Not of its own in Linux's setting (`INTEL_PPGTT_ALIASING`) | Ring | The same question of keeping programs apart. `crocus` for 6, `hasvk` for 7; neither is built |
| Broadwell, Cherryview (8) | Yes, 48 and 32 bits | Execlists | `hasvk`, which is not built; for Cherryview also the sharing of the card |
| Ice Lake, Elkhart Lake (11) | Yes; 36 bits for Elkhart Lake | Execlists | Elkhart Lake and the Ice Lake models without a row: nothing shows their picture. Step L4b solves it |
| Rocket Lake, Alder Lake, Raptor Lake (12.0) | Yes | Execlists for Rocket Lake and Alder Lake-S; GuC for the others | The screen, as for Elkhart Lake. The start with GuC runs on a made-up Alder Lake-P since 31 Dec 2026 |
| DG1 (12.10) | Yes | GuC | Memory on the card: the shell's `i915` side makes every buffer in the computer's memory. Arc A has that problem no longer, because it goes through `xe` ("Arc A on `xe`" above) |
| Meteor Lake, Arrow Lake (12.70 to 12.74) | Yes | GuC, one for each GT | The screen from L4b. The start, and jobs on both GTs, run on a made-up Meteor Lake since 31 Dec 2026. Arrow Lake has the same row in `i915_pci.c` and was not tried by itself |

Not looked up yet: every register that differs per old family, and what `crocus`, `hasvk` and `i915g` ask of R5's calls beyond the above.

**For graphics 2 to 7 the advice is to leave them with software drawing** until somebody has a reason and a computer: without an address space per program one program can read another's pictures.

### The steps, in order

| Step | What | Passed when |
|---|---|---|
| L6a, done on 30 Dec 2026 | The layer gets what `xe` misses; `xe` compiles and links against Haiku's kernel, without its screen code | No GPL file, no unknown symbol, and `i915` and `amdgpu` still pass their tests |
| L6b, done on 30 Dec 2026 | `xe` starts in a program on a PC, on a made-up Lunar Lake card: one job, a stop, and a clean "no" when a part does not answer. Then a made-up Arc B card | The test says so, also with the check of the memory |
| L6c, done on 30 Dec 2026 | `xe` under the shell, in an add-on of its own, `intel_xe`, off by default. Not in the one for `i915`: both cores have Intel's screen code, with the same names, so they cannot be in one file. It links against Haiku's kernel | The shell's own tests on the made-up cards |
| L6d, the library done on 30 Dec 2026; Mesa compiled, not run | The Intel block, `r5_translate_xe.c`, and `anv` on it | `anv`'s calls get their answers on the made-up card. Open: `anv` itself, which needs new packages of libdrm and Mesa. Drawing needs a real card |
| L6e, the way around built on 31 Dec 2026 | The open repairs are closed, or R5 goes around them | On a PC: the made-up card sees no step off the safe way. Then a real card |
| L6f | The first real card, the picture left to the firmware | The desktop is drawn by the card, for five minutes, and the computer switches off normally |
| L6g | `i915`'s screen code for these chips, after L4b | As L4b |
| L6h, on a PC done for Alder Lake-P, Meteor Lake and Arc A on 31 Dec 2026 | The families of `i915` that are left, newest first: GuC on Alder Lake and Raptor Lake, then Meteor Lake and Arrow Lake, then Arc A with its own memory, through `xe`, then Ice Lake and 8 | On a PC: the shell's own tests on a made-up card. Then each starts on a real computer |

L6f, L6g and the last part of L6h need a computer that R5 does not have. The roads around the seven repairs that R5 can reach (L6e) are built; whether they hold only a card can show. What a PC can show of Ice Lake and version 8 is not done.

**The made-up cards of L6b** (`scripts/test-linux-xe.sh`, `scripts/linux-layer-test/xe_card.c`). They answer the letters that `xe` writes to the small processors of the chip, and read the commands of a job through the page tables that `xe` wrote. Per card there are eight runs, and Arc A and Arc B have one more: a whole one, a computer that goes off, two under R5's shell, one with R5's library for Mesa, three with a part that does not answer, and for the cards with memory of their own one where the processor sees a quarter of it. In the whole run 40 jobs wait for each other and count, one job never ends, one writes where its program has nothing, and one is still running when its program goes. Under the shell six programs and an app_server use the card at the same time, with the programs that `i915` is tested with: they share buffers, hang and end in the middle, and in the last run the card stops answering while they use it. They say nothing about caches, power, speed or faults of the chip, and Intel's firmware does not run in them.

**A card that is lost under `xe`** gave a read of freed memory once, on 30 Dec 2026. The causes were found on 31 Dec: a queue that ran again while it was being stopped, and a work queue in R5's layer that was freed too early. `CHANGELOG.md` has both.

**The made-up cards of L6h** (`scripts/test-linux-i915.sh` with `FIRMWARE`, `scripts/linux-layer-test/xe_card_i915.c`). They are the cards of L6b with the registers and letters that `i915` uses: an Alder Lake-P, and a Meteor Lake with its engines for video on a second GT. Both go through what the Comet Lake card goes through: programs of all kinds, jobs that hang, a card that is lost, wrong or missing firmware, and jobs for video.

What R5's side (`linux-layer/i915/`) needed for Meteor Lake:

- **Two GTs.** The interrupts of both are set up, the card counts as lost when either is, and the state of the HuC is read where the video engines are.
- **The memory that the firmware set apart.** The first picture is in it. On older chips `i915` hears that there is none; on Meteor Lake it asks the card itself. R5 takes all of it before `i915` uses any.
- **No GSC**, the third small processor. It is for protected video, and only a reset of the whole card stops it, which would take the screen along. Without it the video side does not sleep as deep. The HuC then does all video but the protected kind.

What only a real card can show, beside pictures, speed and the faults of the chips:

- **The screen's side of the interrupt.** R5's driver of the screen owns the first register of it, and `intel_extreme` does not know a card with two GTs.
- **Intel's firmware itself.** The made-up card checks which files are asked for and answers the letters. It runs none of it.
- **How long a hang takes.** About 12 seconds on the made-up cards: R5 ends a job that ran longer than 10 seconds, and looks once a second. With GuC it ends the whole context (`intel_context_ban()`), not only the job. `i915_request_cancel()` switches the context on again after it waited, also when GuC reset the same job meanwhile, and then the job behind it ran.
- **Whose job it was when the card is lost.** With GuC `i915` does not know, so every program hears that it was not the one.

**Mesa on Meteor Lake is not done.** The R5 DRM library (`r5_translate_i915.c`) still says "no" to three things that exist from version 12.70 on: a type of memory per buffer (`SET_PAT`), which parts are for geometry (`GEOMETRY_SUBSLICES`), and Intel's table of facts (`HWCONFIG_BLOB`). What `anv` does without them was not looked up. Alder Lake is asked like Tiger Lake. Mesa ran on neither.

**These families are off in `r5_gpu_maker.h`**, so none starts with it by itself.
