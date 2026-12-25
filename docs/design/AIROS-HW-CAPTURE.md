<!-- SPDX-License-Identifier: MIT -->
# air/OS laptop groups: the Linux reference capture

Step 1 of the hardware groups in `docs/design/AIROS-FEATURES.md`: 5 (sleep, wake and power), 6 (Intel laptops), 7 (touchpads), 8 (audio) and 10 (Bluetooth LE multi-link). AGENTS.md: reference first, whole diff, one round (`docs/HARDWARE-BRINGUP.md`). This round changes no R5 code. It records what Linux does on the two test laptops, so the next round can compare the whole R5 path per group, field by field, and fix every difference in one change before a stick.

Machines: the AMD convertible (touch screen, sensor hub) and the Lenovo X1 Carbon Gen 8 (Intel). The same stick and the same command run on both; the script finds the machine itself.

## Tools

| File | Runs on | What it does |
|---|---|---|
| `scripts/hw-trace/make-laptop-stick.sh` | WSL (lead) | Builds the stick image: fetches the packages, then calls `make-trace-stick.sh` with the files below. |
| `scripts/hw-trace/fetch-arch-pkgs.py` | WSL (lead) | Downloads Arch packages of the ISO's date that the ISO lacks (today: `bluez`, `bluez-utils`), with dependencies, `.sig` files and the repository's SHA-256. `--dry-run` lists them. |
| `scripts/hw-trace/capture-laptop.sh` | laptop (`laptop.sh` on the stick) | All captures, one command. Saves after each step. |
| `scripts/hw-trace/laptop-tools.py` | laptop | MSR reads, input recording (hidraw, evdev), lid wait. Read only. |
| `scripts/hw-trace/mask-capture.py` | laptop | Masks the capture before each save (see "Privacy"). |
| `scripts/hw-trace/read-laptop-capture.py` | WSL or Windows (lead, next round) | Turns a capture into the reference: one Markdown file per group, plus `xhci-sequence.txt` and `device-pm.tsv`. |

The stick is written only with `scripts/write-stick.py`; it is read back with `scripts/read-stick-logs.py --trace <file>` (a raw copy of the R5TRACE partition), then `mcopy -s` in WSL.

## The run, in order

Since 24 Dec 2026 the script has two more steps for the sleep of R5, `gpu` and `long`, more sleeps, and a step `fold` for `docs/design/TOUCH.md`. The order is now `fold`, `touch`, `gpu`, then the other steps, and every step counts down instead of waiting for Enter. They are in `docs/design/SLEEP-LINUX-CAPTURE.md`, with the kernel line that the `gpu` step needs.

Everything first goes to `/tmp/r5lap` (the live system runs from RAM with `copytoram`). After each step the script masks and copies to `R5TRACE:/out-laptop-<amd|intel>-<n>/`, so a hang later loses nothing. The services that would act on their own are stopped: iwd (no scans, no network names), and logind's handling of the lid and the power button (a `systemd-inhibit` block). A `cat /dev/kmsg` runs for the whole session; each step writes an `R5MARK` line into the kernel log and into the event trace, so the reader can cut both by step.

| Step | Owner does | Takes |
|---|---|---|
| 0 Packages | nothing | about 2 min (keyring) |
| 1 Inventory | nothing | 30 s |
| 2 Touch | touchpad, touch screen, TrackPoint, in short named steps | 1 to 2 min |
| 3 Keys | brightness, volume, mute keys | 30 s |
| 4 Audio (Intel) | hears two short tones | 1 min |
| 5 Bluetooth LE | pairing mode, picks two numbers, uses both devices | 3 min (skip with `s`) |
| 6 Sleep | closes and opens the lid, presses the power button once | 5 min |
| 7 xHCI trace | nothing (re-plugs the stick only if asked) | 1 min |

## What is recorded, per group and machine

### Group 5: sleep, wake and power (both machines)

air/OS commits: S3 resume (`25abe7f`, `204bdc3`, `dae6c31`, `1db94b0`, `abd359f`), USB through suspend to idle (`56f4e8d`, `c25db3b`), AMD PMC (`f9c5776`, `170447d`), amd_pstates (`252a1c6`, `9e25029`, `5e303bb`).

