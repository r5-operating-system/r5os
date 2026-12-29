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
| `include/lx/`, `src/lock.c`, `sched.c`, `timer.c`, `workqueue.c` | Locks, threads, timers, tasklets | air/OS, MIT, with repairs |
| `include/linux/dma-fence*.h`, `src/dma-fence*.c` | Fences | FreeBSD, BSD-2-Clause, with the names Linux 7.3 added |
| `include/linux/scatterlist.h` | Lists of pieces of memory for a card | FreeBSD, BSD-2-Clause |
| `include/r5_memory.h`, `src/r5_memory.c` | Small memory, caches, pages, mappings, giving memory back | R5, MIT |
| `include/r5_xarray.h`, `src/r5_xarray.c` | From a number to a pointer: xarray, IDR, IDA, radix tree | R5, MIT |
| `include/r5_tree.h`, `src/r5_tree.c` | Ordered trees, trees of ranges, hash tables, lists with one link | R5, MIT |
| `include/r5_bits.h`, `src/r5_bits.c` | Counting and finding bits, fields of a register, maps of bits | R5, MIT |
| `include/r5_rcu_list.h` | Lists that are read without the lock | R5, MIT |
| `include/r5_text.h`, `src/r5_text.c` | Text, numbers in text, plain memory, numbers by chance | R5, MIT |
| `include/r5_system.h`, `src/r5_system.c` | Who calls, the numbers of calls, not too many messages, who wants to be told; and empty names for what Linux has to find faults | R5, MIT |
| `include/drm/drm_device.h`, `drm_managed.h`, `src/r5_drm_managed.c` | The description of a graphics card, and what goes away with it | R5, MIT |
| `include/r5_machine.h`, `src/r5_machine.c`, `include/asm/cpu_device_id.h` | The processor: what Haiku's kernel knows of it, its caches, work on every one of them, calculating with fractions | R5, MIT |
| `include/r5_absent.h` | What is not there, with the answer that a driver expects then: devices inside a card with a driver of their own, Linux's logs and settings | R5, MIT |
| `include/r5_i915_config.h` | What Linux's build would ask about `i915`, as numbers | R5, MIT |
| `no_screen/r5_drm_no_screen.c`, `r5_i915_no_screen.c`, `i915/*.h` | "There is no screen", and empty files in the place of three GPL headers of `i915` | R5, MIT |
| `include/r5_amdgpu_config.h`, `amdgpu/r5_amdgpu_no_screen.c`, `amdgpu/amdgpu_vkms.h` | The same two things for `amdgpu` | R5, MIT |
| `include/drm/drm_gem_ttm_helper.h`, `drm_writeback.h` | Showing a buffer of TTM to a program; and that no picture is written back to memory | R5, MIT |
| `src/r5_ttm_range.c` | Addresses in a row for TTM, on Linux's `drm_mm.c`. Only `amdgpu` asks for it | R5, MIT |
| `include/r5_fifo.h`, `src/r5_fifo.c` | A row of bytes between two threads | R5, MIT |
| `include/r5_i2c.h`, `src/r5_i2c.c` | The slow bus on a card, for a chip that measures or remembers | R5, MIT |
| `include/r5_acpi.h` | Tables of the firmware | R5, MIT |
| `include/r5_trace.h` | Linux's marks for a trace, as nothing | R5, MIT |
| `include/drm/drm_lease.h`, `drm_accel.h` | Says that there are no leases of screens and no cards that only calculate | R5, MIT |
| `include/lx/device.h`, `src/device.c` | Devices, what is given back by itself when a device goes, counted objects, who uses the card | air/OS, MIT, with repairs |
| `include/lx/pci.h`, `src/pci.c` | Finding cards, their configuration, the bridges above them, their state over a reset | air/OS, MIT, with repairs |
| `include/r5_pci_numbers.h` | Numbers of the PCI standard by Linux's names | R5, MIT |
| `include/r5_io.h`, `src/r5_io.c` | Registers: reading, writing, mapping, waiting for one | R5, MIT |
| `include/r5_dma.h`, `src/r5_dma.c` | Addresses of memory for a card | R5, MIT |
| `include/r5_irq.h`, `src/r5_irq.c` | Interrupts | R5, MIT |
| `include/r5_user.h`, `src/r5_user.c` | Copies from and to the memory of the program that calls | R5, MIT |
| `include/r5_file.h`, `src/r5_file.c` | Files as drivers know them, their pages, numbers for them, firmware | R5, MIT |
| `include/r5_mmap.h`, `src/r5_mmap.c` | Buffers in a program's memory | R5, MIT |
| `include/linux/dma-buf.h`, `sync_file.h`, `src/dma-buf.c`, `sync_file.c` | Sharing a buffer or a fence | FreeBSD, BSD-2-Clause, changed |
| `include/r5_layer_haiku.h` | What the memory and the addresses for a card need from Haiku, on top of `lx/haiku.h` | R5, MIT |
| `src/r5_wait.c` | Wait queues, completions | R5, MIT |
| `src/r5_work.c` | Work queues, delayed work, workers with one thread | R5, MIT |
| `src/r5_support.c`, `r5_format.c` | Messages and text, and the formats that only Linux writes (`%pe`, `%pV`, `%*ph`) | R5, MIT |
| `haiku/Haiku.cpp`, `Pci.cpp` in `distro/third_party/linux-layer/` | `lx/haiku.h` on Haiku's kernel: locks, waiting, threads, PCI, interrupts, firmware | air/OS, MIT, with repairs |
| `haiku/Memory.cpp`, `Dma.cpp`, `Mmap.cpp`, `Machine.cpp` | The same: pages, mappings, addresses for a card, start and end, buffers in a program's memory, processors | R5, MIT |

