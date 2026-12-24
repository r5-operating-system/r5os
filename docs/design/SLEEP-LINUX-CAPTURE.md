<!-- SPDX-License-Identifier: MIT -->
# Sleep and wake: what to record under Linux

For round 3 (S0ix with its AMD and Intel parts) and round 4 (graphics) of `docs/POWER.md`, section 8. The rule is in `docs/HARDWARE-BRINGUP.md`: record first, compare the whole path, fix every difference in one change. Each laptop is started once, so this list has to be complete before that start.

The script is `scripts/hw-trace/capture-laptop.sh`, on the stick that `make-laptop-stick.sh` builds. Its older steps are described in `docs/design/AIROS-HW-CAPTURE.md`.

## What is already there (14 Dec 2026)

| Laptop | Sleeps recorded | Complete | Missing |
|---|---|---|---|
| Intel | S0ix and S3 by the clock, lid, power button | kernel log with every `_DSM` call to the low-power device, PMC counters, wake sources, order of the devices | registers of the graphics chip and the PMC, the firmware's methods |
| AMD | S0ix by the clock, lid, power button; the PMC says "Success" for all three | PMC counters, wake sources, order of the devices | the kernel log stops at the first "suspend entry", so there is no `_DSM` call and no PMC message; the same registers and methods |

The AMD laptop offers no S3. The Intel laptop offers both.

## What the next start records

| # | Question for R5 | How it is recorded | AMD | Intel |
|---|---|---|---|---|
| 1 | Which `_DSM` functions are called, with which UUID and revision, in which order | probe on `acpi_evaluate_dsm`, messages of `s2idle.c` | yes | yes |
| 2 | Which other firmware methods run (`_PTS`, `_WAK`, `_PS0`, `_PS3`, `_ON`, `_OFF`, `_DSW`, `_PRW` resources, `_SRS`), also inside another method | probe on the start of every AML method, with its device | yes | yes |
| 3 | What the firmware and the kernel write to PM1, the GPE blocks, the SMI port and memory | probes on the ACPI port and memory calls | yes | yes |
| 4 | The PMC: base address, message, argument, answer, log buffer | probes on `amd_smn_read`, `amd_smn_write` and `amd_pmc_send_cmd`; mmiotrace of the PMC driver from its start | yes | mmiotrace of `intel_pmc_core`: latency registers, SLP_S0 counter, C1 demotion |
| 5 | Was the deepest state reached, how long, and what kept it from it | `s0ix_stats`, `smu_fw_info`, idle mask; `slp_s0_residency_usec`, package C-states, power-gating list, `slp_s0_debug_status`; `last_hw_sleep`; the firmware's list of device states with `check_lps0_constraints` | yes | yes |
| 6 | How a failed deepest state looks in those counters | a sleep with the deepest idle state of the processor turned off (`7-not-deepest`), and on Intel one with the PMC's latch on (`8-latch`) | yes | yes |
| 7 | Which idle state each processor uses in S0ix | `cpuidle`, with its separate counters for suspend to idle | yes | yes |
| 8 | Which processor registers are written on the way down and up | trace of every MSR write, without the timer and the interrupt controller; MSRs before and after | yes | yes |
| 9 | PCI: power states, L1 substates, wake bits, order | every write to the configuration space; all 4096 bytes before and after | yes | yes |
| 10 | NVMe: does it stop, or stay on with a power state | trace of its admin commands | yes | yes |
| 11 | Wake sources and false wakes | interrupts during the sleep, GPE counts, GPIO pins, armed wake interrupts. Sleeps woken by the clock, the lid, the power button and a key, and one during which the charger goes out and in | yes | yes |
| 12 | Clocks: does the TSC go on, what does the hardware clock need | TSC, uptime and time of day before and after; the alarm calls | yes | yes |
| 13 | Graphics: the whole register sequence of start, display off and on, S0ix, S3, and S0ix with a monitor | mmiotrace of `amdgpu` and `i915` from their start, one file per phase (`gpu/*.mmio.zst`), with the driver's display messages | start, display, S0ix, monitor | the same, and S3 |
| 14 | Battery use asleep | 10 minutes on the battery (`9-battery`) | yes | yes |

What a sleep does to the memory of the graphics chip follows from 13: a driver that saves it reads all of it before the sleep.

Not recorded: the sound amplifier of the AMD laptop (clean room; every line about it is dropped before the first save), and the content of Wi-Fi and Bluetooth traffic. Bluetooth, touchpad and sound across a sleep are in the older steps.

## The start

1. In the start menu press `e` and add to the end of the line: `copytoram log_buf_len=16M modprobe.blacklist=amdgpu,i915`
2. Log in as `root` (no password), then:
   - AMD laptop: `mount -L R5TRACE /mnt && bash /mnt/laptop.sh only gpu touch sleep long`
   - Intel laptop: `mount -L R5TRACE /mnt && bash /mnt/laptop.sh only gpu sleep long`
3. Do what the lines with `>>>` ask. Have the charger connected, and a monitor with an HDMI cable at hand if there is one.

It takes about 25 minutes, 10 of them the battery test. `touch` is there for the AMD laptop because its recording of 14 Dec missed the traffic of the touchpad.

The graphics step comes first. If the laptop hangs in it, what came before is on the stick: start again and use `nogpu` for the rest.

## Limits

- mmiotrace turns the other processors off. The register order is right, the times are not, and the deepest state may not be reached in those sleeps. The sleeps of steps 1 to 9 run with all processors.
- mmiotrace sees what a driver maps after it starts. Drivers that were there before (GPIO, NVMe) are covered by their own state and events only.
- The probes use names of functions in Linux 7.3. The script sets them once at the start and writes "probe not set" in `run.txt` for one that the kernel does not know.