- **Which states exist:** `/sys/power/state`, `mem_sleep` and `disk`; the FADT (flags such as `LOW_POWER_S0_IDLE_CAPABLE`, PM1 and GPE blocks, SCI); `_S3_`, `_PTS`, `_WAK`, `_LID`, `_PRW` in DSDT and SSDTs; LPIT. The ACPI tables are copied from an allowlist only (DSDT, SSDTs, FACP, FACS, APIC, LPIT, FPDT, ECDT, MCFG, HPET, CRAT, CDIT, IVRS, DMAR); never MSDM (a licence key).
- **Four sleeps:** (1) suspend to idle woken by the clock after 20 s, with the stick's own FAT partition mounted and a file open, read back after resume (the "open disk on USB" case); (2) S3 (`deep`) the same way, only when the firmware offers it; (3) the default sleep woken by opening the lid; (4) woken by one short press of the power button. The clock stays armed as a safety net in (3) and (4).
- **Per sleep, before and after:** `suspend_stats`, `pm_wakeup_irq`, every GPE and SCI count (`/sys/firmware/acpi/interrupts`), `wakeup_sources`, low-power residency, the AMD PMC (`s0ix_stats`, `smu_fw_info`, idle mask) or the Intel PMC (`slp_s0_residency_usec`, substates, LTR, power gating, package C-states), cpufreq and CPPC/HWP sysfs, the power MSRs of every CPU (AMD: HWCR, P-state limits and definitions, CPPC; Intel: platform info, HWP, energy bias, C-state limit), the USB tree, network devices, input devices, Bluetooth links, GPU power state.
- **During each sleep:** the kernel log with `pm_print_times` (every device callback and its time), `pm_debug_messages`, dynamic debug of `s2idle.c` (the LPS0 `_DSM` calls), `sleep.c`, the EC (GPE and `_Qxx` queries), `amd_pmc` or `intel_pmc_core`, and `xhci_hcd`; trace events `power:suspend_resume`, `power:device_pm_callback_start/end` (the device order), `xhci-hcd` commands, port status and slot events (not the transfer events), the touch devices' I2C traffic, and the HDA verbs on the Intel laptop.
- **Wi-Fi back:** the device, its driver and the number of networks a scan sees, before and after; no network names are kept.
- **Step 7, the xHCI registers:** the controller that holds the stick is unbound, then bound again under mmiotrace, put to sleep for 20 s and woken; every register access of probe, suspend and resume. Last, because it unbinds the stick's controller; only with `copytoram`.

### Group 6: Intel laptops (both machines; Intel parts on the X1)

air/OS commits: `intel_hid` (`adb51fe`), `acpi_video` (`fb3d9aa`), i2c_hid on Intel GPIO (`adc2238`, `87c5595`, `389fc5b`, `d225744`), pch_i2c (`09df19f`), SMBIOS chassis type (`9d8c37e`).