A Linux "spinlock" is a Haiku mutex here, because no code of the core runs inside an interrupt: the interrupt wakes a thread.

## Memory

R5's own, because air/OS's works differently from Linux in three places that a driver leans on:

- **Pages next to each other.** Linux has one table with an entry for every page of RAM, so `page + 1` is the next page, also when that came from another allocation. R5 has that table too. Only the parts in use take memory. air/OS makes the entries per allocation.
- **Giving memory back.** A driver keeps memory it can miss and says how to take it. R5 asks for it when an allocation fails and when Haiku says that memory is low. air/OS never asks. An allocation that waits for memory does not wait for a lock, and one inside such a request does not start another. Small memory goes the same way: first without waiting, then the drivers are asked, and only then it waits. Whole pages too: when the drivers have nothing to give, it waits up to two seconds for the page daemon. Who says that it cannot wait gets "no" at once.
- **Memory of `kmalloc()` is not for a card.** On Linux a driver may ask for its physical address. Here only pages and `dma_alloc_coherent()` have one; for other memory there is a warning and no address.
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

## A buffer in a program's memory

A program that maps a buffer gets an ordinary area of Haiku. It is empty at first. When the program touches a page, the kernel calls the layer, and the driver's own handler puts pages there.

- **The driver holds the lock of the buffer while it does that.** To move a buffer it takes the same lock, and first takes the pages away in every program (`unmap_mapping_range()`). So no program sees a page that the driver gave back. The pages are not put there later, after the handler, as that would leave a moment in between.
- **One mapping can have more areas**, after a fork or when a program unmaps a part in the middle. To the driver it stays one, until the last area is gone.
- **The type of memory** goes with the page. The place where the kernel sees all memory follows as long as a program sees the page, so no page has two types. A driver that keeps pages of one type in a pool (`set_pages_array_wc()`) uses the same count.
- **A program can change its rights** for the whole buffer, up to those it asked for. The pages go and come back with their own type.
- **A handler that has to wait** lets go of the program's memory first, so that other threads go on, and the program then tries again.
- **When the driver goes**, `lx_haiku_unmap_files()` deletes all these areas in all programs first. R5's shell calls it before it stops the driver (step L3).
- **Refused:** a lock between programs in such a buffer, uncached disk access to it, a debugger's look at it, and other rights for a part of it. Those need a page that stays where it is. A program that touches a page that the driver does not have gets `SIGSEGV`, not `SIGBUS`. A driver that maps everything when the program asks, without a handler, is refused with a warning; AMD's and Intel's do not.
- **Not checked:** whether a page that is shown with the usual type has another type elsewhere.

