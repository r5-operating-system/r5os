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
| `include/linux/scatterlist.h` | Lists of pieces of memory for a card | FreeBSD, BSD-2-Clause |
| `include/r5_memory.h`, `src/r5_memory.c` | Small memory, caches, pages, mappings, giving memory back | R5, MIT |
| `include/r5_xarray.h`, `src/r5_xarray.c` | From a number to a pointer: xarray, IDR, IDA, radix tree | R5, MIT |
| `include/r5_tree.h`, `src/r5_tree.c` | Ordered trees, trees of ranges, hash tables, lists with one link | R5, MIT |
| `include/lx/device.h`, `src/device.c` | Devices, what is given back by itself when a device goes, counted objects, who uses the card | air/OS, MIT, with repairs |
| `include/lx/pci.h`, `src/pci.c` | Finding cards, their configuration, the bridges above them, their state over a reset | air/OS, MIT, with repairs |
| `include/r5_pci_numbers.h` | Numbers of the PCI standard by Linux's names | R5, MIT |
| `include/r5_io.h`, `src/r5_io.c` | Registers: reading, writing, mapping, waiting for one | R5, MIT |
| `include/r5_dma.h`, `src/r5_dma.c` | Addresses of memory for a card | R5, MIT |
| `include/r5_irq.h`, `src/r5_irq.c` | Interrupts | R5, MIT |
| `include/r5_user.h`, `src/r5_user.c` | Copies from and to the memory of the program that calls | R5, MIT |
| `include/r5_file.h`, `src/r5_file.c` | Files as drivers know them, their pages, numbers for them, firmware | R5, MIT |
| `include/linux/dma-buf.h`, `sync_file.h`, `src/dma-buf.c`, `sync_file.c` | Sharing a buffer or a fence | FreeBSD, BSD-2-Clause, changed |
| `include/r5_layer_haiku.h` | What the memory and the addresses for a card need from Haiku, on top of `lx/haiku.h` | R5, MIT |
| `src/r5_support.c` | Messages and text | R5, MIT |

A Linux "spinlock" is a Haiku mutex here, because no code of the core runs inside an interrupt: the interrupt wakes a thread.

## Memory

R5's own, because air/OS's works differently from Linux in three places that a driver leans on:

- **Pages next to each other.** Linux has one table with an entry for every page of RAM, so `page + 1` is the next page, also when that came from another allocation. R5 has that table too. Only the parts in use take memory. air/OS makes the entries per allocation.
- **Giving memory back.** A driver keeps memory it can miss and says how to take it. R5 asks for it when an allocation fails and when Haiku says that memory is low. air/OS never asks. An allocation that waits for memory does not wait for a lock, and one inside such a request does not start another.
- **Tables from numbers to pointers** are a tree with 64 places per node. air/OS has one sorted row and moves all that comes after it at every change.

## The card

- **Addresses for a card** come from Haiku's DMA module (`<DMA.h>`). air/OS gives the card the address of the memory itself, which is wrong as soon as an IOMMU translates. Without an IOMMU that translates it is still that address, and nothing is called. With one, the card reaches only what is mapped, and a list of which one piece fails is undone. Memory that the card cannot reach is refused; Linux would copy it.
- **An interrupt** counts and wakes a thread, and the driver's handler runs there. That works only for an interrupt that the card sends as a message (MSI). One over a line keeps coming until the handler has run, so it is refused with a line in the log.
- **A card is never switched off** to save power. Who uses it is counted, because drivers ask, and a use that is given back twice is reported.
- **Left out of air/OS's files**, because neither AMD's nor Intel's core needs it: MSI-X, module parameters, VGA arbitration.

## Files and sharing

A "file" of these drivers is an object with a count and a release function. **None of them is a file of Haiku, and no program gets one.**

