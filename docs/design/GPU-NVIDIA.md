<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# NVIDIA: the maker's own open driver inside an R5 driver

Technical design, 28 Dec 2026, for #4596. The owner asked for it after `docs/design/GPU-LINUX-CORE.md`. **Nothing is built, no code is taken, and no card was tested.** There is no NVIDIA test computer. "Read" means read in the source.

Read: NVIDIA's `open-gpu-kernel-modules` 570.144 and 621.73.07, `X547/nvidia-haiku` (last change 23 May 2026) with its Mesa branch `mesa-nvk-r2`, Mesa 26.3.2, `linux-firmware` of 28 Dec 2026, and R5's `r5_gpu.h`.

## 1. Answers in short

| Question | Answer |
|---|---|
| Can it be done without GPL code? | **Yes, by the source.** In the three folders R5 would build, no file has a GPL text (section 2) |
| Which cards? | Turing (GeForce GTX 16, RTX 20, 2018) and later, with one driver. Older cards keep software drawing |
| Does it exist for Haiku? | **Yes,** `nvidia-haiku` (MIT). It shows the way, but its programs talk to NVIDIA's own calls, which R5 does not want (section 3) |
| Does it stay native? | Yes, with the same shell and the same rules as for AMD and Intel (`GPU-LINUX-CORE.md`, section 3) |
| Is it less work per card? | Yes. One firmware file serves a whole series, and the driver knows the cards |
| What is in the way? | A computer to test on; Rust in the Mesa build (section 4) |

**Why not the same way as AMD and Intel?** AMD's and Intel's own open drivers are the ones in Linux: `amdgpu` and `i915` are maintained by the makers there. NVIDIA wrote its driver apart from Linux, with a thin Linux part around it. Linux's drivers for NVIDIA are no choice: 54 files of `nouveau` have no licence text, so the kernel's GPL holds, and the files looked at in the new `nova-core` are GPL-2.0.

## 2. What NVIDIA publishes

Counted by a script that reads the top of each file, version 570.144. It is not a licence report.

| Folder | What | Lines | Licence | R5 |
|---|---|---|---|---|
| `src/nvidia` | The driver core: memory, address spaces, jobs, faults, clocks. Knows no operating system | 1,153,000, much of it generated | MIT. 503 files without an SPDX line: headers that only include another one, files made by a tool, and two libraries under BSD and an old X licence | Yes |
| `src/nvidia-modeset` | The screens | 112,000 | MIT | Yes |
| `src/common` | Shared parts, DisplayPort, headers | 479,000 | MIT and BSD; a public-domain unpacker | What the two need |
| `kernel-open` | The Linux part around it | 221,000 | MIT, two files with a GPL text | **No** |

The core asks the system for its needs through two headers, `os-interface.h` and `nv.h`: memory, locks, timers, PCI, files. That is the layer here. It is another one than the layer of `GPU-LINUX-CORE.md`; only ideas and tests can be shared.

**The firmware does most of the start.** The chip has a small processor of its own (GSP). The driver loads NVIDIA's firmware into it and then sends it messages. **Driver and firmware must be of the same version.**

## 3. What `nvidia-haiku` shows

By X512, MIT. It builds NVIDIA's core 570.86.16 with a layer of 4,376 lines, plus an accelerant that sets the screen mode.

**What helps**

- The layer is small, and written for the kernel R5 has.
- Its Mesa branch draws Vulkan with NVK, and OpenGL with Zink on it. A user reports on 3D with a T400 card (issue 20), with patches of their own.

**What R5 cannot take as it is**