## There is no screen

`intel_extreme` and `radeon_hd` keep the screen, so the screen half of DRM and the screen code of `i915` are not built. Two files answer the names that the rest calls. Both are compiled with Linux's own headers, so the compiler compares every declaration.

- **`r5_drm_no_screen.c`** is for every driver. A program that asks about a screen hears `EOPNOTSUPP`, as Linux says for a card without one. A driver that still says it has a screen (`DRIVER_MODESET`) is refused with a line in the log.
- **`r5_i915_no_screen.c`** is for `i915`, which knows cards without a screen. It does the same as Linux's code then: an empty description, and `DRIVER_MODESET` off. There is no code here that can write a register. The memory that the firmware keeps for graphics is reported as empty, because R5's first picture is in it.
- **The screen's interrupts are not answered here.** `intel_extreme` keeps the only handler of the card (design, section 5). `i915`'s own handler must not be installed next to this: a screen interrupt would come again and again. That is for step L3.

- **`r5_amdgpu_no_screen.c`** is for `amdgpu`, which expects a block for the screen in its list of parts. It gets one that does nothing.

## Haiku's side

The C files know nothing of Haiku. They call `lx_haiku_*()`, and only the six C++ files in the two `haiku/` folders know its kernel. A driver calls `lx_haiku_init()` first and `lx_haiku_exit()` last. Five things are not as in air/OS:

- **An allocation does not wait for pages.** Haiku's call for a run of pages waits until there are enough. The layer wants to hear "no", because it then asks the drivers to give memory back. So it first asks whether the pages are there. If others take them in between, it still waits.
- **Pages count as memory in use.** Without that Haiku promises programs memory that a card already has.
- **Mapped pages get the type that was asked for.** Haiku refuses a list of loose pages with any type but the usual one, and air/OS then maps them with the usual one without saying so. A card would read old data. R5 changes the type afterwards with the kernel's own `vm_set_area_page_memory_type()`. That also changes the place where the kernel sees all memory, so no page has two types at once (`docs/KERNEL.md`), and puts it back when the mapping goes. One page can have more mappings of one type. A mapping of a third type is refused, with the reason in the log.
- **A copy between two addresses of the kernel is refused** here too, and not only in the C files. In air/OS it is a plain copy.
- **Trying a read/write lock for writing never waits.**

**A name that Haiku's kernel also has goes wrong without a word.** An add-on that calls it gets the kernel's function, also when it has its own. The layer had two, `add_timer()` and `close_fd()`; they have another name now. `scripts/check-linux-layer-haiku.sh` looks for such names, and the core of a driver needs that look as well (step L2).

Only for x86_64, where the kernel sees all memory at one place. A card is looked for in PCI domain 0 only.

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
- **Work.** One item could run on two threads at once, and waiting for or stopping an item that queues itself again could last for ever. R5 wrote this part itself. An item runs once at a time on all queues together, and while somebody stops it, it cannot be queued.
- **Time.** A wait of more than 71 minutes ended at once, because its length was kept in 32 bits. A timer set to "as late as possible" went off immediately. `timer_shutdown()` did not keep a timer from starting again.
- **A sleep could end at once**, although nobody woke the thread. A wake-up that came just before the thread went on without sleeping stayed behind, and ended the next sleep. A sleep now looks whether it was really woken.
- **Counting semaphores** could leave one of two waiters asleep although there was one for each.
- **`downgrade_write()`** let another writer in between, and a writer could also take its own lock for reading by `down_read_trylock()`, which Linux refuses.
- **`kfree_rcu()` without memory** waited for the readers, also when it was called by one. It needs no memory now.
- **Waiting without sleep.** A reader of a sequence counter and the wait for a tasklet kept the processor busy until the other thread was done, which may need that processor. They sleep after a moment.
- **A task** stays as long as somebody holds it, and parking a thread twice in a row works.
- **The end.** Haiku could still ask for memory while the layer went away, and an RCU callback that queued another one was forgotten. Both are waited for.
- **Finding cards by their base class** compared the wrong bits.
- `time64_to_tm()` used a value of which only half was set. No caller; left out.

