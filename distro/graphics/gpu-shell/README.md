<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# The shell: R5's GPU calls on top of another core

For the proof in `docs/design/GPU-LINUX-CORE.md`, section 7 (step L3). `amdgpu` is not connected yet; Intel's `i915` is, on a PC and on a made-up card only. It is not in an image.

A program talks to a graphics card with the calls in `r5_gpu.h`. In R5's own drivers `r5_gpu_core.cpp` answers them, and does the work itself: page tables, queues, fences. A core that comes from a card's maker does that work too, so the shell only does what is R5's: it checks what a program sends, keeps R5's numbers and sync objects, shares buffers with app_server, and clears up after a program.

| File | What |
|---|---|
| `r5_core.h` | What the shell asks of a core, in plain C. It names nothing of Linux and nothing of Haiku |
| `Shell.h` | The classes: `Card`, `File` (one time that a program opened it), `Job`, `Memory`, `SyncObject` |
| `Card.cpp` | Opening, closing, contexts, the thread that looks after what is done |
| `File.cpp` | An open file, and copies from and to its program |
| `Buffers.cpp` | Buffers, and sharing |
| `Addresses.cpp` | Which buffer a file has at which address |
| `Jobs.cpp` | Taking a job from a program |
| `Queue.cpp` | The queue in front of the core, and what happens when a job is done |
| `Sync.cpp` | Waiting and sync objects |
| `FencePage.cpp` | The page where a program reads how far its jobs are, without a call |
| `Info.cpp` | What the card is and how busy it is |

A driver makes a `Card` with its core's `r5_core_ops`, calls `Init()`, and passes on open, free and control (`distro/graphics/gpu-driver/`).

A core may have to make something for each thread that calls it. The shell asks for that first (`enter()`), where a call comes in. Without memory the call says `B_NO_MEMORY`; closing a file waits.

## The queue

A program may give a job that waits for something nobody has given yet. A core cannot keep such a job, so it stays in the shell, with everything that the file gives for the same ring after it. A job goes to the core as soon as all it waits for has gone there; the core waits for the rest. R5's own core gives a job to the ring only when all it waits for is done.

## What a core may refuse

A core says in `r5_core_facts` what it cannot do, and the shell refuses that in the call that asks for it, with `B_NOT_SUPPORTED` and before anything has changed. A refusal that comes only when the job goes to the core would lose the file.

- **`whole_buffers`:** a file has a buffer at one address and all of it (its size in whole pages). `VA_MAP`, and `VA_REPLACE` when it maps, refuse a part of a buffer and a second address. It counts per buffer: two handles of one buffer have one address together. Unmapping at the old address and mapping at a new one works, also while a job runs that uses the old one; a job for the new address then waits until that one is done. The commands of a job must lie in one buffer.
- **`max_ibs`:** the pieces of commands in one job. `CS_SUBMIT` refuses more before the job gets a number.

A job takes the addresses at the moment it goes to the core. So a buffer that is unmapped while a job for it still waits in the queue is not there for that job. R5's own core does the same.

## How much a program may hold

Memory is the limit, not a number of buffers. The memory of the computer that a card uses stays locked, so all programs together have half of it, as in Linux (`ttm_device.c`). The last 1 GB of that half is only for app_server; with less than 4 GB in the computer that is a quarter of all. A program that asks for more gets `B_NO_MEMORY`, and app_server still gets its part. What app_server does not use of the rest, programs may.

- app_server is known by its path and because it runs as root, when it opens the card. A child of it counts as a program.
- A buffer costs the kernel something too, whatever its size. 8 KB is counted for that (`kBufferCost`; 5635 bytes were measured with `i915`). All buffers together may cost 1/32 of the memory, and a quarter of those places is for app_server. With 8 GB that is 32768 buffers, 24576 of them for programs. It is there for a program with a fault, not for a normal one.
- `GET_INFO` gives what this file may hold (`gtt_bytes`): the half for app_server, the half without that part for a program. `GET_ACTIVITY` gives the half (`shared_total`).
- The card's own memory is counted apart. A file may have all of it.
- The largest buffer follows from this. The core may have a lower limit.
- The log says once at the start what the limits are, once per file that it met one, and each time that app_server holds 64 MB more than ever before.

