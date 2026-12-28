<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# A Linux graphics core inside an R5 driver

Technical design, 28 Dec 2026. It answers the two questions that `docs/design/GPU-DRIVER-CHOICE.md` left open: who drives the screen, and how R5's own parts talk to such a driver. Nothing in it is built or started. "Read" means read in the source; "not established" means that nobody has checked it.

Sources: Linux 6.18.52 as in `airos-works/linux-drm` (`c3868fd`), and R5 at the commit of this document. Paths without a prefix are R5's; `i915/` and `amdgpu/` stand for `drivers/gpu/drm/i915/` and `drivers/gpu/drm/amd/amdgpu/`.

## 1. What was asked

The owner, 28 Dec 2026:

- As little work per graphics card as possible, without borrowing computers.
- No licence that spoils R5.
- **It stays native.** Nothing of Linux may be visible outside the driver.
- The code that knows the card may be a one-to-one copy, as long as everything around it is R5's.

The last two are requirements here, not wishes. The word used below:

- **Core:** the MIT files of Linux's `i915` or `amdgpu`, and the shared DRM files they need.
- **Layer:** the kernel calls the core expects, made from Haiku kernel calls.
- **Shell:** R5's own driver code around it: the device node, the R5 calls, the settings, the log.

## 2. Answers in short

| Question | Answer |
|---|---|
| Can `i915` leave the screen alone? | **Yes, by its source.** It has a state "this chip has no display", and then skips its display code. Four things are still shared with R5's screen driver and need a rule each (section 5). |
| Can `amdgpu` leave the screen alone? | **It can be built without its display part,** but R5's screen code then needs services that only the owner of the card can give, and R5's screen code knows one AMD display generation. For new AMD cards that is the wrong split (section 6). |
| Can the compositor and the sensors stay as they are? | **Almost.** The shell answers R5's own calls. Three places in R5 recognise a card by the driver's name and must ask for the vendor instead (section 8). |
| Does anything of Linux come out of the driver? | No. An earlier idea, that the R5 DRM library hands Linux's calls on, is dropped. |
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
| The only calls are those of `r5_gpu.h`. A DRM call number is refused | Host test that sends DRM numbers |
| No program, library or other driver includes a header of the core or the layer | A policy check in `scripts/check-pr-policy.py` |
| The add-on exports only the driver hooks and its one module | A check of the symbol table after the link |
| Settings are R5's: `gpu false` and the like. Linux's module parameters are set in the shell's source, never read from a file | Review |
| Log lines start with the R5 driver's name. The core's own messages come out only with `gpu_debug true` | Review |
| The kernel gets no change that only the layer needs | Review |
| R5 starts and draws without the add-on: with R5's own driver, or in software | Test in QEMU, with and without the package |

Register names inside the core are the card's own, from its maker. R5's drivers use the same registers.

### Changes to the core

The files are pinned to one Linux version and fetched by a script, as `fetch-dc.sh` does for Display Core. The changes R5 needs are a **numbered list of small patches**, each with its reason. The build fails when a patch no longer applies. The list as far as this study found it is in section 10.

## 4. What the screen side is today

| | Intel | AMD |
|---|---|---|
| Kernel | `intel_extreme`: PCI, registers, the global page table (through `agp_gart` and `intel_gart`), the interrupt | `radeon_hd`: PCI, registers, video memory, the PSP firmware start, the interrupt ring |
| Setting the picture | The accelerant, beside app_server, for 153 device rows up to Alder Lake | Display Core beside the accelerant (`docs/DISPLAY-CORE.md`), built for DCN 2.1 only; older cards through Haiku's code |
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
- Rule: `intel_extreme` tells the core which range belongs to the screen. The core reserves it before it hands out anything, at the place where Linux does the same for a guest in a virtual machine (`intel_vgt_balloon()`, called before the error-capture page is chosen). Patch P3.
- Simple split: **the whole CPU aperture stays R5's, the core gets the rest.** The core then has no CPU-visible window. Error capture has a path for that; mapping through the aperture is refused, and R5 has no call for it.
- A GPU whose table is not larger than the aperture cannot be split this way. The shell refuses it.