## Tests

`scripts/test-linux-layer.sh` builds the files on a PC, twice, and runs them without a card: once with a check of the memory, once with a check for threads that get in each other's way. It also reads which headers the compiler opened and refuses a GPL one. `host.c` in `scripts/linux-layer-test/` stands in for Haiku, `host_card.c` for a card (a PCI bus, registers, an interrupt and an IOMMU that knows only what was mapped), `host_user.c` for a program's memory and the firmware files, and `host_mmap.c` for a program that uses buffers of the driver.

The trees and tables do thousands of random steps next to a plain array that must give the same answers. With `LINUX_SRC=<Linux's source>` the script also builds unchanged files of Linux 7.3 on the layer, all under a free licence, and tests what stands on them. `drm_mm.c` gives out a card's addresses for Intel and AMD, and its answers are compared in the same way. `dma-resv.c` keeps the lock and the fences of a buffer; two made-up drivers share one on it. **Sharing a buffer is only tested with `LINUX_SRC`.** These files are not in this repository.

All 25 shared files of the list are in it: DRM without its screen half, TTM and `buddy.c`. A made-up driver runs on DRM (`core.c`): the card comes, programs open it, ask what it is, make buffers and fences, pass a buffer to each other, and the card goes while they have it open. Eight threads do that at once.

TTM is the part that decides where a buffer is: in the card's memory or in the computer's. `ttm.c` is a made-up driver for a card with 256 KiB of its own. Buffers go between all places and into files and keep what is in them, make room for each other, and stay when they are held. The processor copies them in one round and the card in the other, and then the next thing starts before the copy is done. A program goes on using a buffer while it moves, and reads zeros after the card was pulled out. Eight threads want the memory at once. The made-up card with an IOMMU, and the `edu` card, use pages that TTM gave them. Not tested: `ttm_backup.c`, which neither `i915` nor `amdgpu` calls.

TTM copies a whole buffer object and then empties a part that another thread may be changing (`drm_vma_node_reset()`). The check for threads finds that. It is so in Linux too and does no harm, so the script leaves that one function out of the check.

`promises.c` tests what a driver counts on without a word about it: that something has really stopped, that a wait ends in time, that nothing runs twice at once. Eleven of the repairs were taken out again one by one, and the tests failed each time.

`scripts/check-linux-layer-haiku.sh` compiles the layer with Haiku's compiler and headers and links it against the kernel, as an add-on. It stops at a call that the kernel does not have and at a name that both have. It also stops at a function that takes more than 1.5 KiB of the 16 KiB of stack that a thread of the kernel has. With `LINUX_SRC` it does the same with the 158 files of `i915` and the 363 of `amdgpu`, each in the folder that Linux has for it (`CORES=amdgpu` for one of the two), and it checks the licence of every file that the compiler read.

