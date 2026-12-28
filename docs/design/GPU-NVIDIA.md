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
| Mesa has an extra part for that interface, on a development version of 25.3 | R5 leaves Mesa unchanged |
| Functions that are not written yet stop the whole computer (`panic()` in `stubs.c`) | In R5 they return an error |
| Timers for repair, sleep, and the program's identity are marked "TODO" | Needed for what R5 promises: a hang is repaired, two programs are kept apart |
| The card starts at the first open and stops at the last close | app_server closes and opens it; the same matter as with `intel_extreme` |
| Reports: a black screen on an RTX 3070 Ti (8), a card that is not the first one does not start (20), a crash of the kernel after a program crashed (20) | To be tested before R5 trusts it. Not checked here |

So R5 takes the layer as a start, with its notice, and writes the rest.

## 4. The shape in R5

```
Applications       Vulkan, OpenGL, BView           unchanged
                   Mesa: NVK, and Zink on it       unchanged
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

**What R5's interface lacks.** On NVIDIA a buffer has a memory layout, the "kind", that goes into its page table entry. `r5_gpu_bo` and `r5_gpu_va` have no place for it. That is one new field, before the first release candidate.

**The R5 DRM library** gets a third part beside AMD's (3,420 lines) and Intel's (2,274). NVK in Mesa 26.3.2 uses these calls of Linux: `GETPARAM`, `GEM_NEW`, `GEM_INFO`, `GEM_CPU_PREP`, `CHANNEL_ALLOC`, `CHANNEL_FREE`, `VM_INIT`, `VM_BIND`, `EXEC`, `NVIF` for objects and the device's description, and the sync objects R5 already has. Sparse memory maps to `R5_GPU_VA_PRT`. R5 takes at most 8 buffers per job; the library tells NVK through `EXEC_PUSH_MAX`. Whether NVK works well with 8 is not established.

**Mesa.** NVK's shader compiler is written in Rust. R5's recipe builds `amd,intel,swrast` and has no Rust. The toolchain has to come in, with its licence report.

**The screen.** With NVIDIA's part for the screen behind `R5Display.h`. On many laptops the picture comes from the Intel or AMD chip and the NVIDIA card only draws. That needs a picture that goes from one card to the other, which R5 does not have. **First goal: a desktop computer with the screen on the NVIDIA card.** Laptops with two cards come later.

**Points for the review of the layer**

- NVIDIA's Linux part gives the core a stack of its own of 12 KB. R5's kernel stack is 16 KB in all, and `nvidia-haiku` passes none. To be measured.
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
| N1 | Core and layer build for R5; nothing left that stops the computer because it is not written | No GPL file, no unknown symbol, the layer's tests pass | 2 to 3 | No |
| N2 | NVIDIA's part of the R5 DRM library, and NVK in the Mesa recipe | Host tests with recorded calls | 2 to 3 | No |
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