| What | Why |
|---|---|
| Programs call NVIDIA's own interface through the driver's node | Against "native" and against decision 4: programs use `r5_gpu.h` only |
| Mesa has an extra part for that interface, on a development version of 25.3 | R5 takes NVK as Mesa ships it, with only the small Haiku patches that RADV and ANV have too |
| Functions that are not written yet stop the whole computer (`panic()` in `stubs.c`) | In R5 they return an error |
| Timers for repair, sleep, and the program's identity are marked "TODO" | Needed for what R5 promises: a hang is repaired, two programs are kept apart |
| The card starts at the first open and stops at the last close | app_server closes and opens it; the same matter as with `intel_extreme` |
| Reports: a black screen on an RTX 3070 Ti (8), a card that is not the first one does not start (20), a crash of the kernel after a program crashed (20) | To be tested before R5 trusts it. Not checked here |

So R5 takes the layer as a start, with its notice, and writes the rest.

## 4. The shape in R5

```
Applications       Vulkan, OpenGL, BView           unchanged
                   Mesa: NVK, and Zink on it       Mesa's, small Haiku patches
                   R5 DRM library, NVIDIA part     R5, MIT, new
------------------ R5 GPU interface (r5_gpu.h) ---- /dev/gpu/<R5 name>/0
Shell              node, calls, sharing, limits    R5, MIT
Core               src/nvidia, src/nvidia-modeset  NVIDIA's MIT files, pinned
Layer              os-interface.h and nv.h         from nvidia-haiku, MIT, extended
------------------ Haiku kernel -------------------
Firmware           on the card's own processor     NVIDIA's, unchanged
```

**The shell** asks the core from inside the kernel, through the entry the core has for that (`rm_kernel_rmapi_op()`), and through the table of `nvkms-kapi.h` for the screen. NVIDIA's own calls are not published to programs.

| R5 call | In the core |
|---|---|
| `GET_INFO` | The common part, and a new NVIDIA block: chip, classes, units, sizes |
| `CTX_CREATE` | A channel with its engines (3D, 2D, copy, compute) |
| `BO_CREATE`, `BO_MAP`, `VA_MAP` | Memory objects and mappings in the program's address space |
| `CS_SUBMIT` | Entries in the channel's ring, then the doorbell. The kernel does it, so a program never holds the ring |
| Fences, `SYNCOBJ_*` | A semaphore at the end of the job, and the interrupt |
| `GET_SENSORS` and the like | The core's control calls. Not worked out |

**What R5's interface lacks.** All of it has to be in before the first release candidate.

| What NVK asks | In R5 now | Proposal |
|---|---|---|
| The memory layout of a buffer, the "kind", which goes into its page table entry | No place in `r5_gpu_bo` or `r5_gpu_va` | One new field |
| `tile_mode` beside it, in `GEM_NEW` | No place | The library can keep it. Whether the kernel needs it on Turing and later is not established |
| `NO_PREFETCH` on a piece of a job, for indirect draws | `r5_gpu_ib.flags` exists, without this meaning | One new flag, which the shell puts in the channel's ring |
| The time on the card (`PTIMER_TIME`) | Intel reads it through `READ_REG`; no common call | `READ_REG` in the same way |
| Memory mappings that wait for sync objects (`VM_BIND` with `RUN_ASYNC`), for sparse memory | `VA_MAP` works at once and takes no sync objects | At first the library waits and then maps, as it does for AMD now (`r5_gem_va()`, at most 5 seconds). It can block the caller, so it is measured in N4 |

Waiting in the library does not lock a program up by itself: with these sync objects Mesa hands a job to the driver only when everything it waits for has been submitted, if needed from a thread of its own (`vk_queue.c`).

**The R5 DRM library** gets a third part beside AMD's (3,420 lines) and Intel's (2,274). NVK in Mesa 26.3.2 uses these calls of Linux: `GETPARAM`, `GEM_NEW`, `GEM_INFO`, `GEM_CPU_PREP`, `CHANNEL_ALLOC`, `CHANNEL_FREE`, `VM_INIT`, `VM_BIND`, `EXEC`, `NVIF` for objects and the device's description, and the sync objects R5 already has. Sparse memory maps to `R5_GPU_VA_PRT`. R5 takes at most 8 buffers per job; the library tells NVK through `EXEC_PUSH_MAX`. That is enough: NVK splits longer lists, and in 26.3.2 at most two pieces have to stay together (`nvk_cmd_buffer_push_indirect()`). What the splitting costs in speed is not established.

