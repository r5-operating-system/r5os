<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Godot editor memory with the software renderer (#5534)

First round: the same Godot 4.8 editor (godot-r5 `c58c9f7`) on Linux, with Vulkan on Lavapipe, to compare with the R5 numbers in the issue. Nothing in Godot or R5 is changed yet.

## How it was measured

`run-mem-linux.sh` (Linux) and `run-mem.sh` (R5, `listarea`) open the editor on `project/`, an empty project with the `mem` plug-in. The plug-in prints Godot's own counters (static memory, video memory, pipeline compilations, driver and adapter) at four moments: ready, idle (5 s later), redraw (after redrawing every open editor), and scene (a 3D scene with a mesh and a light open). The script logs the process memory at the same moments: on Linux `/proc/<pid>/smaps` grouped by mapping name, on R5 `listarea` grouped by area name. The variants:

| Variant | What it changes |
|---|---|
| vulkan | Forward+ on Vulkan, as the editor starts |
| headless | `--headless`: no window, no renderer |
| threads1 | `LP_NUM_THREADS=1`: one Lavapipe thread |
| nocache | Mesa's shader cache and Godot's pipeline cache off |
| mobile | `--rendering-method mobile` |
| opengl | `--rendering-driver opengl3` (Compatibility, llvmpipe) |
| tracking | `--extra-gpu-memory-tracking` (opt-in, see below) |

## Linux, Lavapipe (WSL, Mesa 26.0.8, LLVM 21, 12 threads)

At "scene" (MiB; resident is what is in RAM):

| Variant | Mapped | Resident | Godot static | Godot video | Heap (brk) | Anonymous | Lavapipe allocations (memfd) | libLLVM |
|---|---|---|---|---|---|---|---|---|
| vulkan | 4895 | **1497** | 458 | 194 | 571 | 602 | 145 | 59 |
| headless | 1754 | **686** | 424 | 0 | 485 | 106 | — | — |
| threads1 | 2957 | 1419 | 459 | 194 | 546 | 550 | 145 | 59 |
| nocache | 4467 | 1457 | 459 | 194 | 553 | 582 | 145 | 59 |
| mobile | 4463 | **1273** | 453 | 137 | 532 | 448 | 115 | 59 |
| opengl | 5729 | **1016** | 438 | 43 | 671 | 151 | — | 59 |

The numbers barely move between ready, idle, redraw and scene (+5 MiB for the scene).

## What this says

1. **R5 is not worse than Linux.** The issue measured 1439 MiB in RAM on R5; the same editor on Linux with Lavapipe has 1497 MiB resident. The "2000 MiB" on R5 is the total of the areas, which counts reserved space; Linux reserves even more (4.9 GB mapped). So far nothing points to a cause in R5 (malloc, the kernel or the Mesa recipe). On R5 all of it lands in one heap area because R5's malloc serves every thread from one heap, where glibc spreads it over `[heap]` and per-thread arenas.
2. **The editor's own data is about 690 MiB** (headless). Godot counts 424 MiB of it as its own static memory (class database, editor theme, fonts, documentation).
3. **The renderer and Lavapipe add about 800 MiB** with Forward+: Godot's video memory (194 MiB, textures and buffers, held by Lavapipe in memfd and heap), and about 500 MiB of anonymous memory: Lavapipe's compiled pipelines (the LLVM JIT code and its data) and its threads. Fewer Lavapipe threads saves 80 MiB, turning the shader caches off 40 MiB.
4. **The renderer choice is the big lever:** Mobile saves 225 MiB, Compatibility (OpenGL) 480 MiB.
5. This matches Godot's own reports: since 4.4, ubershaders create many more pipelines (godotengine/godot#101635), and on some drivers each pipeline costs a lot of memory; godotengine/godot#102217 cut the count by about a third.

`--extra-gpu-memory-tracking` stops the Linux editor at start with `malloc(): invalid size (unsorted)` on Lavapipe, so the per-object-type driver report is not available yet; the variant stays in the scripts but is not in the default list.

## Next

- The same variants on R5 in QEMU (`run-mem.sh`), to put the R5 numbers in the same table.
- Godot-side changes, each measured on its own: for example the editor's renderer on a software adapter, or fewer pipeline variants on Lavapipe. Which of these to make is a design choice for the owner.