**2. Stolen memory.** The firmware's memory for graphics holds R5's first frame buffer. The core would use it for its own rings. Linux turns it off for a guest (`i915_gem_init_stolen()`); P4 does the same. The cost: `intel_rc6.c` reads this memory on Broxton, Gemini Lake and Meteor Lake, so the first two lose the deepest sleep state of the GPU (RC6). Other chips of Gen 9 and later do not need it for that.

**3. The interrupt.** There is one interrupt with one master register for drawing and screen. Two handlers that both turn the master off and on would lose events. R5's `gen8_interrupt_handler()` already splits it: the bits of the GT go to R5's drawing side, the rest to the screen.

- Rule: `intel_extreme` keeps the only handler and calls the core's `gen8_gt_irq_handler(gt, master)` for those bits. `gen11_gt_irq_handler()` is the same for Gen 11 and later, where R5's handler needs that split added.
- P5: the core does not install a handler and does not write the master register.

**4. Sleep, reset and power.**

- A GPU reset leaves the screen alone from Gen 5 on. Only the tables for Gen 2, 3 and 4 have `gpu_reset_clobbers_display`. These old chips are not supported here.
- `intel_extreme` stays the owner of the PCI device. It turns the device on, and tells the core before sleep and after a wake-up: screen off, core asleep; core awake, screen on.
- The mailbox to the power controller (PCODE) is used by the core. R5's screen code does not write it (searched in `distro/` and Haiku's accelerant).
- Runtime power-off of the whole device stays off, because the core does not know that a screen is lit.

### The module between them

`intel_extreme` publishes a private kernel module. It is a BeOS-style module with a version in its name, in the shape of `agp_gart_module_info`:

| Call | Meaning |
|---|---|
| `acquire(index, &info)` | PCI address, mapped registers, the reserved GGTT range, the interrupt vector. Refused when R5's own drawing side runs on that card |
| `set_interrupt_hook(index, hook, cookie)` | The function for the GT bits |
| `set_power_hook(index, hook, cookie)` | Sleep and wake-up, in the order above |
| `release(index)` | Hook gone, no handler still running |

So the screen works when the core is missing, refuses the card or fails to start.

### Which cards that gives

Cards that `i915` knows and whose screen `intel_extreme` drives. R5's own drawing side knows one of them today, `9b41`. Tiger Lake and older need no GuC firmware (`uc_expand_default_options()`); newer chips such as Alder Lake-P do. The screen code of `intel_extreme` has been tested by R5 on one computer; for the others Haiku's experience counts.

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
| Reset and sleep | The core resets the whole chip. For the family of our test computer it does that **at every start** (`soc15_need_reset_on_init()` is true for Renoir) | The screen side must stop before and set its picture again after. What the reset does to a lit screen is not established |

### And it would show a picture on one generation only

R5 builds 199 files of Display Core, for DCN 2.1. Linux has 452 source files in `dc` and `dmub`, with separate files for DCN 2.0, 2.01, 3.0, 3.01, 3.02, 3.03, 3.1, 3.14, 3.15, 3.16, 3.2, 3.21, 3.5, 3.51, 3.6 and 4.01. A new AMD card needs its own generation there, plus the part around it that R5 wrote for 2.1 and that Linux has in `amdgpu_dm` (some 30,000 lines). So "the drawing works" would still mean "no picture" for most new cards, and each generation would be new work. That is what the owner wants to avoid.

### The proposal for AMD

**The core keeps its display part, and R5 keeps the interface to it.** `R5Display.h` already separates the two: an engine answers `probe`, `detect`, `commit`, `flip`, `cursor`, `hpd`, `power`. Today the engine is Display Core beside the accelerant. A second engine behind the same functions passes them to the shell, and the shell passes them to the core.