The limit counts for each card. Two cards with a shell of their own may lock all memory together (#6402).

## What is different from R5's own core

The same calls get the same answers, except here:

- A buffer that was given away and that nobody took goes after five seconds. R5's own core looks only at the next time that something is given away or taken.
- A program may destroy a sync object while a job in the queue still waits for it. The wait then stands for the job that it meant. In R5's own core the file is lost.
- A wait on a file that is lost meanwhile says so (`ECANCELED`). One call can still say `B_OK`: `SYNCOBJ_WAIT_LIST` looks at the objects first, and those are signalled just before the file counts as lost.
- A job that hangs after its context was destroyed does not lose the file. The next context works. In R5's own core a hang loses every file that has a context at that moment. When the core has to make its own context again and cannot, `CTX_CREATE` says `ECANCELED` and tries again the next time.
- `FENCE_WAIT` and `SYNCOBJ_WAIT` end when the program is killed.
- The 32 areas without contents (`VA_PRT`) are counted per file.
- The limits on memory are the same rule. R5's own core also counts the handles of shared buffers as places.
- The core finds out that the card hangs, not the shell.
- `RING_FILL` always gives a ring of 1024 dwords. The shell does not know the real one.
- `IH_COUNTS` only counts how often the shell was woken. The interrupts belong to the core.
- `GET_COUNTERS` does not count the pages, page tables and address spaces of the core.
- The calls that only test R5's own driver (self-tests, `STAGE`, `DEBUG_SWITCH`, `LOG_REGS`) say `B_NOT_SUPPORTED`.
- A ring that stays full loses the file after 100 ms, but only when nothing on that ring and nothing of that file runs. A core from a card's maker takes fewer jobs at once than R5's own.

**Places for jobs** (2 Jan 2027). A job that waits in the queue takes one of the places of its ring: 64 on ring 0 and 16 on every other ring. A file may have 16 waiting on each ring, and a team 32. app_server has 16 more places on ring 0, so programs that give jobs which wait for something that never comes cannot make its `CS_SUBMIT` wait. Such programs can still keep ring 1, or with two of them ring 0, from every other program, until the oldest job has waited 15 seconds and its file is lost. R5's own core has 64 places for all rings together, no limit per team and nothing for app_server.

**Hangs** are counted per team, also when the file is closed (`kMaxHangs`). R5's own core does not count them.

**A picture for the screen** (`SCANOUT_BO`) comes from the core, when the core has the screen (`scanout()` in `r5_core.h`). The shell checks that app_server asks, counts the buffer like every other and gives it an address. `amd_gpu` and `intel_gpu_screen` have it. `intel_gpu` leaves the screen to `intel_extreme`, so it answers `B_NOT_SUPPORTED`.

`Card::Sleep()` waits until the core has no job left and nobody reads a sensor, and `WakeUp()` goes on with those that wait. In between the core is not called; a sensor is then "busy".

Left out for now: the list of buffers with a job that the design wants for `i915`. Without it every job of `i915` names all buffers of the file. That is right, and slower with many buffers. The list changes `r5_gpu.h`, so it comes only when it is measured.

## Programs that come and go

A core may keep something per program. `team_gone()` tells it that a program has no file left. A child that uses a file of its parent after `fork()` counts too. The shell forgets a child that has ended when the next one comes. While that call runs, the program cannot open the card again, so the core needs no lock for it.

The fence page of a program stays until the program ends, also when it has no open file. A program that opens and closes the card many times keeps one area.

## When the computer goes off

app_server and other programs still run when the drivers are told that the computer restarts or goes off. `Rest()` closes the shell before the core stops the card: every new call says `ECANCELED`, every wait ends as when the card is gone, and it answers when no call is in the core any more. It waits until the time that the driver gives, and not longer. A file that a program closes after that is left as it is. The driver closes the node of the screens in the same way (`Screen.cpp`).

## Tests

`scripts/test-r5-shell.cpp` gives the same random calls to R5's own core and to the shell, each on a made-up card, and compares every answer, every fence page and every counter. After that it tries by itself what the two do differently, and what happens at a hang, when the card is gone, with addresses that are not the program's, and at the limits. It runs with the other host tests.

`scripts/linux-layer-test/shell.cpp` has six programs with threads of their own and an app_server, on a card made with the layer. They give chains of jobs on two rings and know what their buffer must hold afterwards. About half of them end in the middle of it, some jobs hang, and in the last rounds the card goes. At the end no file, buffer, fence or area may be left. Once the computer goes off while four programs are at work, and after that a call to the card is a fault. Before that, one program opens and closes the card on two threads, sometimes in vain, and the card checks that the program really has nothing when it hears so. It runs with `scripts/test-linux-layer.sh`, once with a check of the memory and once with a check for races.

`scripts/test-linux-i915.sh` puts Intel's own driver under it (`distro/graphics/linux-layer/README.md`).
`scripts/check-linux-layer-haiku.sh` compiles the shell with Haiku's compiler and links it against the kernel.

**All of this is on a PC.** On a real card the shell has run once, with `i915` under it (29 Dec 2026, `CHANGELOG.md`).
