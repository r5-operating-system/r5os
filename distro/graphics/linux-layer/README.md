<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# The layer under a Linux graphics core

For the proof in `docs/design/GPU-LINUX-CORE.md`. It is not in an image and no driver uses it yet. AMD and Intel use the same layer; NVIDIA's driver has its own.

A driver file of Linux asks for headers and functions of Linux's kernel. The layer answers, and does the work with Haiku's kernel. **No file here, and no file it includes, is under the GPL.**

R5's own files are here. What comes from others, with its own notices and style, is in `distro/third_party/linux-layer/`.

| File | What | From |
|---|---|---|
| `include/r5_linux.h` | Types, bits, lists, errors: what the small Linux headers have. Included first, so those header names can be empty files | R5, MIT |
| `include/lx/haiku.h` | The few functions that the rest needs from Haiku | air/OS, MIT |
| `include/lx/`, `src/lock.c`, `sched.c`, `wait.c`, `timer.c`, `workqueue.c` | Locks, threads, waiting, timers, work | air/OS, MIT, with repairs |
| `include/linux/dma-fence*.h`, `src/dma-fence*.c` | Fences | FreeBSD, BSD-2-Clause, with the names Linux 7.3 added |
| `src/r5_support.c` | Messages and small memory | R5, MIT |

A Linux "spinlock" is a Haiku mutex here, because no code of the core runs inside an interrupt: the interrupt wakes a thread.

## What R5 repaired

- **RCU could wait for ever.** air/OS counts all readers together and waits for zero, which never comes while readers overlap. R5 has two counters.
- **A wound/wait lock read the holder's context**, on the stack of another thread that may be gone. R5 keeps the age in the lock. The interruptible form now ends at a signal.
- **Some fields were read without their lock**, in the RCU queue and the timers.
- `time64_to_tm()` used a value of which only half was set. No caller; left out.

## Tests

`scripts/test-linux-layer.sh` builds the files on a PC, twice, and runs them without a card: once with a check of the memory, once with a check for threads that get in each other's way. It also reads which headers the compiler opened and refuses a GPL one. `scripts/linux-layer-test/host.c` stands in for Haiku.

## Still to come

`lx_haiku_*()` on Haiku's kernel, memory and pages, PCI, interrupts, files, sharing buffers, and the rest of the names in `docs/design/gpu-linux-core/i915-7.3.11-names.tsv`.

Known and open: an array of fences does not pass on the error of a fence in it, and a fence that goes away unsignalled does not wake who waits for it. FreeBSD's files are the same. Both are settled before a core uses them.