**Mesa.** NVK's shader compiler is written in Rust. R5's recipe builds `amd,intel,swrast` and has no Rust. The toolchain has to come in, with its licence report. NVK also needs small Haiku patches, as RADV and ANV have in `distro/mesa/patches`: finding the card, the processor's view of a buffer, and windows. They are looked at again at every Mesa update.

**The screen.** With NVIDIA's part for the screen behind `R5Display.h`. On many laptops the picture comes from the Intel or AMD chip and the NVIDIA card only draws. That needs a picture that goes from one card to the other, which R5 does not have. **First goal: a desktop computer with the screen on the NVIDIA card.** Laptops with two cards come later.

**Points for the review of the layer**

- **The stack.** R5's kernel stack is 16 KB, and an interrupt uses the stack of the thread it stops, with room for the processor's state (`interrupts.S`). NVIDIA's code has a separate stack of 12 KB, but the open driver does not use it: it is there only with `__use_altstack__`, which the Makefile of `src/nvidia` does not set, and then Linux passes none either. So handing one over changes nothing. **N1 measures it:** NVIDIA's build can warn for functions with a large stack (`STACK_USAGE_WARNING`), and the tests fill the stack with a pattern and look how deep it went. If less than 4 KB stays free, the deep calls go to a stack of R5's own.
- The core is built without the processor's floating point, so the matter of `kernel_fpu_begin()` does not exist here.
- The rules for names, log, settings and what a person sees are those of `GPU-LINUX-CORE.md`, section 3.

## 5. The firmware's licence

The text (`LICENCE.nvidia` in `linux-firmware`), in short. This is a reading, not legal advice.

| Rule | For R5 |
|---|---|
| It may be passed on "solely" for operating systems under a licence that the Open Source Initiative lists (2.1.2) | R5's own code and Haiku are MIT. But R5 has parts with other licences and other makers' firmware too |
| The files stay unchanged, and the licence text goes with them | Can be done |
| Only on NVIDIA's chips; no taking apart | Can be done. Programs of the kit must not look inside these files |

### Decided: fetched after a yes

The owner, 28 Dec 2026: the firmware is not in the image. R5 sees the card, says what is needed, and fetches it after the person says yes.

- **The question** is in R5's words: the name of the card, that NVIDIA's firmware is needed for fast graphics, the size, and a link to the licence. No is a good answer: R5 keeps drawing in software and does not ask again at every start.
- **Proposed source: `linux-firmware` itself,** at a fixed commit. Then the person gets the file from there, and R5 passes nothing on. That leans on 2.1.1 (use by the one who downloads it), not only on 2.1.2.
- **Two files:** `nvidia/tu102/gsp/gsp-570.144.bin` is NVIDIA's `gsp_tu10x.bin`, and `nvidia/ga102/gsp/gsp-570.144.bin` is `gsp_ga10x.bin`. `WHENCE` gives NVIDIA's own package 570.144 as their origin. The layer translates the names. The small files beside them (`booter_load` and so on) are made for `nouveau`; NVIDIA's core has its own copy of the booter in its source. Before it starts a file, the core compares the version written in it (`.fwversion`) with its own. N1 looks inside both files once.
- **The check:** the SHA-256 is in the driver's table (`GPU-LINUX-CORE.md`, section 3, "Firmware"). A file that does not match is thrown away.
- The licence text is stored beside the file, and is in License info.
- Without a network the card stays on software drawing. Bringing the file on a stick is for later.
- An R5 update that needs another version asks for it before the update, so that a computer does not lose its graphics.

