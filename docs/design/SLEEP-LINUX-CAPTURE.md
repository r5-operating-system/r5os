<!-- SPDX-License-Identifier: MIT -->
# Sleep and wake: what to record under Linux

For round 3 (S0ix with its AMD and Intel parts) and round 4 (graphics) of `docs/POWER.md`, section 8. On the convertible the same start also does step 0 of `docs/design/TOUCH.md`, see "Folding". The rule is in `docs/HARDWARE-BRINGUP.md`: record first, compare the whole path, fix every difference in one change. Each laptop is started twice, once for the registers and once for the sleeps, so this list has to be complete before that.

The script is `scripts/hw-trace/capture-laptop.sh`, on the stick that `make-laptop-stick.sh` builds. Its older steps are described in `docs/design/AIROS-HW-CAPTURE.md`.

## What is already there (14 Dec 2026)

| Laptop | Sleeps recorded | Complete | Missing |
|---|---|---|---|
| Intel | S0ix and S3 by the clock, lid, power button | kernel log with every `_DSM` call to the low-power device, PMC counters, wake sources, order of the devices | registers of the graphics chip and the PMC, the firmware's methods |
| AMD | S0ix by the clock, lid, power button; the PMC says "Success" for all three | PMC counters, wake sources, order of the devices | the kernel log stops at the first "suspend entry", so there is no `_DSM` call and no PMC message; the same registers and methods |

The AMD laptop offers no S3. The Intel laptop offers both.

## The first start of the AMD laptop (25 Dec 2026)

`fold`, `touch` and the registers of the graphics chip and the PMC are there, with two sleeps that reached the deepest state. The third sleep of the `sleep` step did not come back. Four things in the script were wrong, and are fixed:

- **The sleeps ran after mmiotrace.** When it stops, the tracer of Linux 7.3.6 puts old page table entries back for every mapping that did not start on a page. From then on the counters of the PMC driver read other memory, so "did not reach the deepest state" for the lid and the power button means nothing. It may also be why the laptop hung; that is not known. The `sleep` and `long` steps now refuse to run in a start in which `fold` or `gpu` used the tracer, and say what to type.
- **The event lists stopped halfway,** at the first byte that is not text (`grep` without `-a`). The firmware methods during the sleeps are missing for that reason.
- **`2-blank` was empty.** The masking replaced the file while it was still empty and `zstd` was writing to it. The reader now writes to a file that the masking does not see.
- **`check_lps0_constraints` was not turned on:** the parameter belongs to the module `acpi_x86`.

The script now also saves right before each sleep. Where the kernel does not let the keyboard wake the computer (`amd_pmc` on Renoir, Cezanne and Barcelo), the keyboard test is left out.

## What the starts record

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
| 11 | Wake sources and false wakes | interrupts during the sleep, GPE counts, GPIO pins, armed wake interrupts. Sleeps woken by the clock, the lid, the power button, a key and the touchpad (`5b-touchpad`; `touchpad-wakeup.txt` has the wake setting of each I2C touchpad and touch screen, first as Linux left it, then turned on for this sleep), and one during which the charger goes out and in | yes | yes |
| 12 | Clocks: does the TSC go on, what does the hardware clock need | TSC, uptime and time of day before and after; the alarm calls | yes | yes |
| 13 | Graphics: the whole register sequence of start, display off and on, S0ix, S3, and S0ix with a monitor | mmiotrace of `amdgpu` and `i915` from their start, one file per phase (`gpu/*.mmio.zst`), with the driver's display messages | start, display, S0ix, monitor | the same, and S3 |
| 14 | Battery use asleep | 10 minutes on the battery (`9-battery`) | yes | yes |

What a sleep does to the memory of the graphics chip follows from 13: a driver that saves it reads all of it before the sleep.

Not recorded: the sound amplifier of the AMD laptop (clean room; every line about it is dropped before the first save), and the content of Wi-Fi and Bluetooth traffic. Bluetooth, touchpad and sound across a sleep are in the older steps.

## Folding (step 0 of TOUCH.md)

The words `fold` and `touch`. `fold` does nothing on a computer whose firmware does not say that it is a convertible.

