<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Godot editor memory with the software renderer (#5534)

First round: the same Godot 4.8 editor (godot-r5 `c58c9f7`) on Linux, with Vulkan on Lavapipe, to compare with the R5 numbers in the issue. Nothing in Godot or R5 is changed yet.

## How it was measured

`run-mem-linux.sh` (Linux) and `run-mem.sh` (R5, `listarea`) open the editor on `project/`, an empty project with the `mem` plug-in. The plug-in prints Godot's own counters (static memory, video memory, pipeline compilations, driver and adapter) at four moments: ready (5 s after the start), idle (30 s later, the editor left alone), redraw (after 30 s of drawing every frame with "Update Continuously"), and scene (10 s after opening `main.tscn`, a 2D scene with one coloured square, in the 2D editor). The plug-in has waited these times since round 1; this text said 5 s for idle and a 3D scene until 20 Dec, which was wrong. The script logs the process memory at the same moments: on Linux `/proc/<pid>/smaps` grouped by mapping name, on R5 `listarea` grouped by area name. The variants:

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

## Second round: where the memory goes (15 Dec)

The owner chose to keep Forward+ on a computer without a supported GPU and not to limit Lavapipe's threads. So this round looked for memory that the Forward+ editor holds without needing it.

### How

Three tools were used:
- `malloc_stats()` and `malloc_trim()`;
- a live-heap trace: an `LD_PRELOAD` library that records every live allocation with its call stack;
- a temporary log of every texture that `RenderingDevice` creates.

All three ran on Godot's Linux editor (Vulkan, Lavapipe) with symbols. None of them is committed; they were scratch tools.

### Results at "scene" (Forward+, Lavapipe)

- **It is not free space kept by malloc.** 1032 MiB is in use, and `malloc_trim()` gives back 38 MiB.
- **Godot's own data: about 440 MiB.** This is the same with `--headless`: the class database, documentation, the editor's controls and fonts. It is the editor itself, not the renderer.
- **Lavapipe's heap: 235 to 359 MiB.** Most of it is live NIR shaders: 32 KiB `ralloc` blocks, the slab size of Mesa's `gc` allocator. By Godot caller:
  - 178 MiB is the compute pipelines that the effects (FSR, fog, GI, bokeh, particles, copy) build in the background at start (`PipelineDeferredRD`);
  - 29 MiB comes from `RenderingDevice::initialize`;
  - 20 MiB is shaders.

  Lavapipe keeps each shader twice: its own copy and llvmpipe's. That is #5589.
- **Textures: 116 MiB, in RAM through Lavapipe's memory.**
  - The sky's radiance octmap (33 MiB) and the directional shadow atlas (4096², 32 MiB) are 3D defaults, allocated even in a 2D project. That is #5590, a choice for the owner.
  - The viewport's render buffers are 31 MiB, and the window-sized targets 16 MiB.
- **re-spirv's parsed shaders: 54 MiB.** Godot keeps them per shader for its pipeline specialization. They also make Lavapipe's shaders smaller, so they stay.
- **Pipelines for drawing: only 27** (canvas 6, surface 19, specialization 2). They are not the cause.

### Fix in godot-r5

On a device that runs on the CPU, `PipelineDeferredRD` builds a pipeline when it is first used instead of in the background at start. The first use waits for the build, just as `get_rid()` already waits while a background build runs. On a GPU nothing changes.

Linux editor, Forward+ on Lavapipe, at "scene":

| | Before | After |
|---|---|---|
| Resident memory | 1418 MiB | **1263 MiB** (-155) |
| Anonymous memory | 551 MiB | 385 MiB |

Godot's video memory is unchanged at 194 MiB, and all checks of the memory test pass.

### Left for later

- #5589: Lavapipe's second NIR copy. This is R5's Mesa recipe, for a new child.
- #5590: the 3D defaults on a software device. This is the owner's choice.
- Godot's own ~440 MiB of editor data is Godot's design and is the same on every system. There is no R5 cause in it.

## Third round: what the first use costs (20 Dec)

With the fix, an effect's pipeline is built on the render thread the first time a frame needs it (for example `particles_storage.cpp` around line 1207), and on Lavapipe that is an LLVM compile in the middle of a frame. The `firstuse` variant measures it (`run-mem-linux.sh <editor> firstuse`): after the same 30 s as "idle", the plug-in opens `scene3d.tscn` (a box, a floor, a light with a shadow, a `WorldEnvironment`) in the 3D editor, then switches on volumetric fog, screen-space reflections and GPU particles, 4 s each. It prints the time until the first frame after each change and the longest frame of those 4 s; a frame is one turn of the editor's main loop with "Update Continuously" on.

Godot's Linux editor (X11, Forward+ on Lavapipe, WSL, Mesa 26.0.8, LLVM 21.1.8, 12 threads), built from godot-r5 `16263ae` (before) and `198fd4f` (after, the fix with the `SafeFlag` of the review), each run twice. "Warm": Mesa's shader cache already holds the shaders, as from the second start on. "Cold": an empty Mesa shader cache (`MESA_SHADER_CACHE_DIR` set to a new folder), as on the very first start. Godot's own pipeline cache is empty in every run (a fresh copy of the project). First frame after the change, in ms:

| Step | Warm before | Warm after | Cold before | Cold after |
|---|---|---|---|---|
| idle (no change) | 54, 57 | 59, 55 | 68, 66 | 57, 54 |
| open the 3D scene | 160, 161 | 141, 147 | 3761, 3611 | 3096, 3109 |
| volumetric fog on | 63, 62 | 90, 83 | 1032, 1057 | 887, 875 |
| SSR on | 126, 122 | 148, 128 | 1234, 1196 | 1090, 1069 |
| GPU particles added | 121, 119 | 141, 128 | 2086, 2144 | 1814, 1832 |

The first frame was also the longest of each step. Memory test (`vulkan`, three runs each) at "scene": resident memory 1417, 1416 and 1412 MiB before, 1246, 1234 and 1246 MiB after.

What this says:
- With a warm cache the first use costs 6 to 28 ms more than before: the pipeline is now made in that frame, and Mesa takes its shader from the cache.
- With a cold cache every step is faster after the fix (0.2 to 0.7 s). Before, the effects' background builds were still compiling on the same CPU threads when the scene opened; the first frames waited for the CPU, not for their own pipelines.
- On the very first start a first use still stops the editor for one to two seconds per effect (3 s for the 3D scene), as before the fix.

Limits: one scene on one machine (WSL, 12 threads), on Linux. R5 in QEMU (`run-mem.sh firstuse`) is not measured.

### Round 1 against round 2

Round 1 measured 1497 MiB resident for `vulkan` at "scene", round 2's "before" 1418 MiB, with the same plug-in and project (both unchanged since round 1, `git log`). The "before" build of 20 Dec gives 1417, 1416 and 1412 MiB in three runs, so round 2's figure holds and round 1's is not reproduced. Mesa and LLVM did not change between the rounds (WSL's dpkg log: `mesa-vulkan-drivers` 26.0.8-1ubuntu0.3 since 27 Aug). Round 1 ran godot-r5 `c58c9f7`, round 2 a build with debug symbols for the heap trace; why round 1 was 80 MiB higher is not found out.

## Next

- The same test on R5 in QEMU (`run-mem.sh`, and `run-mem.sh firstuse`), with and without the fix, to put the R5 numbers in the same tables.
