<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# The GPU Driver Kit: from someone else's card to a working driver

Design, 28 Dec 2026. Nothing in it is built yet. GitHub: [#4597](https://github.com/r5-operating-system/r5os/issues/4597) (the kit), [#4713](https://github.com/r5-operating-system/r5os/issues/4713) (the hardware report stick). It works out the section "GPU Driver Kit" of `docs/GPU-ARCHITECTURE.md`. The website promises: "describe the chip, fill in the hardware part, pass the tests."

## In plain words

The owner's goal (28 Dec 2026): a Linux stick gives data, the data goes into the AMD, Intel or NVIDIA driver, and the card works. With as little work per card as possible, and without borrowing laptops.

That works **per family**. Cards of one generation are driven almost the same way. A family has to be built once. After that a new card of that family is mostly data: a row in a table, and a test. For a card of a family that R5 does not have, a recording is not a driver. It is what somebody needs to write one.

| The card | What it takes | Example |
|---|---|---|
| Its family works, and the card is in the table but untested | A test on that card | AMD `1636` and `1638`: in the `radeon_hd` table, off until one is tested |
| Its family works, but the card is not in the table | Data and a test, sometimes a small fix | Intel: the table has one card, `9b41` |
| A new family of AMD or Intel | One backend, once | AMD GC 10, 11 and 12, Intel graphics version 12 and later |
| NVIDIA | One large backend and a front end, once | #4596 |

The loop for one card:

1. Someone starts their computer from **the Linux stick**. It records by itself and turns the computer off.
2. They drag one small file into a GitHub issue.
3. R5 turns that file into a table row, and **replays** the recording against R5's driver on an ordinary PC. Differences from Linux show up there, without the card.
4. The same person starts the computer from **the R5 test stick**. It tests itself and makes one small file again.
5. The tests pass: the card goes into the "Conformant GPUs" table and can be turned on by default.

## Decisions

Earlier decisions (24 Nov 2026, #4597) stay: GPU only; for R5 and outside authors; all of the kit is MIT; the package `r5_gpu_driver_kit`, in Appsolutely under Developer; the guide is an R5Book page; the recording tool is a download on GitHub Releases; the template backend is only in the kit; the results are a report file and a table, no badge.

| # | Question | Decision | By |
|---|---|---|---|
| 1 | How a recording is sent | Only through a GitHub issue | Owner, 28 Dec 2026 |
| 2 | What becomes public | Only the result: the chip description and the register list | Owner, 28 Dec 2026 |
| 3 | How somebody gets the stick | One ready image on GitHub Releases, with the source of its Linux beside it | Owner, 28 Dec 2026 |
| 4 | What is made first | The driver side (contracts, template, tests), then the recording stick | Owner, 28 Dec 2026 |
| 5 | A GitHub issue is public, so how do 1 and 2 fit | The stick makes the result itself. Only that small file goes to GitHub. The whole recording stays on the person's stick | Owner, 28 Dec 2026 |
| 6 | Must R5 own a card before its driver starts | No. A volunteer who has the card and runs the sticks counts too. A card is on by default only after a passed report from a real computer | Owner, 28 Dec 2026 |
| 7 | R5's own driver per family, or Linux's drivers | First a separate comparison, with Linux's MIT files as a third way ("Own drivers or Linux's"). Until then this design assumes R5's own drivers, as `docs/GPU-ARCHITECTURE.md`, decision 4 | Owner, 28 Dec 2026 |

Decision 6 changes a sentence of `docs/GPU-ARCHITECTURE.md`: "A new backend starts only when there is hardware to test it on." The first pull request of the kit changes it there.

## What exists (28 Dec 2026, `main` at 77058a618b)

| Part | Exists | Missing | Needs a card |
|---|---|---|---|
| Backend interface | `r5gpu/r5_gpu_backend.h`, 79 entries, used by AMD and Intel | Which are required, what each may return, a check at start | no |
| Common core | `r5gpu/r5_gpu_core.cpp`, neutral since step I2a; the policy check `gpu-core-neutral` keeps it so. One AMD log helper is left in it (`gpu_log_cu()`) | Nothing the kit waits for | no |
| Running without a card | `scripts/test-r5-rings.cpp` with `scripts/gpu-host/`: the real core on a Linux host, with a small driver that only counts. The quality checks run it | A backend that executes jobs, and one that runs in R5 itself | no |
| Tests | `r5-gpu-selftest`, `r5-gpu-isolation` (isolation, kill, pair) | They know AMD's and Intel's commands only. No report format | no, then both test computers |
| Recording | `scripts/hw-trace/`: a stick that starts by itself, records, goes on after a hang and turns the computer off | Any card, a public image, a result file | yes, both test computers |
| Masking | `mask-capture.py`: addresses, names, serial numbers in text | Values in registers, the picture of the screen, the card's BIOS | no |
| From a recording to a driver | `mmio-decode.py`, `intel-regs.py`, `reg-fields.py` | One tool for every vendor that writes the description and the first files; the replay | no |
| Guide, package | The steps in `docs/GRAPHICS.md` and `docs/design/INTEL-GPU-PLAN.md` | The R5Book page, the package, the Conformant GPUs table | no |

The text of #4597 is partly out of date. It says "about 35 ops"; there are 79. Its comment of 11 Dec says that the core leans on AMD; step I2a fixed that. It says that the capture scripts are lost; `scripts/hw-trace/capture-trace.sh` is in the repository.

## Two kinds of people

| | Has the card, does not program | Writes the driver |
|---|---|---|
| Needs | A USB stick, a GitHub account, about half an hour | C++, knowledge of the chip, R5 or Linux to build on |
| Does | Writes the stick, turns Secure Boot off, starts the computer, drags one file into an issue. Later the same with the R5 test stick | Describes the chip, fills in the hardware part, passes the tests |
| Gets | An answer in the issue, and at the end a card that works | The result file, a start of the driver, the template, the tests, the guide |
| Never has to | Type a command, find a file, judge a log | Write the parts that are the same for every card, or own every card |

The half hour is an estimate; nobody outside the project has done it yet.

## The recording stick

### What is there, and what is specific to R5's own computers

`make-laptop-stick.sh`, `stick-start.sh` and `capture-laptop.sh` already do most of it. These parts only fit the project's two computers:

| Now | For any card |
|---|---|
| "Intel" or "AMD" comes from the **processor** (`/proc/cpuinfo`), and the driver from that (`i915` or `amdgpu`) | Every display device on PCI (class `03`), each with the driver Linux would pick |
| Fixed PCI address and register list (`capture-trace.sh`, `capture-intel.sh`) | The card's own memory areas (BARs), from PCI |
| Kernel functions and their arguments of one kernel (the probes for the PSP, SMU, HuC and video) | Left out. They are for one kernel and one chip |
| Records sleep, video, touch, audio, Bluetooth | Left out. Graphics only, so no microphone, network or input |
| "Take the charger out" | Left out |
| Blacklists `amdgpu` and `i915` | Also `radeon`, `xe`, `nouveau` |
| Arch's ISO with R5's scripts beside it | R5's own small image (below) |

### What happens on the computer

1. The stick starts. There is no network: Wi-Fi, Ethernet and Bluetooth drivers are not on the image, so nothing can be sent by accident. It never mounts a disk of the computer.
2. It shows the cards it found and one sentence: what it does, how long, and that the screen goes dark.
3. It reads the card before the driver, records every register access while Linux starts the driver (mmiotrace), and reads it again.
4. It draws one cube with Vulkan and records the commands and the calls to the kernel, as `capture-intel.sh` does.
5. It makes the result file, shows how large it is and what is in it, and turns the computer off after 30 seconds.

With two cards (a laptop with Intel and NVIDIA) it records one card per start and says that it needs a second one. A start that hangs is remembered, and the next one leaves that part out, as `stick-start.sh` does now.

A card that Linux does not drive, or that is not AMD, Intel or NVIDIA, gets the description only. The recording works on 64-bit PCs only: mmiotrace exists for x86 alone (Linux `Documentation/trace/mmiotrace.rst`). ARM graphics (Mali, Adreno, V3D) need their own way and are not in this design.

### What the person must do by hand

- **Turn Secure Boot off,** and on again afterwards. Arch's images do not support it (Arch wiki, "Installation guide"). A signed Linux would start, but with Secure Boot Debian's and Fedora's kernels are locked down, and then a program may not map a card's registers (`drivers/pci/pci-sysfs.c`). The page says where to find the setting, and warns first: **with BitLocker, Windows may ask for the recovery key at the next start.** So have that key ready.
- Choose the stick in the start menu of the computer.

### Writing the stick

| On | With |
|---|---|
| Windows | balenaEtcher or Rufus. `scripts/write-stick.py` writes only to the project's own sticks, so it is not for others |
| Linux | balenaEtcher, or `dd` |
| R5 | DriveSetup, "Write image…" (it is in R5's DriveSetup; not tried with this image) |

The image is an `.img`, not an `.iso`. Rufus offers to unpack an ISO, and then the data part is gone.

**The data part must be visible in Windows.** Today it is not: Windows gives `R5TRACE` no drive letter, because the stick is an ISO hybrid (`docs/HARDWARE-BRINGUP.md`). R5's own image is a normal disk image with the data part as the first partition. This must be proven on Windows 10 and 11 before anything else of the stick is built.

## What is in the result, and what is not

The recording is not cleaned and then sent. The result is **built from a list of allowed fields**, so something unknown is left out by itself.

**A measurement on our own Intel recording** (`trace-x1-gpu-1`, 11 Dec 2026, 1,111,072 lines, 42.6 MB): 1,046,336 lines, 94%, are writes to the picture memory, and 27,014 of those are not zero. That is the text on the screen, dot by dot. Masking names and addresses in text files does not find it. The accesses to the card's own registers are 54,494 lines. They pack to 26 KB. A GitHub attachment may be 25 MB, so size is no problem for this card. A separate card with its own memory has not been measured.

| In the result | Not in the result |
|---|---|
| PCI vendor, device, subsystem and revision numbers, the sizes of the BARs | The PCIe serial number, the computer's serial numbers, disks, network, USB |
| Name of the driver, versions of Linux, Mesa and the firmware files | The kernel log as text |
| The card's own table of parts (AMD IP discovery), without its serial fields | The card's BIOS. Only its version and size |
| Each register access: order, address, read or write, value | Everything written to or read from picture memory |
| A long block of data (firmware): its address, length and SHA-256 | The block itself |
| The calls of the Vulkan driver: number, order, sizes | Contents of buffers, paths, process names |

Rules for the register list:

- Only the BARs of the chosen card. Accesses of other devices in the same recording are left out. Our own Intel recording holds those of the sound chip.
- Memory that a program may read ahead of time (a "prefetchable" BAR) is never copied.
- Some register areas are a window on other memory. On NVIDIA the BIOS is read at `0x300000` and video memory at `0x700000` (nouveau, `shadowrom.c` and `shadowramin.c`); AMD reads its BIOS from ROM through registers too (`amdgpu_bios.c`). Each vendor has a list of such windows. Their values are left out.
- The monitor's own data holds its serial number, and the driver reads it through registers. The registers of that data line are left out.
- A chip can have its own unique number in a register. Each vendor's known ones are left out. **That we know all of them cannot be promised,** and the text on the stick says so.
- A vendor without these lists gets no register list.

The test: a known serial number, monitor serial, BIOS and screen text are put into a made-up recording. The result may contain none of them, also not turned around or in pieces of four bytes.

## Sending it

| | GitHub issue (chosen) | A file the person sends | Upload to R5's server |
|---|---|---|---|
| Work for the person | Account, one drag, one click | Find out where and how | One "yes" |
| Cost for R5 | An issue form | Handling each one by hand | A service, limits, moderation, care for personal data; the server has 15 GB and 1 GB of memory |
| Abuse | Spam and wrong files; GitHub's own tools remove them | Little | A full disk, unwanted files, false data |
| What the person must trust | GitHub, and that the result file is clean | Whoever receives it | R5 with the whole recording |
| Undo | Not certain: it was public | Asking | R5 can delete it |

How it goes:

1. Back in their own system, the stick shows two things: `Send to R5.html` and `r5-gpu-report-<vendor>-<device>.zip`. The rest is in a folder `whole recording, do not send`.
2. The page shows in plain words what is in the file and what R5 does with it, and opens the parts so that the person can look.
3. Its button opens a new issue of the form "Hardware report". Only the card's PCI numbers go into that address.
4. The person drags the file in and presses the button of GitHub. **That is the yes.** The stick and the page send nothing themselves.
5. The form has one box to tick: the data may be used and published under the MIT licence.

If something is missing, R5 asks in the issue. The whole recording is still on the stick. R5 does not ask anyone to put that in an issue.

**Reading it on R5's side.** The file is from a stranger. The reader unpacks nothing to disk by name, takes only the known file names, has a limit on the size after unpacking and on the number of lines, accepts only numbers in the number fields, and runs nothing. It is started by hand by the project, not by a new issue. False data does no harm by itself: a row stays off until a test on a real card passes.

## From a recording to a driver

One tool, `r5-gpu-import`, in the kit. It runs on Linux and needs only Python.

| It writes | From | By hand after that |
|---|---|---|
| The chip description: a row for the device table, with the level "not tested" | PCI numbers, the card's own tables, Linux's MIT tables | Check the marked fields |
| The register list with names | The accesses in order, repeated reads folded, names from the vendor's headers | Nothing |
| The start sequence in parts: before, load firmware, start the engine, first job | The register list | Say what each part is for |
| For a new family: a first backend from the template, every entry present, the empty ones marked `TODO` with the list lines that belong to it | Template and register list | Write the hardware part |

It does not turn the list into C++ that plays the writes back. Such a driver would work on one card on one day: addresses, sizes and calibration differ per computer. The values are there to compare with.

### Data instead of code

The table row is only small when the driver takes the rest from the card. That is where work per card disappears:

1. **From the card itself.** AMD chips of the newer kind carry a table of their parts, and R5 already reads it (`radeon_hd/r5_passport.cpp`). Intel's fuses say which units exist, and R5 reads those too.
2. **From Linux's tables.** Linux has the numbers of all cards that it knows. Where the file is MIT (Intel's `pciids.h` carries that notice), the rows of a whole family can be made at once, for cards that nobody has recorded.
3. **From the firmware.** On NVIDIA Turing (RTX 20) and later the firmware does much of the start (Linux `nova-core` is made for that).
4. **From the recording.** Only what the first three do not give.

Each generated row stays off until a report passes.

### The replay: finding differences without the card

The driver's real start code runs on an ordinary PC. A read of a register gives the value from the recording, and each write is compared with what Linux wrote. The outcome is a list: written by Linux and not by R5, the other way round, another value, another order. That is the method of `docs/HARDWARE-BRINGUP.md`, which found 16 differences in one comparison, but done by a program each time the driver changes.

- It uses the same way of running kernel code on a PC as `scripts/gpu-host/`.
- For the screen side this exists: "Display Core in a box" (`distro/display/amd/host`) runs AMD's engine against a made-up card and writes its register accesses in the format of a recording.
- A deliberate difference goes in a list with its reason, so the next run is quiet.
- **Limits:** it does not prove that a card works. It knows no time, no picture, and nothing of what the card does by itself in memory. mmiotrace sees registers, not rings and messages in the computer's memory. For NVIDIA, where the driver mostly sends messages to the firmware, it therefore tells less.
- It changes nothing in the fixed GFX9 sequences. It only runs them.

First proof: the Intel driver against the recording we have, since the Intel path was already compared with it by hand.

## The R5 test stick

This takes the place of a borrowed laptop. It is R5's normal stick image with three things added: a start entry that turns the new card's switches on, the conformance tool that runs by itself, and the data part with `Send to R5.html`.

- It starts from the stick and never writes to a disk of the computer.
- The first start uses software drawing and records that this works. The second start uses the card. A start that hangs is remembered; the next one goes back to software, writes the report and says so.
- The card's switches are on only on this stick. On a normal R5 the card stays off.
- The report has the same rules for privacy as the recording. R5's log goes through the same list of allowed fields.
- R5 makes such a stick per round of a card, not for each question. `docs/HARDWARE-BRINGUP.md` holds here too: the whole difference first, then one test. The time of a volunteer is as scarce as the owner's.

A risk to say out loud on the page: an untested driver can freeze the computer, and then the power button must be held. Work must be saved and the computer must not be needed at that moment.

## For the driver author

### Contracts

Every entry of `r5_gpu_backend.h` gets the same short block: what it must do, required or optional, called with or without the lock, may it sleep, what it returns and when. This changes comments only; the entries stay.

| Group today | Number |
|---|---|
| Filled by AMD and Intel: the candidates for "required" | 45 |
| Filled by AMD only | 15 |
| Filled by Intel only | 5 |
| Rings for video, filled by nobody yet: all or none | 8 |
| Not called by the core any more (`vram_alloc`, `file_vm_init`, `file_vm_free`, `set_file_root`, `set_shared_root`, `touch_root`) | 6 |

Which of the 45 are really required follows from reading what the core does without them. The host test of today works with 39 entries, 8 of them for rings.

`r5_gpu_check_backend()` runs once when the driver starts. If a required entry is missing, or a group is half filled, it logs the name and the card stays off. The outcome for AMD and Intel must be the same as today.

The table is filled by position in both drivers. One forgotten line moves all entries after it, and the compiler finds that only when the types differ. The template therefore fills it by name, as the host test does.

### The template backend

A graphics card that exists only in software, with page tables, a ring, sequence numbers, faults and a reset. It knows few commands: write a value, copy, wait, never finish. Each address goes through its own page tables, so a job cannot reach other memory.

One source, two uses: on a PC in the quality checks, and as a driver in R5, also in QEMU.

**It must not be under `/dev/gpu`.** Every program takes the first driver it finds there (`r5_gpu_node.h`). On a computer without a supported card that would be the template, and the desktop would try to draw with it. It publishes `/dev/gpu_template/0`, and the conformance tool gets that path as an argument. It is only in the package, and it starts only when it is asked for.

### The conformance tool

`r5-gpu-conformance` takes a device path and writes a report. The stages: information, buffers, address spaces, jobs, fences and sync objects, two programs at once, isolation, a killed program, a job that never ends and the reset, and closing. The code comes from `r5-gpu-selftest` and `r5-gpu-isolation`, which stay as they are for the boot checks.

The tool contains no commands of a vendor. The author gives a small file with four of them: write a value, copy, do nothing, never finish. AMD's and Intel's exist already in the two programs above. No call of the R5 GPU interface changes.

The report is a text file: R5 build, kernel, card, driver and firmware, each stage with "passed", "failed" or "not supported", and the reason. "Not supported" is allowed for optional parts only. At the end it draws with Vulkan and compares the picture with the processor's, when Mesa knows the card.

A card enters the table "Conformant GPUs" in the R5Book when a report from a real computer passed everything required. The project adds the row, with a link to the issue.

### The package and the guide

`r5_gpu_driver_kit` holds the headers, the core's source, the template, the conformance tool, `r5-gpu-import`, the replay, and the licence texts. The guide in the R5Book follows the order in which R5 did it: card found, first fence, interrupt, memory, address space, jobs of programs, reset, Mesa, a window, on by default. Each step names the test that proves it.

## Licences

This is the project's reading, not legal advice.

- **All of the kit is MIT.** It contains no Linux code and no firmware.
- **Values and order from a recording are facts.** Names come from headers. A header may be read when that file itself is MIT. Checked on 28 Dec 2026: the files looked at in `amdgpu`, `i915`, `xe`, `nouveau` and `radeon` carry the MIT text. That holds per file, so the tool looks at each file and refuses one without it. A table that is taken over keeps the notice and gets a row in `THIRD_PARTY_NOTICES.md`. NVIDIA's own `open-gpu-doc` is MIT.
- **Nobody copies code out of a GPL file,** and the guide says so. A part that R5 writes clean-room is never recorded: the image has no driver for the speaker amplifier of `docs/HARDWARE-BRINGUP.md`, "Limits".
- **Only open drivers are recorded.** Never NVIDIA's own closed driver.

**Firmware.** It is never in the kit, in a result or in an issue; only its name, version and SHA-256.

| | May R5 hand it on |
|---|---|
| AMD (`LICENSE.amdgpu`) | Yes, unchanged, with the notice; R5 does this already |
| NVIDIA (`LICENCE.nvidia`) | Unchanged and with the licence, "solely" for systems under an OSI-approved licence (2.1.2). R5 consists of parts with several licences and firmware, so whether R5 as a whole fits needs an answer before NVIDIA work starts |
| Intel | Not looked at in this round for the files of newer cards |

**The stick with Linux.** Whoever hands out the image hands out GPL programs, and must offer the source of exactly those versions. R5 puts it beside the image in the same release, as it does for `ntfsresize` and coreutils (`docs/LICENSING.md`). So:

- The image is built from a recipe in the repository, with a fixed list of packages and as few as possible. Not the whole Arch ISO.
- The same script collects the source and the build recipe of every package that needs it, and writes the list. **If one is missing, the image is not made.**
- A release file must be under 2 GiB, so the source goes in parts. Its size has not been measured.
- The licence texts, the firmware licences and the list are on the stick too.

Arch or Debian is decided in step R1. Arch is what all recordings used, and its kernel has mmiotrace. Debian's `live-build` can make the source image itself (`lb config --source true`), which saves work, but whether its kernel has mmiotrace is not established.

## Own drivers or Linux's (decision 7)

A separate round of desk work, with no code. There are three ways, not two.

**The licence is less of a wall than it looks.** The Linux kernel as a whole is GPL-2.0, but almost all of the code of the graphics drivers carries the MIT text. Counted per file on 28 Dec 2026, on Linux's main branch (`a79543c`), `.c`, `.h` and `.rs` files, by the text at the top of each file:

| Part | Lines | With the MIT text | The rest |
|---|---|---|---|
| `amdgpu` (without the shared folders beside it) | 402,957 | 99.7% | 3 files GPL |
| `i915` | 427,390 | 99.1% | 18 files GPL |
| `xe` | 164,435 | 97.5% | 24 files GPL |
| `nouveau` | 227,626 | 98.3% | 54 files without a text, so GPL |
| `ttm` (memory) | 11,684 | all | |
| The shared part (`drivers/gpu/drm/*.c`, `.h`) | 87,880 | 88% | 19 files GPL |
| `nova-core` (new NVIDIA driver) | 23,808 | none | GPL |

A file with a choice of licences counts as MIT. This is a count by a script, not a licence report; a file that is taken is still read by itself.

What is not MIT is what stands around the drivers: the kernel's memory, locks, work queues and fences. The drivers include 77 to 202 different kernel headers each. R5 must write that part itself, from what it has to do and not from Linux's text. If GPL files are linked in, the driver as a whole is GPL-2.0, as air/OS's `i915_drm` is.

**R5 already does this for the screen.** `libr5display_amd` builds AMD's Display Core from Linux without changing it: 199 AMD files under MIT, with a small layer of R5's own (`docs/DISPLAY-CORE.md`). It has been on by default on selected hardware since 1 Dec 2026.

| | A: R5's own driver | B: Linux's MIT files, with a layer of R5's own | C: the whole Linux driver, GPL included |
|---|---|---|---|
| New card of a known family | A row and a test | Often only a test | Often only a test |
| New family | A backend | Add the files of that family | A newer Linux version |
| Licence | MIT | MIT: AMD's, Intel's or nouveau's notices stay | GPL-2.0 as a whole |
| R5 must write | Everything | The layer: memory, fences, interrupts, work queues | The same layer; it may use GPL code |
| Upkeep | R5's own code | The layer, and the pinned files with each update | The same, for more files |
| Proof | Works on selected hardware | Display Core, for the screen only | air/OS reports `i915` on a Kaby Lake computer |

Letting an AI rewrite a GPL file in other words does not make it MIT. It is still made from that file. Where a GPL part has no other source, the clean-room way is open: one reads and writes down facts, another writes the code and never sees the source.

The round has to answer, for one family as an example: which files B needs, how large the layer is, whether part of it can run outside the kernel as Display Core does, whether it fits behind `r5_gpu_backend.h` so that programs notice nothing, and what happens to the work on the two test computers. A mixed form is likely: R5's own drivers where they work, B for families that R5 does not have. `docs/GPU-ARCHITECTURE.md`, decision 4, names the reason against a port: not the licence, but that the drivers are built on Linux's own kernel calls. That reason still stands and is what the round must measure.

Everything below except B1 is of use whichever way is chosen: the tests, both sticks, the result file and the sending.

## The work, in pull requests

The estimate is in AI sessions, for code and review together. Waiting for builds, test computers and volunteers is not in it.

| Step | Pull request | Sessions | Needs from the owner |
|---|---|---|---|
| **K1** | Contracts in `r5_gpu_backend.h`, the check at start, the sentence of decision 6 in `docs/GPU-ARCHITECTURE.md` | 1 | nothing; goes along on the next stick |
| **K2** | The template backend, on a PC and in QEMU | 2 | nothing |
| **K3** | `r5-gpu-conformance` with its report; passes on the template, and fails on a template that is broken on purpose | 2 | one start of each test computer |
| **K4** | The package `r5_gpu_driver_kit`, the guide and the table in the R5Book | 1 to 2 | a look at the page |
| **C1** | The comparison of decision 7; a document only | 1 | one choice |
| **R1** | The image: own recipe, source beside it, data part visible in Windows | 2 | one look in Windows with the stick |
| **R2** | Recording any card, and the result file with its privacy test | 2 | one start of each test computer |
| **R3** | `Send to R5.html`, the issue form, the page for the website, the safe reader | 1 | OK on the texts |
| **B1** | `r5-gpu-import` and the replay, first with the Intel recording we have | 2 to 3 | nothing |
| **T1** | The R5 test stick with its report | 2 | one start of each test computer |

About 16 to 18 sessions. The order: K1, K2, K3, K4 with C1 beside them, then R1, R2, R3, and then B1 and T1. K1 to K4 need no recording. The tests on the two computers are combined where that is possible.

**First card from outside.** AMD `1636` and `1638` are the best first try: the family works, the rows exist, and `docs/GPU-ARCHITECTURE.md` says that they stay opt-in until one is tested. If someone with such a computer runs the test stick, the whole loop is proven with little or no new driver code. This is a proposal for after T1.

## When it is done

- An outside author makes a driver for the template's card with only the package and the guide, and it passes.
- Someone who does not program sends a result with the stick, without help.
- A card that R5 does not own passes the tests on its owner's computer.

## Risks

| Risk | What this design does |
|---|---|
| Something personal in a public issue | Allowed fields only, the planted-data test, the person looks first. The rest risk is named on the stick |
| Few people turn Secure Boot off | No way around it. The page explains it with the BitLocker warning first |
| Volunteers stop after one try | Replay first, so that few sticks are needed; answer each report |
| Expectations: "I sent it, so it will work" | The page and the form say which families work today |
| The computer hangs with an untested driver | Only on the test stick, never the disk, back to software by itself |
| A new Linux version changes the recording | The image is pinned; the result file has a version number |

## Not in this design

The screen side (modes, second screen) of a new card, video decoding, ARM graphics, other hardware than graphics, and an upload to R5's own server. The larger hardware report of #4713 (ACPI tables, monitors, other devices) can use the same image and form later; its privacy list has to be made first.