- app_server, the accelerant, Settings and the multi-monitor code do not change.
- The new calls are R5's (`R5_DISPLAY_*`, private, only for app_server's accelerant), not Linux's mode-setting calls.
- One owner of the card: memory, firmware, clocks, reset and sleep stay together, as AMD tests them.
- **It moves the screen code of these cards into the kernel.** Display Core uses floating point, which needs care there. air/OS does it; R5 has not.
- The AMD computer that works today keeps `radeon_hd` and its Display Core.

This differs from the wish to keep the screen in R5's hands. What stays in R5's hands is the interface and everything above it. **The choice is not needed now:** it comes after the Intel proof.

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

### Four places where the models differ

**1. Addresses on `i915`.** R5 maps a buffer at an address once and it stays. `i915` has no call for that; Linux's header for it does not contain `VM_BIND`. There, every job brings the list of all its buffers with their addresses. The shell keeps the file's table of mappings and builds the list for each job.

- The list has to name every mapped buffer of the file, because the kernel does not know which ones a job uses.
- The work grows with the number of buffers. This is the first thing to measure. The list can be kept between jobs and changed only when a mapping changes.
- Today's translation goes the other way: the R5 DRM library turns ANV's list into `VA_MAP` calls. Passing the list along as a new R5 call is the alternative, if the measurement asks for it.
- `VA_PRT` (memory without contents) is refused.

**2. Nested pointers.** The core reads parts of a job from the program's memory (`copy_from_user()` in `i915_gem_execbuffer.c` and `amdgpu_cs.c`). The shell has already copied and checked them and has them in kernel memory. A general switch "accept kernel addresses now" is unsafe and is not made. Instead the patches add an entry behind the copy: `i915_gem_do_execbuffer()` already takes the list of buffers from kernel memory, but reads its fences from the program (P6), and `amdgpu_cs.c` needs the same for its chunks (P7).

**3. Job numbers.** R5 gives every job of the device a number, and app_server waits for numbers of other programs. Linux gives a fence per job. The shell counts, keeps number and fence together, and drops the pair when the fence is done. A program may wait only for a number that was handed out. `retired` in the fence page is the highest number of that file with nothing older still running, as `r5_gpu.h` says.

**4. Sync objects.** R5's rules differ from Linux's in details: a binary object follows the latest job, and a wait can be for "submitted" or for "done". The shell keeps R5's objects and uses Linux's fences only underneath. The host tests of today's calls run against the shell without change; they decide whether the rules are the same.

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
| GPU copy, `GPUCopy.cpp` | Buffers, addresses, jobs, `SCANOUT_BO`, with a packet of AMD's | **Off on a card that is not `radeon_hd`'s;** the processor copies, as on Intel today. The packet must not run on another AMD generation |
| Page flip, `CompositorScanout.cpp` | Buffers of the GPU copy | Off, as on Intel today |
| Which Vulkan driver, `GPUNode.cpp` | **The driver's name:** `radeon_hd` is AMD, `intel_extreme` Intel | **Must change** |
| Mesa: EGL, Zink, windows | The node by `r5_gpu_node.h`; `GET_INFO`'s "available" | Unchanged |
| Settings of the GPU | The file with the driver's name (`r5_gpu_settings_driver()`) | Works with a new name; Login's boot check must know it |
| Sensors, `SensorRoster.cpp` | `/dev/sensors/gpu/…`, three calls | Unchanged |
| Test programs | `r5-gpu-selftest`, `r5-gpu-isolation` choose commands by vendor or name | Ask for the vendor; stages of R5's own rings are skipped |

**The three places that go by name** are `GPUNode::IsAmd()` and `IsIntel()`, the boot check, and the test programs. They get the vendor from `GET_INFO`. This is right without this plan too, and is a small pull request of its own. For the GPU copy the vendor alone is not enough: it needs "R5's own AMD driver", so that rule stays a rule on the driver.

**Two nodes for one card must never exist.** `r5_gpu_node.h` takes `radeon_hd` first and then the first other driver it finds. `acquire()` refuses a card on which R5's own drawing side runs, and that side does not start on a card that is taken.

