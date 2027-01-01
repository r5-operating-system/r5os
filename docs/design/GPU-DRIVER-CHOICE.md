<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# R5's own graphics drivers, or Linux's

**Chosen (owner, 29 Dec 2026):** the makers' own drivers from Linux inside an R5 driver, for Intel first and for AMD too, after the proof in `docs/design/GPU-LINUX-CORE.md` (sections 6 and 16; the limits are in `AGENTS.md`, "GPU"). This page is kept for the reasons.

Comparison, 28 Dec 2026. Step C1 of `docs/design/GPU-DRIVER-KIT.md`, decision 7. Desk work: nothing was built or started. The choice was the owner's.

The goal it is measured against (owner, 28 Dec 2026): a Linux stick gives data, the data goes into the AMD, Intel or NVIDIA driver, and the card works. As little work per card as possible, no borrowed laptops, and no licence that spoils R5.

## The answer

**Use the MIT files of Linux's drivers for cards that R5 has no driver for, and keep R5's own drivers where they work.** Prove it first on the two test computers, which need no borrowed hardware.

- **It can be done without GPL code.** OpenBSD does it today, for AMD and Intel.
- **Most of the layer under it exists** under MIT, in air/OS.
- **It fits the goal better than own drivers.** One driver knows many families. For most cards the work becomes a test.
- **The price:** a lot of code in the kernel that R5 did not write, and a second kind of driver beside R5's own.
- **NVIDIA is a road of its own,** and not through Linux's `nouveau`.

## The three ways

| | A: R5's own driver | B: Linux's MIT files, with a free layer | C: the whole Linux driver, GPL included |
|---|---|---|---|
| New card of a family that is there | A row and a test | Often only a test | Often only a test |
| New family | A backend | In the driver already, or a newer Linux version | The same |
| Licence of the driver | MIT | MIT and other free licences; notices stay | GPL-2.0 as a whole |
| Code in the kernel | About 15,000 lines for AMD and Intel together, and 7,658 for the shared core | 292,000 (Intel) or 711,000 (AMD), plus the shared part | The same |
| R5 can understand and repair all of it | Yes | The layer, not the driver | The layer, not the driver |
| Proof | On by default on selected hardware | OpenBSD | air/OS |

The 15,000 lines hold one AMD generation and one Intel card.

## Can it be done without GPL?

Yes. Each file was read by a script for the licence at its top. That is a count, not a licence report.

**What the drivers pull in.** air/OS's lists of source files, with every header they include, on Linux 6.18.52 (`airos-works/linux-drm`, `c3868fd`):

| | Source files | With the MIT text | GPL source files of the driver itself |
|---|---|---|---|
| AMD, `amdgpu` with Display Core and power | 756 | 755 | 1 (`amdgpu_vkms.c`, a screen that is not real) |
| Intel, `i915` | 288, and what they include | 308 with those | 8: five are self tests, three are tracing |
| NVIDIA, `nouveau` | 756 | 756 | none, but 54 of its files have no licence text, so the kernel's GPL holds |
| The shared part (DRM, TTM, scheduler, fences) | 88 | 73 | 15 files, 7,946 lines |

Then there are 17 small library files (lists, sorting, trees) and about 130 of the kernel's headers, together some 26,000 lines, which are GPL.

**What others did with exactly those.**

- **OpenBSD** (`92a504e`, 28 Dec 2026) has `amdgpu`, `i915` and `radeon` in its kernel. Of the 4,212 `.c` and `.h` files in `sys/dev/pci/drm`, **none is GPL**: 3,784 MIT, 255 public domain, 63 ISC, 11 BSD, and 99 without a text, 47 of which are empty. GPL files were left out or written again: `drm_managed.c`, for example, is 215 lines marked "Public domain". It has no `nouveau` and no `xe`.
- **FreeBSD** (`608e0be`) has its layer, LinuxKPI, in 320 BSD files. Its fences and shared buffers (`drm-kmod`, `drivers/dma-buf`) are BSD too.
- **air/OS** wrote its layer for Haiku's kernel, which is R5's kernel: 11,817 lines of code and 8,260 lines of headers, plus about 5,000 lines per driver, all marked MIT. It runs `amdgpu`, `i915` and `nouveau`. It did not avoid GPL in the rest, so its finished drivers are GPL-2.0.

So nothing has to be rewritten from GPL text. Take air/OS's layer, and for the GPL files take OpenBSD's or FreeBSD's. Of the 79 GPL `include/linux` headers that the shared part needs, 69 exist in one of those two under a free licence. Whether they do everything Linux 6.18 needs shows only when it is built.

**One thing needs a closer look first.** air/OS's layer has to use Linux's names. Of its longer lines, 14% are word for word in Linux: 81 of 3,069 in the code, 1,096 of 4,707 in the headers. The ones looked at are names, constants and declarations, but also short inline functions and macros. One file (`linux/string.h`) says itself that it is GPL. Those headers are read one by one before anything is taken, and doubtful ones come from FreeBSD or OpenBSD.

Letting an AI rewrite a GPL file in other words does not make it free. It is still made from that file.

## Per vendor

**Intel.** `i915` covers graphics versions up to 12; newer cards use `xe`. air/OS turns it on by default for the large Gen 9 processors, Gemini Lake and Tiger Lake. OpenBSD ships it. No free port of `xe` was found.