If R5 ever puts the files on its own server or in an image, 2.1.2 counts in full. Linux systems also carry parts and firmware that are not open source, so by that measure R5 is no different, but that step needs a new decision of the owner, if needed with a lawyer.

**Size.** In `nvidia-haiku` the two files for 570.86.16 are 28 MB (Turing) and 63 MB (newer). That is a second reason to keep them out of the image.

## 6. Which version

**570.144.** `linux-firmware` has the firmware of two versions, 535.113.01 and 570.144, and both have their driver source. The newest driver, 621.73.07, has no firmware there. 570.144 covers Turing up to the consumer cards of the RTX 50 series, and `nvidia-haiku` is on 570.86.16, close to it.

So updates have another rhythm than AMD's and Intel's: **a new version comes when `linux-firmware` gets one,** and then driver and firmware move together. Until then security repairs of NVIDIA are looked at one by one. The checks and the repository are those of `GPU-LINUX-CORE.md`, section 16.

## 7. The work

Guesses, in AI sessions. Nobody here has built this.

| Step | What | Passed when | Sessions | Needs a card |
|---|---|---|---|---|
| N0 | The report of `docs/LICENSING.md` for NVIDIA's files, the firmware and Rust | The owner has seen it | 1 | No |
| N1 | Core and layer build for R5; nothing left that stops the computer because it is not written; the use of the stack and the two firmware files looked at | No GPL file, no unknown symbol, the layer's tests pass, the stack stays within its limit | 2 to 3 | No |
| N2 | NVIDIA's part of the R5 DRM library, the additions to R5's interface, and NVK with its Haiku patches in the Mesa recipe | Host tests with recorded calls | 2 to 3 | No |
| N3 | The card starts, one fence, then the shell | The self test; two programs kept apart; a hang repaired | 3 to 4 | **Yes** |
| N4 | Vulkan, OpenGL, the screen | As with R5's drivers | 3 to 4 | **Yes** |

Together 11 to 15. N0 to N2 can be done without a card, but work that cannot be tried grows old. **Advice: after the proof on Intel and the step to AMD.** The shell, the tests and the update job then exist. N0 can be done now.

**The stick of the GPU Driver Kit** tells less here than on AMD and Intel: the driver mostly sends messages to the firmware, and those are not registers. For an NVIDIA card the first stick gives the name and the numbers of the card, and the second stick, with R5, is the real test.

## 8. Rules

The temporary exception in `AGENTS.md` is for Linux's `i915` and `amdgpu`. It does not cover NVIDIA. The owner widens it before N1.

## 9. Not established

- Whether R5's kernel stack is large enough for the core.
- What of `nvidia-haiku` works on which card today; only its source and reports were read.
- How fast jobs are that go through the kernel. NVIDIA's own way and `nvidia-haiku` let the program ring the doorbell itself.
- Sleep. The core has a call for it (`rm_power_management()`); nobody tried it here.
- Whether the add-on, with the size of this core, is a problem for R5's memory or start.

## 10. The review of 28 Dec 2026

An outside reviewer read commit `b0ea7d7ba3`. Each finding was checked in the source.

| # | Finding | Checked | What was done |
|---|---|---|---|
| 1 | R5's interface lacks more than one field for NVK | **Right:** `NO_PREFETCH`, the card's time, `tile_mode` and mappings that wait. **Not right:** that 8 pieces per job can stop NVK, and that waiting in the library locks a program up | Table in section 4 |
| 2 | NVK is not "unchanged" | **Right** | Sections 3 and 4 |
| 3 | The core must get the separate stack of 12 KB | **The worry is right, the repair is not:** the open driver does not use that stack, also on Linux. Our own text had this wrong too | Section 4: measured in N1, with a limit |
| 4 | The names and form of the firmware files are not checked | **Right for the names. The origin is known:** `WHENCE` names NVIDIA's package 570.144 | Section 5, N1 |