### Sensors

| R5's value | `i915` | `amdgpu` |
|---|---|---|
| Temperature, clocks, load | Clock from the core. No temperature today on Intel either | `AMDGPU_PP_SENSOR_*`: temperature, clocks, load, power |
| Activity per engine | `intel_engine_get_busy_time()` | From the jobs' fences, as R5's core does |
| Per program | The shell counts per open file: time from fences, memory from its own buffers | The same |
| Reason for slowing down | Left out at first | The core's throttle status |

A value the card does not give is left out. That is already the rule of the interface. Reading a sensor must not wake a sleeping card.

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

| # | Core | What | Why |
|---|---|---|---|
| P1 | `i915` | Take the `no_display` road when the shell says so | The screen is `intel_extreme`'s |
| P2 | `i915` | No OpRegion, no `SOUTH_CHICKEN1` at sleep, no removal of the boot frame buffer | These do not ask for a display |
| P3 | `i915` | Reserve the screen's range in the GGTT | Two users of one table |
| P4 | `i915` | No stolen memory | It holds the first picture |
| P5 | `i915` | No own interrupt handler, no writes to the master register | One interrupt, one owner |
| P6 | `i915` | An entry for a job with its list in kernel memory, which returns the fence | No user pointers from the shell |
| P7 | `amdgpu` | The same for its chunks | The same |

Patches P1 to P5 all say one thing: "you are not alone on this card". Linux has that idea for guests in a virtual machine, so most of the places exist.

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
| L0 | R5 recognises a card by vendor (section 8) | Nothing changes on the two test computers | 1 |
| L1 | The layer read file by file; a free replacement for each GPL file; a check that refuses one | The list is complete and the check fails on a planted GPL file | 1 |
| L2 | `i915` and the layer build for R5, with P1 to P6 | No GPL file and no unknown symbol | 2 to 3 |
| L3 | The shell, on a PC first, with a made-up card under it | Today's host tests of the R5 calls pass unchanged; the boundary tests of section 3 pass | 2 to 3 |
| L4 | On the Intel test computer, off by default | The picture stays; Vulkan draws; two programs are kept apart; a hang is repaired; sleep and wake-up work; the limits of section 9 | 2 to 3, and a few starts by the owner |
| | **The owner chooses:** go on, or stop | | |
| L5 | AMD: the display choice of section 6, then the same steps on the AMD test computer | The same | Estimated after L4 |

It stops when L2 cannot be built without GPL code, when the screen cannot be kept apart in L4, or when the speed limit cannot be met. R5's own drivers then stay as they are, and L0 stays useful.

Before L2, decision 4 of `docs/GPU-ARCHITECTURE.md` and the GPU part of `AGENTS.md` need the owner's change: they say that Linux's drivers are not ported.

## 13. Risks

- **A fault in the core stops the computer.** It runs in the kernel. R5's safe mode and "one failed start, then without it" must hold before anyone outside tries it.
- **The layer promises Linux's behaviour,** also for locks, memory pressure and threads that end. Faults there are rare and hard to find. air/OS's log shows several of that kind.
- **Security.** More kernel code reads what programs send. The shell checks sizes, handles and addresses before the core sees them, and one open file has one address space.
- **Updates.** A new Linux version means: patches again, licence check again, both test computers again.
- **Two ways to maintain** as long as R5's own drivers stay.

## 14. Not established

- Whether the free replacements of the GPL files are enough for Linux 6.18.
- Whether Meteor Lake still gets its deepest sleep state without stolen memory.
- Whether something in the core still writes a display register without a display. Section 5 is reading, not a trace. L4 records all writes and compares them with a list of the screen's registers.
- What the reset at the start does to a lit screen on the AMD test computer.
- Whether a job may be handed to the core while what it waits for has not been submitted yet, as R5's calls allow in some cases.
- How many buffers a real program has mapped at the moment of a job.
- The firmware of newer Intel chips and its licence.
- How much of the core is never used by R5 and can be left out of the build.
