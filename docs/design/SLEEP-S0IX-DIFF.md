<!-- SPDX-License-Identifier: MIT -->
# S0ix: what Linux does and what R5 does

The full comparison for round 3, second part (#4669, `docs/POWER.md` section 6). It was written before the code, as `AGENTS.md` asks for hardware work: every firmware call, register and power state between "go to sleep" and "awake again", decoded, on the same two computers. "AMD" and "Intel" below are those two; nothing in R5 looks at their model.

**Where it comes from.** Linux 7.3.6, recorded with `scripts/hw-trace/capture-laptop.sh`: the AMD computer on 25 Dec 2026, the Intel computer in two starts. The recordings themselves are not in this repository. The firmware tables in them were taken apart with `iasl`. R5 is `main` of 26 Dec 2026 (`95b731f6fd`). "Not in the recording" means exactly that; nothing was filled in from memory.

**What became of each difference:** *A* = built in the pull request with the firmware calls and the counters, *B* = built in the pull request with the power states of the devices, *G* = designed in `docs/GRAPHICS.md`, "GPU and display around S0ix", not built, *same* = no difference that matters, *no* = left out, with the reason.

## 1. Before the processors rest

| # | Linux | R5 before this round | Now |
|---|---|---|---|
| 1 | AMD: the display goes off, then the display engine, the SDMA and interrupt rings and MMHUB; no register of the graphics engine is touched | A GPU without a sleep hook keeps the computer awake | G |
| 2 | Intel: the display goes off, `i915` lets the render engine go | the same | G |
| 3 | AMD, NVMe: shut down, because the firmware says `StorageD3Enable = 1` below the NVMe device. Afterwards its command register and addresses were 0, although it keeps its state in D3hot: it had lost its power | Shut down, stays in D0. Nothing reads `StorageD3Enable` | B |
| 4 | Intel, NVMe: not shut down and not in D3; its last step took 11 µs and no configuration was restored. `StorageD3Enable` is there only below the SATA controller | Shut down, stays in D0 | B: a disk without `StorageD3Enable` gets its lowest power state and stays on |
| 5 | AHCI: D3hot | Flush, disks in standby, controller in D0 | B |
| 6 | USB: every device suspended, ports in U3, both controllers with PME on and in D3hot | Endpoints stopped, controller halted, ports in U0, D0 | B |
| 7 | HD Audio and its helper: D3hot, on AMD through the firmware (`_PS3`) | The driver stops, D0 | B |
| 8 | Card reader (AMD): D3cold, its `_PR0` resource off | No driver sleep, D0. The resource is a variable in the firmware and switches nothing | B: D3hot |
| 9 | Bridges with everything below them asleep: D3hot. AMD `00:08.1` (graphics, sound, USB) and `00:02.1`, `00:02.3` do not show it | D0 | B: D3hot when everything below is; one with a wake device or a display below stays in D0 |
| 10 | Intel: the port of Thunderbolt goes to D3 in 1.08 s, through its firmware methods | D0 | B: D3hot. R5 never takes the power of a device itself (difference 14) |
| 11 | PCI: configuration saved, PME off for what may not wake and on for what may | Saved, PME off for all | B |
| 12 | `_DSW` for the wake device, its GPE (AMD `0x19`) on | Only for the lid and the buttons | B |
| 13 | `_PR3` resources on, `_PS3`, `_PR0` resources off that nobody else needs | Only the resources in `_PRW` | B |
| 14 | D3cold where the firmware has it | - | no: a device that lost its power needs the waits and the link start of a hot plug. Neither recording shows that a D3cold was needed. The firmware takes the power itself in S0i3 (3) |
| 15 | GPIO (AMD): the pins 12, 17 and 31 lose their interrupt; 17 (touchpad) stays a wake pin | Nothing | no: the pins belong to the touchpad and the touch screen, and R5 does not wake by either on I2C yet. A pin that signals counts as another event, after which the computer goes back to sleep |
| 16 | Embedded controller: its interrupt stays off until the wake | Its events run and the computer goes back to sleep | same: 1 s of work for each event, no wake |
| 17 | Intel: `intel_pmc_core` tells the PMC to ignore the latency wishes (LTR) of two blocks, numbers 3 and 6, and takes 3 back at the wake | Nothing | no: which register and which number is which block differs for each chipset. We know it only from Linux (GPL), which R5 does not copy; there is no register recording of the Intel computer yet, and Intel's public datasheets of its chipsets were not searched. A round of its own, if the counters show that it is needed |
| 18 | Intel: MSR `0xE2` goes from `0x1e008008` to `0x1a008008` (C1 demotion) | Not changed | no: bit 26 only says whether the processor may choose C1 instead of a deeper state by itself. R5 names the deepest state for each halt. The processors reached package C10 |

## 2. The firmware

| # | Linux | R5 before this round | Now |
|---|---|---|---|
| 19 | AMD: `_DSM` of the LPS0 device (`AMDI0005`, compatible with `PNP0D80`) with UUID `e3f32452-febc-43ce-9039-932122d37721`, revision 0 | Only the UUIDs of Intel and Microsoft; S0ix refuses an AMD processor | A |
| 20 | That firmware answers `0x07` for its functions, although 1 to 5 are there: it counted without function 0. Linux shifts the answer for three device IDs | - | A, without the IDs: the calls are pairs (2 with 3, 4 with 5). An answer with the first of a pair and not the second is counted like that |
| 21 | AMD, entry: Microsoft 3 (display off), AMD 2 (entry), Microsoft 7 (standby), Microsoft 5 (low power). Exit: AMD 3, Microsoft 6, 8, 4 | Those of Microsoft were right | A |
| 21a | AMD 4 and 5 (display off and on) are not in this firmware's answer. air/OS calls them first and last | - | A, from air/OS |
| 21b | Microsoft 9 ("the display will come on") is in neither recording | - | A, from air/OS: only when the firmware has it, between 6 and 8 |
| 21c | Intel, entry: Intel 3, Microsoft 3, 7, 5, Intel 5. Exit: Intel 6, Microsoft 6, 8, 4, Intel 4 | the same | same |
| 21d | Function 1 of each vendor's set: which device has to be in which state. AMD: 16 processors and 11 devices, all D3 | Not read | A: compared with the state each PCI device is in, and named in the log |

## 3. The power controller of AMD (PMC)

| # | Linux | R5 before this round | Now |
|---|---|---|---|
| 22 | Base address from the SMN registers `0x13b102e8` and `0x13b102ec`, plus `0x10000`; here `0xfdd10000` | Nothing | A |
| 23 | A message: wait until `0x980` is not 0, write 0 there, the argument to `0x9bc`, the message to `0x538`, wait until `0x980` is not 0; 1 is yes | - | A |
| 24 | Once: 9 (blocks it can report, `0x73f`), 5 and 4 (address of its log, `0xcaed7a80`), 2 (version `0x404800`, 64.72.0) | - | A |
| 25 | Before the rest: log cleared, 7 (reset log), 6 (start log), 3 (the system is ready) with `(seconds << 16) \| 1` | - | A |
| 26 | After it: 3 with 0, 8 (write the log) | - | A |
| 27 | Idle mask `0x94`: awake `0x80020e95`, before the rest `0xc02e0eb5` | - | A, in the log |
| 28 | The clock: the alarm is in message 3, and the hardware clock's own alarm is off. The wake comes through IRQ 7, the GPIO controller (pin 44, set up by the firmware) | Alarm of the hardware clock, IRQ 8 or ACPI | A: both. IRQ 7 is watched, and the hardware clock says whether its time was reached |
| 29 | The interrupt of the keyboard (IRQ 1) is no wake source on this generation, because it can come without a key | A key wakes it, the bare interrupt does not | same: R5's keyboard driver only reports a key that goes down |
| 30 | After an S0i3 that did not end in a wake Linux waits 2.5 s. Not in the recording; air/OS does it too | 1 s | A, from air/OS |

## 4. The processors

| # | Linux | R5 | Now |
|---|---|---|---|
| 31 | AMD: ACPI C3, an I/O port | `x86_acpi_cstates` has the same port | same |
| 32 | Intel: `MWAIT` with hint `0x60` (the firmware's LPIT table names the same) | `x86_cstates` takes the last state of CPUID leaf 5, also when states before it are missing | same |
| 33 | Timers off | Off | same |

## 5. The counters

| # | Linux | R5 before this round | Now |
|---|---|---|---|
| 34 | AMD: the log of the PMC, status at byte 8, the time in S0i3 at byte 48 (µs), the time each block kept it out from byte 80; entry and exit times at `0xfed81130` and `0xfed81138`, 48 MHz | Nothing | A |
| 35 | Intel: the LPIT table names two counters. Package C10: MSR `0x632`, at the speed of the TSC. The whole chipset (SLP_S0): memory `0xfe00193c`, 32 bits, 9580 per second | Nothing | A: from the table, so for every computer that has one |
| 36 | Intel: which blocks were still on, from registers of the PMC | Nothing | no: the same as 17. R5 names the devices of the firmware's list that were not in their state instead |

**What the counters said under Linux.** AMD: 10.57 s of an 11 s sleep in S0i3, and 17.57 s with a monitor. Intel by the clock: 19.2 s in the first start, 3.6 s in the second, which IRQ 14 ended. **Intel by the lid and by the power button: package C10, but SLP_S0 stayed 0, in both starts.** So Linux itself did not get the deepest state in every sleep there, and R5 is no worse when it does not either.

The AMD counters after the lid and the power button were spoiled by the recording (`SLEEP-LINUX-CAPTURE.md`). The NVMe disk of difference 3 lost its power in the sleep by the power button. That is a sign that the deepest state was reached there.

## 6. The wake

| # | Linux | R5 before this round | Now |
|---|---|---|---|
| 37 | ACPI interrupt (IRQ 9) for the lid and the power button | the same | same |
| 38 | USB: resume signal, PME of the controller, GPE, notification | Nothing | B: the PME bit of the controller says which it was |
| 39 | `_PS0`, resources back, D0, then the configuration where it was lost | The configuration for every device | B: the first three before it |
| 40 | xHCI goes on where it was | Reset, devices set up again without the drivers noticing | same: R5 does so after S3 too |

## The Linux sleep that never woke (AMD, `5-keyboard`)

**Not known why.** The files show nothing of that sleep: the kernel log ends after the one before it. What they do show: Linux had turned off the wake by the keyboard's interrupt, so the space bar could not have woken it. The best suspect for the rest is the tracer, which had put about 50 old page table entries back earlier in that start. On 14 Dec the same computer slept and woke three times without it.

## Values, and where each comes from

| Value | Source |
|---|---|
| UUIDs, order of the calls, `0x07` | Recordings, DSDT |
| PMC registers and messages for root complex `1630` | Recording; FreeBSD `sys/dev/amdsmu` (BSD-2-Clause) has the same |
| The same for `14b5` | FreeBSD, not seen by us |
| The same for `14e8`, `1122`, `1507` | air/OS (MIT, jmgasper); FreeBSD has the first two |
| Names of the blocks, the 2.5 s | air/OS |
| Alarm in message 3, from version 64.72 on | Recording. An older version, or another root complex, does not get it; the hardware clock is always set as well |
| `StorageD3Enable` and its UUID | DSDT of both computers, and Microsoft's document "Power management for storage hardware devices" |
| LPIT | "Intel Low Power S0 Idle" (public), and the table itself |
| PME, D3hot, xHCI port states | PCI and xHCI specifications |