With `-o <folder>` it makes two more things: a driver with the same tests, and a program that starts them. They run in R5's own kernel, on Haiku's side of the layer. The kernel has to be of this branch or later. `kernel.cpp` counts what the layer takes and gives back, `run.cpp` is the program whose memory is read, a second program that shares buffers of a card with it (each has memory, numbers for files and handles of its own), that gets a signal and that uses the buffers, and `qemu_card.c` drives the `edu` card of QEMU: registers, 200 interrupts, and copies to and from memory of all three types. `scripts/linux-layer-root.sh` says how to start it in QEMU. On 28 Dec 2026 all tests of that day passed there, once without an IOMMU and once with an AMD IOMMU that translates the card. The part for buffers in a program's memory passed there on 29 Dec 2026, in the same two ways. On that day the driver on Linux's DRM failed there without an IOMMU, and the rest passed. The test was wrong: the part that shares a buffer ran in a thread of the kernel, which has no program's memory. On a PC the stand-in for Haiku gave it that memory anyway; now it refuses, and the part runs in a program of its own. With an IOMMU R5 did not get to its desktop that time ([#5986](https://github.com/r5-operating-system/r5os/issues/5986)). All tests of before ran there in three rounds; the memory of the layer did not grow from round to round. R5's own `drm_device.h` and `r5_drm_managed.c` and Linux's own `drm_vma_manager.c` passed there on the same day. The driver on Linux's DRM, the one on TTM and the small names of `names.c` passed there on 29 Dec 2026, in both ways, three rounds each. `amd.c`, the addresses in a row of `r5_ttm_range.c` and the shell have only been tested on a PC. Two longer runs are off by default: one repeats every part on its own to find a leak, the other measures only what buffers in a program's memory leave behind. `scripts/linux-layer-root.sh` says how to choose them, and `scripts/linux-layer-memory.py` reads the numbers from the log. Intel's IOMMU and a real card have not been tried.

Buffers in a program's memory lower the free memory by about 3 MiB a round. That is not the layer: it is page tables of the program. Haiku gives each new area an address of its own, a table of 4 KiB covers 2 MiB of addresses, and the kernel frees a table only when the program ends. The short run in QEMU on 29 Dec 2026 showed it with areas that the layer had nothing to do with, and all of it came back when the program was gone. The numbers are in `CHANGELOG.md`; the kernel's side is [#6393](https://github.com/r5-operating-system/r5os/issues/6393).

`amd.c` tests what only `amdgpu` asks for: the row of bytes over its end and over the highest number, the bus with limits and another user, the calendar, maps of bits at every place, and the small names. `ttm.c` tests R5's addresses in a row. Of 47 faults put in on purpose the tests found 37 at once and seven after we made them stricter. Of the other three, two change nothing, and one loses a little memory when memory runs out in a rare place. These tests have only run on a PC.

`shell.cpp` and `shell_card.c` test R5's shell on the layer; `distro/graphics/gpu-shell/README.md` describes them.

## Still to come

The rest of step L2: `i915` as a driver that R5 can load. `check-linux-layer-haiku.sh` compiles and links it against Haiku's kernel, 158 files with 1.4 MB of code. **Nothing of `i915` has run.** Two things were found by building it with Haiku's own compiler and headers: Haiku's kernel has a `cancel_timer()` too, so `i915`'s own is called `i915_cancel_timer()` in the build; and the layer did not say that it is for x86, so files of Linux left out what only that processor needs.

**`amdgpu` compiles and links too**, 370 files with 4.7 MB of code, of which 363 are Linux's own files of it. Nothing of it has run, and step L5 comes after the Intel test. What is left out and what is missing is in `docs/design/gpu-linux-core/README.md`.

Known and open:

- `stop_machine()` does not stop the other processors. `i915` uses it for Broxton with an IOMMU, so that must not start.
- Requests to keep the processor awake (`cpu_latency_qos`) do nothing. `i915` needs them on Valleyview, so that must not start either.
- The part of Intel's separate cards that is a device of its own (GSC) is not there, and neither is a report after a card hung.
- `down_read_interruptible()`, `down_read_killable()` and `down_write_killable()` do not end at a signal.
- The bitmap formats `%pb` and `%pbl` write only the address.
- Firmware is read without comparing its SHA-256 with a table. The design asks for that; the table comes with the core (step L2).
- A work queue has at most four threads.
- With an IOMMU that translates, a card has 2 GiB of addresses, so a driver that maps all its memory at once can run out. That is a limit of R5's IOMMU code.
- A graphics card cannot be reset through PCI (`pci_reset_function()`), and the size of its window cannot be changed (resizable BAR). Drivers go on without both.