| TOUCH.md | Recorded | Where |
|---|---|---|
| 1. Report descriptors; one finger, five fingers, a palm | `touch`: every report of the touch screen and the touchpad, one named step each | `touch/*.rdesc`, `touch/session/` |
| 2. Touch screen, keyboard, touchpad and tablet switch while folding | `fold`: every input device at once, through laptop, tent, stand, tablet, a quarter turn to the left, upside down, a quarter turn to the right, flat, laptop, and the lid closed and opened | `fold/session/*-evdev-*.txt`, `steps.txt` |
| 3. The firmware's device mode in each position, and its events | twice a second the lid, every switch, and `tablet`, `dock` and `als` of hp-wmi; a probe on each question to the firmware with its answer; ACPI notifications and the firmware methods that run | `fold/session/samples.txt`, `fold/session-trace.txt`, `kmsg.txt` |
| 4. Which sensors, and their values | names and all attributes once; raw values twice a second; the raw reports of the sensor hub | `fold/sources.txt`, `samples.txt`, `*-hidraw-*.txt` |
| 5. mmiotrace from loading `amd-sfh` through one full fold | the driver is unloaded, loaded under the trace, and the person folds once more | `fold/sfh-mmiotrace.txt`, `fold/sensor-hub/` |
| 6. Chassis type | the inventory; 31 (convertible) since 14 Dec | `inventory/machine.txt` |
| 7. Do the keys and the touchpad still send when folded | the person presses A and strokes the touchpad in each position | as 2 |

A key that types something is written as key 0; only the A keeps its number. `sfh-mmiotrace.txt` and `sensor-hub-trace.txt` are for the reader of the clean room (TOUCH.md, 4.2), not for the author of the driver.

## The starts

Two starts, because the sleeps need a computer on which mmiotrace has not run. Each time: press `e` in the start menu, add the words to the end of the line, and log in as `root` (no password).

| Start | Add to the line | Type | Which laptop |
|---|---|---|---|
| Registers | `copytoram log_buf_len=16M modprobe.blacklist=amdgpu,i915` | `mount -L R5TRACE /mnt && bash /mnt/laptop.sh only gpu` (AMD: `only fold touch gpu`) | Intel; AMD has done this |
| Sleeps | `copytoram log_buf_len=16M` | `mount -L R5TRACE /mnt && bash /mnt/laptop.sh only sleep long` | both |

Do what the lines with `>>>` ask. Have the charger connected, and a monitor with an HDMI cable at hand if there is one. Each step says what to do, gives 60 seconds to get ready (Enter starts at once) and counts down. A step that nobody does ends by itself.

What needs a person comes first:

| Step | The person | AMD | Intel |
|---|---|---|---|
| Inventory | nothing | 1 min | 1 min |
| `fold` | folds and turns the laptop, presses A, strokes the touchpad; then folds once more | 6 min | - |
| `touch` | touchpad and touch screen | 2 min | - |
| `gpu` | waits, stays near: the screen goes dark a few times | 4 min | 4 min |
| | connects a monitor, takes it out again | 2 min | 2 min |
| `sleep` | lid, power button, space bar (not on AMD), touchpad, charger out and in, charger out | 8 min | 8 min |
| **With a person** | | **23 min** | **15 min** |
| `sleep` | nothing: sleeps that wake by the clock | 3 min | 4 min |
| `long` | nothing: the battery test | 11 min | 11 min |
| **Total** | | **about 37 min** | **about 30 min** |

The times are the waits in the script added up, with an estimate for the saves. The two starts together need the inventory twice.

`touch` was also needed because the recording of 14 Dec missed the traffic of the touchpad. If the laptop hangs in a sleep, everything up to that sleep is on the stick.

## The card for the second round (both laptops)

The same for both laptops: the start in which nothing but the sleeps runs. No step of it loads a driver of the sensor hub again or uses mmiotrace.

1. Write the stick again, because the script changed. Connect the charger. Have an HDMI monitor at hand for the Intel laptop only.
2. In the start menu press `e` and add to the end of the line: `copytoram log_buf_len=16M`
3. Log in as `root` and type: `mount -L R5TRACE /mnt && bash /mnt/laptop.sh only sleep long`
4. Do what the lines with `>>>` ask: lid, power button, space bar (Intel only), touchpad, charger out and in, charger out. That takes about 9 minutes, with the inventory.
5. Leave the laptop open and do not touch it for about 14 minutes, until it says `Done. Type: poweroff`. If it stays dark for more than 12 minutes, hold the power button for 10 seconds. Everything up to that sleep is on the stick.

Then the Intel laptop once more, with the line of "Registers" in the table above: about 8 minutes. The AMD laptop has done that part. One stick does for all three starts: every start makes a folder of its own.

## Limits

- mmiotrace turns the other processors off. The register order is right, the times are not, and the deepest state may not be reached in those sleeps. The sleeps of the `sleep` and `long` steps run with all processors. The first round of `fold` does too, the second does not.
- The sleeps that wake by the clock run on the battery when `long` follows, because the charger is taken out before them. On 14 Dec they ran on the charger; `battery.txt` of each sleep says which it was.
- mmiotrace sees what a driver maps after it starts. Drivers that were there before (GPIO, NVMe) are covered by their own state and events only.
- The probes use names of functions in Linux 7.3. The script sets them once at the start and writes "probe not set" in `run.txt` for one that the kernel does not know.