- **Inventory:** every ACPI device with its HID, path and `_STA` (the reader picks INT33D5 intel-hid, LNXVIDEO, lid, buttons, EC, LPS0, LPSS I2C, GPIO controllers, AMD PMC, WMI, ThinkPad and HP devices); every PCI device with its power state, D3cold and ACPI path; I2C devices with their ACPI node; `/proc/interrupts`; the pin control and GPIO debugfs (the interrupt pin of each I2C HID device and how it is configured); backlight devices; DMI chassis type, BIOS version and date (no serial numbers).
- **Keys:** 25 s in which the owner presses brightness up and down, volume up and down, mute and microphone mute. Recorded from each input device that has those keys: which device sent which key, and the scancode. Any event frame with another key is dropped, so typing cannot end up in the capture. At the same time the kernel log has the EC queries, ACPI notifications, video, intel-hid, thinkpad_acpi, hp-wmi and WMI messages, and the GPE counts before and after.
- **Intel power and display bits (X1):** in every snapshot the PMC files above and i915's `runtime_pm_status`, `dmc_info` (DC states), `power_domain_info`, `edp_psr_status`, `frequency_info` and `drpc`. Only these named files are read: some debugfs files act when read.
- **Not captured:** tablet mode (`tabletmode`, intel_hid's switch): the X1 has no hinge, and the convertible's hinge sensor stayed out of this round (owner, 14 Dec 2026). It is in the later step `fold`, for `docs/design/TOUCH.md`. The Haswell GT2 server ID (`44549b4`) needs no capture.

### Group 7: touchpads (both machines)

air/OS commits: `f1f2b36`, `c3d35da`, `abd359f`.

- **I2C HID (the convertible's touchpad and touch screen):** the I2C adapter of each device is traced (only those adapters), then `i2c_hid_acpi` and `hid_multitouch` are unloaded and loaded again, so the whole probe is recorded: the HID descriptor read, SET_POWER, RESET, GET/SET_REPORT of the feature reports (Input Mode, Surface/Button switch, Contact Count Maximum, Pad Type, certification), with i2c-hid and hid-multitouch debug messages. Each report descriptor is saved.
- **PS/2 and SMBus (the X1's touchpad and TrackPoint):** i8042 debug on (keyboard bytes stay hidden: `unmask_kbd_data` is off by default), the AUX port is rescanned, so the psmouse protocol detection, the Synaptics InterTouch hand-over to RMI4 over SMBus and the TrackPoint pass-through are in the log; the SMBus adapter is traced too.
- **Less than a minute of use:** one finger, a two-finger scroll, two clicks, a palm; on the touch screen one finger, five fingers and a palm; the TrackPoint. Raw reports of every digitizer hidraw node and the events of every pointer evdev node, with the I2C traffic of each report.
- **Resume:** the same I2C traffic during the four sleeps (group 5), for `abd359f` (contacts again after a sleep).
- **Not captured:** an Elantech PS/2 touchpad (`c3d35da`): neither machine has one; that commit will be marked not tested on hardware.

### Group 8: audio (the X1 only)

air/OS commits: `fe4dc94`, `afbef6d`, `585b5fd`, `aec3e47`.

- **Codec:** `/proc/asound/card*/codec#*` (every widget), `vendor_id`, `subsystem_id`, `revision_id`, `chip_name`, the firmware pin defaults (`init_pin_configs`) and Linux's changes to them (`driver_pin_configs`), hints, `alsa-info`, mixer controls. The X1's codec is read here, not assumed (the design doc says ALC287; the capture decides).
- **Every verb:** all sound modules are unloaded, then the legacy HDA driver is loaded (`snd_intel_dspcfg dsp_driver=1`, not SOF: R5's hda driver takes the legacy path) with the `hda` and `hda_controller` trace events on. Recorded per step: the probe, playback of a tone, the stop, power save after 14 s of silence, a second tone (resume from power save), and system sleep and resume (group 5). Realtek COEF writes (index, value) are register values, facts for R5's codec code.
- **Clean room:** if the machine has a Cirrus CS35L41 amplifier (ACPI CSC3551/CSC3556), the audio step does nothing. On the convertible the audio step is skipped altogether: group 8 is the X1, and its amplifier is R5's own clean-room driver (`docs/HARDWARE-BRINGUP.md`, "Limits").

### Group 10: Bluetooth LE multi-link (the convertible; the X1 skips)

air/OS commits: `54095cc`, `59969a7`.

- `btusb` is unloaded and loaded again under `btmon`, so the controller's whole start is in the HCI trace (version, buffer sizes, LE features, accept list, data length).
- An LE scan of 25 s; the device list is shown on the screen only; the owner types the numbers of two devices. Each is paired, trusted and connected with a NoInputNoOutput agent (Just Works: nothing to type on the device).
- 20 s of use of both devices at once: two LE links, connection parameters, MTU exchange, data length, PHY, pairing method, notifications under load and flow control (Number of Completed Packets).
- Both links stay up through the four sleeps; after them the owner uses both devices again for 15 s: suspend and resume as the controller sees it (Controller Suspend/Resume with the wake reason), disconnects and reconnects, and the seconds until both are back.
- At the end both devices are removed from the live system. The devices themselves may remember the pairing; pair them again in Windows if they no longer connect there.

## Privacy

`mask-capture.py` runs before every save; nothing unmasked reaches the stick.

- MAC and Bluetooth addresses become `MAC-<n>` (the same address keeps its number through the run, so two devices stay apart); all-zero and broadcast addresses stay.
- Wi-Fi network names, Bluetooth names and aliases, serial numbers, Bluetooth keys (LTK, IRK, CSRK, link keys, random values) and the values of Bluetooth notifications (key presses) become `<masked>`.
- The raw btmon file stays in RAM; only its masked text is saved. Binary files other than ACPI tables and HID report descriptors are deleted.
- No DMI serial numbers, no product keys (MSDM is never copied), no typing (the keys step drops frames with other keys; i8042 hides keyboard bytes).

## The reference (next round)

`read-laptop-capture.py <out-laptop-amd-1>` writes into `<capture>/reference/`:

- `g5-sleep.md`: states, FADT flags, sleep objects; per sleep: wake source and IRQ, GPE/SCI counts, wakeup sources, PMC residency, MSR and cpufreq changes, USB and network before and after, the LPS0 and PMC messages, the slowest callbacks, the suspend and resume steps, the device callbacks of the subsystems that matter, xHCI commands and port events, touch I2C and HDA verbs at resume. `device-pm.tsv` has every callback.
- `g6-intel.md`: the ACPI devices that matter, backlight, each key with its device, scancode and the ACPI/EC/WMI messages behind it, GPEs, the I2C and GPIO controllers and interrupt lines, Intel PMC and i915 power state.
- `g7-touch.md`: per I2C HID device the HID descriptor field by field and the probe conversation decoded (register, command, report type and id); per digitizer the report layout (every field with bit offset, size, collection, logical range) and what the session's reports carried (contact count, tip, confidence, contact IDs, X/Y ranges); evdev counts; the PS/2 probe bytes.
- `g8-audio.md`: codec IDs, the pin defaults decoded (port, device, location, association, sequence) with Linux's changes, and every verb that sets something, per step, COEF writes as `COEF[index] = value`.
- `g10-bt.md`: controller values, the start commands in order, each link's events, L2CAP/ATT MTU/SMP fields, load per connection and per second, suspend, resume and reconnect.
- `xhci-sequence.txt`: every xHCI register access of probe, suspend and resume, named (capability, operational, PORTSC per port, runtime and interrupter registers, doorbells) with USBCMD, USBSTS and PORTSC bits decoded and repeated polls folded.

In the next round each group's R5 path (R5's own files and air/OS's commits) is compared against its file, every difference listed with the reference line and the R5 file and line, and all fixed in one change.

## First run (14 Dec 2026) and what it taught

Both laptops ran every step. Four things recorded nothing and are fixed in the scripts: the I2C/SMBus traffic of the touch devices (the adapter number was read wrongly), the X1's audio (SOF stayed bound; the step now unbinds the controller and binds the legacy driver), the kernel log from the first sleep on (`cat /dev/kmsg` stops at the first overrun; `laptop-tools.py kmsg` goes on, and the kernel line gets `log_buf_len=16M`), and Wi-Fi (iwd had removed the interface; the script now adds one). Two masking gaps (colour-coded bluetoothctl lines, PCIe serial numbers) are closed. A second, shorter run fills the gaps: `only touch sleep` on the convertible, `only touch audio sleep` on the X1. The X1's codec is an ALC285. The unbind alone was not enough on the X1: SOF's modules keep `snd_intel_dspcfg` loaded, so its choice of SOF stood and `snd_hda_intel` refused the controller ("no soundcards"). The X1 boots the capture stick with `snd_intel_dspcfg.dsp_driver=1` on the kernel line; the script warns when it is missing, stops the audio step with a clear line when the choice is not 1 or no HDA-Intel card appears, and `only audio` runs that step alone. The X1's digital microphones do not work under Linux this way, which does not matter: the legacy HDA path is the one R5 takes.

## Limits

- Linux 7.3 from the Arch ISO of 1 Dec 2026; where a trace event or debug message has another name in that kernel, the script reports it and goes on (`event ...: not in this kernel`, `dyndbg not applied`).
- mmiotrace takes the other CPUs offline while it runs; only the xHCI step uses it, last.
- A sleep can hang the machine. Everything before it is already on the stick; the card tells the owner to hold the power button and send what is there.
- Not captured: Elantech PS/2, tablet mode, SDIO (group 11), Wi-Fi association (no network is joined).