- **A program gets a token of R5's.** The drivers themselves pass files on by number. So the layer has numbers, for its own use: R5's shell calls the driver, takes the file from the number and gives a token for it. A number belongs to one team, and all of a team's numbers go when the team goes. This way the drivers' own code for sharing stays as it is. The shell is step L3.
- **The release of a file runs on another thread**, as on Linux, because drivers let go of a file while they hold a lock that its release takes.
- **The pages of a file** come when they are asked for and are given back when the driver says so or the file goes. There is no swap: what a card may use stays in RAM. A driver that has to give memory back can empty a file while another thread asks for a page of it.
- **A program's memory** is checked over the whole length, always. An address of the kernel is refused and there is no switch for it. A copy that fails leaves zeros and not what was there. The copies that may not wait for a page copy nothing; the drivers then take their other way.
- **Sharing a buffer** stands on Linux's own `dma-resv.c`, which is MIT and comes with the core, so it is not copied here. A driver that is told when a buffer moves does not hold it in place; one that is not told does, and waits until the other driver's copies are done.
- **Firmware** comes from `data/firmware`, first from `non-packaged`, then from the system.
- **Not offered:** a program's own memory as a buffer of the card (#5281). It stays off through the drivers' own build options, and they answer that they cannot.

## What R5 repaired

- **RCU could wait for ever.** air/OS counts all readers together and waits for zero, which never comes while readers overlap. R5 has two counters.
- **A wound/wait lock read the holder's context**, on the stack of another thread that may be gone. R5 keeps the age in the lock. The interruptible form now ends at a signal.
- **Some fields were read without their lock**, in the RCU queue and the timers.
- **Fences.** The error of a fence is now the error of the array it is in. A fence that goes away unsignalled now wakes who waits for it, with an error and a line in the log. FreeBSD's files do neither.
- **Waiting for an interrupt could end too early.** air/OS only looked whether the handler was running. An interrupt that had come, but whose thread had not started yet, was handled after the wait. R5 counts what came and what was handled.
- **An interrupt could be freed while another thread waited for it.** It is counted now.
- **Giving back a closed group of a device's things** also gave back what was added after it.
- **The state of a card over a reset** was not kept. It is saved and put back now: the addresses before the bit that switches them on, and the message of the interrupt that is in use.
- **Small ones:** a parent stays until its last child is gone; the names of objects are freed; the list of buses and cards is freed at the end.
- **Sharing a buffer.** In FreeBSD's file an attach that failed halfway stayed in the list, and a driver that is told about moves held the buffer in place all the same.
- **An array of fences** had an argument more than Linux 7.3 gives. Linux's `dma-resv.c` would not build; that is how it was found.
- **An array could be done without its error.** Who asked an array whether it was done, just before its own work ran, saw no error. That was in R5's own change.
- `time64_to_tm()` used a value of which only half was set. No caller; left out.

## Tests

`scripts/test-linux-layer.sh` builds the files on a PC, twice, and runs them without a card: once with a check of the memory, once with a check for threads that get in each other's way. It also reads which headers the compiler opened and refuses a GPL one. `host.c` in `scripts/linux-layer-test/` stands in for Haiku, `host_card.c` for a card (a PCI bus, registers, an interrupt and an IOMMU that knows only what was mapped), and `host_user.c` for a program's memory and the firmware files.

The trees and tables do thousands of random steps next to a plain array that must give the same answers. With `LINUX_SRC=<Linux's source>` the script also builds two unchanged files of Linux 7.3 on the layer, both MIT. `drm_mm.c` gives out a card's addresses for Intel and AMD, and its answers are compared in the same way. `dma-resv.c` keeps the lock and the fences of a buffer; two made-up drivers share one on it. **Sharing a buffer is only tested with `LINUX_SRC`.** These files are not in this repository.

## Still to come

`lx_haiku_*()` on Haiku's kernel, showing a buffer in a program's memory (`mmap`), R5's own `drm_device.h` and `drm_managed.c`, and the rest of the names in `docs/design/gpu-linux-core/i915-7.3.11-names.tsv`.

Known and open:

- RCU's work is not done if its thread cannot start.
- `mutex_lock_interruptible()` does not end at a signal.
- A work queue has at most four threads.
- With an IOMMU that translates, a card has 2 GiB of addresses, so a driver that maps all its memory at once can run out. That is a limit of R5's IOMMU code.
- A graphics card cannot be reset through PCI (`pci_reset_function()`), and the size of its window cannot be changed (resizable BAR). Drivers go on without both.
