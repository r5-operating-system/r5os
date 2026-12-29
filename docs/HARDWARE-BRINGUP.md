<!-- SPDX-License-Identifier: MIT -->
# Hardware bring-up: reference first, whole diff, one round

This page is for anyone, human or AI agent, who writes or fixes an R5 driver on real hardware: display, GPU, audio, Wi-Fi, input, and so on. The short rule is in `AGENTS.md` ("Hardware and driver work").

## Why

In Nov 2026 the HDMI work (PR #4712) took eight USB sticks on the test hardware. Each stick tested one guess: an address, a PSP variant, a clock. Then one Linux boot was traced on the same hardware, and a single full comparison of our HDMI path against it found **16 differences at once** (`generated/hdmi-handover/round-9-lead-review.md`). One of them, an old Haiku register read, had kept the display block closed through six of those sticks. With one guess per stick, those 16 differences would have been 16 more sticks.

A hardware test round costs an evening. A trace costs one boot.

## The method

1. **Capture the reference on the same hardware.** Boot a Linux live image with the driver blacklisted. Read the relevant registers before the driver loads, record an mmiotrace while it loads, read them again, and keep dmesg and the debugfs state. See "Capture" below. Later, the hardware report stick (issue #4713) does this for anyone.
2. **Decode the whole path.** Name every register access (`mmio-decode.py`), rebuild every firmware command (`dmub-commands.py` for AMD DMUB), and decode values per field (`reg-fields.py`). Work out the order of the calls from the trace, together with the Linux source that made them.
3. **Compare the whole R5 path against it,** step by step: every write, every value, the order, every firmware command and its parameters, and what Linux does at init that we skip. Write the complete list of differences, ranked, each with the trace line and the R5 file and line.
4. **Fix all of them in one change.** A difference that is deliberate is explained in the driver's doc. Do not stop at the first finding.
5. **Then test on hardware,** with read-back logging of the values that matter, so a failure names itself.

When two sessions work on the same driver, both make their own complete diff, and the lead compares the two lists.

## Limits

- **Clean room:** never trace, dump or read the Linux code of a driver that R5 writes clean-room. The current case is the CS35L41 speaker amplifier (`cs35l41`, `cs_dsp`).
- **Open drivers only:** trace amdgpu, i915/xe, nouveau and the like. Do not trace proprietary drivers, such as NVIDIA's.
- **Licences:** Linux register headers (`asic_reg/*_offset.h`, `*_sh_mask.h`) are MIT (AMD); they are fetched for decoding and are not copied into R5 code. The values found in a trace are facts about the hardware; the code that uses them follows the normal R5 licensing rules (`AGENTS.md`, "Licensing").
- **Privacy:** a trace from the project's own test hardware stays in the repository's `generated/` area. A report from someone else's hardware goes through the hardware report stick, which removes serial numbers (issue #4713).
- **Owner override:** the owner can decide to test a single guess on hardware without a full diff. When the owner says so, follow that, and note it in the handover.

## Capture (AMD GPU example)

`scripts/hw-trace/capture-trace.sh` is the script used for the HDMI work. The stick was the Arch Linux ISO with an extra boot entry (`modprobe.blacklist=amdgpu`) and a FAT data partition labelled `R5TRACE` holding the script. The stick is written with `scripts/write-stick.py` like every other stick. On the hardware:

```
mount /dev/disk/by-label/R5TRACE /mnt && bash /mnt/trace.sh
```

The Arch kernel has `CONFIG_MMIOTRACE=y`. mmiotrace runs with one CPU online and writes the trace through `trace_pipe`. The per-CPU buffer is kept at 64 MiB so the live system does not run out of memory. The HDMI trace was 5.3 million lines (228 MB).

Windows does not give the `R5TRACE` partition a drive letter (the stick is an ISO hybrid). Copy it raw with elevated Python (read only), then extract the files with `mcopy` in WSL.

For the AMD IOMMU (#4719) the start cannot be traced (the driver is built into the kernel). `scripts/hw-trace/iommu-capture.sh` reads the IVRS, the IOMMU registers and the groups per boot mode instead; the stick card is in `docs/design/IOMMU-RESEARCH.md`, section 7.

For USB on Thunderbolt 3 ports (#5261) `scripts/hw-trace/capture-usb-tb.sh` saves the xHCI registers and every PORTSC from debugfs, the ACPI tables, and the Thunderbolt state, then rebinds the Thunderbolt xHCI with the stick attached (the controller reset that R5 does at boot) with the xHCI debug messages on and an mmiotrace. Boot the live system with `copytoram`, because its own stick is on that controller.

For the processor handshake and HWP on the X1 Carbon Gen 8 (#5614), `scripts/hw-trace/capture-x1-power.sh` saves the ACPI tables (`acpidump` when the live system has it, the raw tables from `/sys/firmware/acpi/tables` always), the `_OSC` and `_PDC` lines of dmesg, the CPU flags that make Linux's capability word, the `intel_pstate` state, and the MSRs `0xce`, `0x19b`, `0x19c`, `0x1a0`, `0x1a2`, `0x1aa`, `0x1b0` to `0x1b2`, `0x1fc` and `0x770` to `0x777` of every CPU: idle, every 10 s under a load of one busy loop per CPU (`LOAD_SECONDS`, default 120), and idle again. It uses `rdmsr` when msr-tools is installed and `/dev/cpu/N/msr` otherwise, and writes nothing to the hardware. Linux logs the processor `_OSC` only at debug level, so add to the kernel line:

```
dyndbg="file drivers/acpi/acpi_processor.c +p; file drivers/acpi/processor_pdc.c +p; file drivers/acpi/bus.c +p" log_buf_len=16M modprobe.blacklist=iwlwifi,btusb,e1000e,r8152,cdc_ether
mount -L R5TRACE /mnt && bash /mnt/capture-x1-power.sh
```

The blacklist keeps Wi-Fi, Bluetooth and Ethernet off. The script still takes MAC addresses, IPv6 addresses and lines that name an SSID out of every dmesg copy, and leaves the MSDM table (the Windows product key) and SLIC out of the ACPI tables. The load loops stop when the script ends, also on Ctrl+C. The output is in `out-x1-power/` on the stick. Compare it with R5's `R5 ACPI:`, `R5 HWP` and `R5 thermal:` lines (`docs/POWER.md`, "ACPI processor handshake").

For the laptop groups of the air/OS work (sleep, Intel laptops, touchpads, audio, Bluetooth LE) one stick runs every capture with one command on either laptop: `scripts/hw-trace/make-laptop-stick.sh` builds it, `capture-laptop.sh` runs as `laptop.sh`, and `read-laptop-capture.py` turns the result into one reference file per group. The plan and what each step records: `docs/design/AIROS-HW-CAPTURE.md`. The same stick records what the sleep of R5 needs, with the registers of the graphics chip and the power controller: `docs/design/SLEEP-LINUX-CAPTURE.md`. With the test videos of `make-video-tests.sh` on it, it also records how Linux plays a video: `docs/design/VIDEO-LINUX-CAPTURE.md`.

## Decode

The headers come from the Linux tag the trace was made with, for example v6.12:
`drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_2_1_0_offset.h` and `dcn_2_1_0_sh_mask.h`.

```
# every named DCN register access; BAR from the trace's MAP lines,
# bases from IP discovery (DMU, DCN 2.1)
scripts/hw-trace/mmio-decode.py --trace trace.txt \
    --offsets dcn_2_1_0_offset.h --bases 0x12,0xC0,0x34C0,0x9000,0x2403C00 \
    --bar 0xd0500000 --writes-only > dcn-writes.txt

# every DMUB inbox command (VBIOS tables that Linux runs in the DMCUB)
scripts/hw-trace/dmub-commands.py --trace trace.txt --bar 0xd0500000 \
    --wptr 0x19d00 --ring 0x82fecb100

# fields of a value
scripts/hw-trace/reg-fields.py dcn_2_1_0_sh_mask.h DIG1_DIG_BE_CNTL=0x10030200
```

The register BAR is the `MAP` line whose map id has the most `R 4` accesses. The inbox ring address is the address of a command's first byte, written just before a `DMCUB_INBOX1_WPTR` write, minus (`wptr` - `0x40`).

## The first use

- **Data:** `generated/hdmi-logs/round-7-linux/` (before and after values, dmesg) and `generated/linux-live/out/trace.txt`.
- **Results:** `generated/hdmi-handover/round-7.md` (the cause of the closed display block, an old `CONFIG_MEMSIZE` read; fixed in #4714) and `round-9-lead-review.md` (the 16 differences in the HDMI enable path).