**AMD.** One driver from the oldest GCN cards to the newest, which finds out by itself which parts a chip has. This is where B wins most: a new generation is 12 to 14 files of 15,700 to 18,200 lines in Linux, and those files call 127 to 156 functions of the driver's shared part. Taking only those files into R5's own driver would mean writing that shared part again, so **the driver is taken whole or not at all.**

**NVIDIA.** Not `nouveau`: 54 files have no licence text, and no free system has ported it. NVIDIA's own open kernel driver is MIT "except where noted otherwise", for Turing (2018) and later. `X547/nvidia-haiku` (MIT) already runs it on Haiku with Mesa's NVK. That is the road for #4596; `docs/design/GPU-NVIDIA.md` works it out. AMD and Intel have no such driver apart from Linux: `amdgpu` and `i915` are the makers' own open drivers, and AMD's ROCm package is a copy of `amdgpu`. The question about its firmware licence stays open (`GPU-DRIVER-KIT.md`, "Licences").

## D. A native driver that someone else already made

Added on 28 Dec 2026, at the owner's question about RenkuOS. When a native MIT driver for a family exists and has drawn on real hardware, R5 puts it behind its own GPU core. `docs/design/GPU-GFX8.md` works this out for GFX8: one chip today, 4 to 7 AI sessions, no change of R5's rules, and a computer is needed to test it. There is none (owner, 28 Dec 2026), so it waits. It is the cheapest way where such a driver exists, and no way at all for the other cards.

## What changes in R5

- **Programs notice nothing, if the R5 DRM library does its work.** Mesa already goes through it. It translates Linux's calls to R5's. The new driver answers R5's calls too, so nothing of Linux is visible outside it (owner, 28 Dec 2026).
- **It does not fit behind `r5_gpu_backend.h`.** That interface leaves memory, address spaces and fences to R5's core, and Linux's drivers do all of that themselves. The driver gets its own device under `/dev/gpu`.
- **The parts that call the R5 interface directly, and the screen,** are worked out in `docs/design/GPU-LINUX-CORE.md`: on Intel `intel_extreme` keeps the screen; for new AMD cards the screen code belongs inside the driver, behind R5's own display interface.
- **One driver per card.** R5's own drivers keep the cards they have; a Linux driver takes only cards that R5's do not.
- **The rules change.** `docs/GPU-ARCHITECTURE.md`, decision 4, and `AGENTS.md` say that Linux's drivers are not ported. Only the owner can change that.

## What it does to the kit

| Part | With A | With B |
|---|---|---|
| Recording stick | Needed for every card | Only when a card fails, to compare |
| Import and replay (B1) | The heart of it | Not needed at first |
| R5 test stick (T1) | Needed | **The first thing a volunteer starts** |
| Conformance tool (K3) | Needed | Needed, the same |
| Contracts and template (K1, K2) | Needed | For outside authors who write a driver themselves, as the website promises |

With B the loop gets shorter: R5 test stick, one small file, on by default. The Linux stick is for the cards where that fails.

## Risks

- **Size.** A fault in that code stops the whole computer, and R5 did not write it.
- **"Often only a test" is not "always".** Laptops differ in firmware, screens and power. A volunteer is still needed for each card.
- **Upkeep.** The files are pinned to one long-term Linux version. Each update means building the layer again and testing.
- **air/OS's results are air/OS's.** R5 has not run its drivers.
- **Speed and sleep** may differ from R5's own drivers. Not measured.

## The proof, before a choice for good

The two test computers have cards that both R5's drivers and Linux's know. So B can be compared with something that works, on the same computer, and nobody has to lend one.

| Step | What | Sessions, a rough guess |
|---|---|---|
| L1 | Read the layer file by file; the list of every GPL file and its free replacement; a check that refuses a GPL file | 1 |
| L2 | The layer and `i915` build for R5 without a GPL file. Opt-in, never beside R5's own driver | 2 to 3 |
| L3 | It starts on the Intel test computer and draws with Vulkan; compared with R5's own driver | 2 to 3, and a few starts by the owner |
| | **Then the choice:** go on with AMD, or stop | |
| L4 | `amdgpu` the same way, on the AMD test computer | 2 to 4 |
| L5 | The first card from outside, by a volunteer with the test stick | 1 |

`GPU-LINUX-CORE.md`, section 12, has the steps in detail and replaces this table; after the review of 28 Dec 2026 it counts more sessions for L1 and has a step for `intel_extreme`. Intel goes first because its driver has less than half the code of AMD's. L1 and L2 show whether it really builds without GPL, before anyone starts a computer. If L2 or L3 fails, R5 still has its own drivers, and the kit goes on as designed.

The owner chose on 28 Dec 2026 to start on Linux 7.3 at once and named this way the goal for all cards, when the proof succeeds (`GPU-LINUX-CORE.md`, section 17).

These numbers are guesses: nobody here has built this. The layer is the largest uncertainty.

## Not established

- Whether the free replacements are complete enough for Linux 6.18. OpenBSD follows Linux closely, FreeBSD's layer was not compared by version.
- The files without a licence text in OpenBSD that are not empty, among them AMD's `dcn_4_1_0_sh_mask.h`.
