# air/OS groups 5 and 7 on the Intel ThinkPad, Linux against R5

Round 2 of the air/OS hardware groups (`docs/design/AIROS-HW-CAPTURE.md`), from the
ThinkPad's second capture (15 Dec 2026), read with `scripts/hw-trace/read-laptop-capture.py`.
The convertible's second run is still to come; the fix for group 7 is written once both
laptops are in, as one change (`AGENTS.md`, "reference first, whole diff, one round").

## Masking fault found in this run

`mask-capture.py` took the first six bytes of I2C trace data (`[22-00-38-02-23-00]`) for a
MAC address and replaced them. The address map lived in the live system's `/tmp`, so these
bytes are gone from this capture. They are rebuilt below from the HID over I2C specification
and the bytes that survived. Fixed: bus trace lines (`i2c_*`, `smbus_*`, `hda_*`) are no
longer searched for addresses, and an address may not be followed by another `-xx`.

## Group 7: touchpad SYNA8007 (06CB:CD8C) on I2C 1, address 0x2c

HID descriptor: command register 0x0022, data register 0x0023, input register 0x0024
(max 64 bytes), report descriptor register 0x0021 (665 bytes).

### What Linux sends, in order

| Time (s) | Command | Meaning |
|---|---|---|
| 121.602 | `22 00 01 08` | SET_POWER sleep (the previous driver let go) |
| 123.684 | read 1 byte at the address | presence check |
| 123.684 | `20 00`, read 30 | HID descriptor |
| 123.685 | `22 00 00 08` | SET_POWER on |
| 123.746 | `22 00 00 01` | RESET, 60 ms after power on |
| 123.749 | read 64 from the input register | the reset answer (`00 00`), read before anything else |
| 123.749 | `22 00 00 08` | SET_POWER on again |
| 123.810 | `21 00`, read 665 | report descriptor, 61 ms later |
| 123.867 | GET_REPORT feature 8, twice | Contact Count Maximum and Pad Type: `04 00 08 05`, 5 contacts, pad type 0 |
| 123.869 | GET_REPORT feature 7 | certification blob, 259 bytes |
| 123.876 | SET_REPORT feature 13 = 0, 4 = 3, 6 = 3 | Latency Mode normal, Input Mode touchpad, Surface and Button switch on |
| 123.887 | 13 = 1, 4 = 3, 6 = 0 | closed: high latency, both switches off |
| 123.901 | 13 = 0, 4 = 3, 6 = 3 | opened again |

Each SET_REPORT is ten bytes: `22 00 3<id> 03 23 00 04 00 <id> <value>`.

### Differences in R5

| # | Linux | R5 now | Where | Fix |
|---|---|---|---|---|
| 7.1 | SET_POWER on before anything else | never sent; R5 trusts the state the firmware or the previous system left. After the capture's own SET_POWER sleep, or a warm restart from another system, the touchpad stays asleep | `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.cpp:83-101` | send it |
| 7.2 | RESET, then read the reset answer from the input register, then SET_POWER on again | RESET is under `#if 0`, with the note that the report descriptor cannot be read after it. That note fits a reset whose answer is never read: the device waits with its line asserted until the input register is read | `HIDDevice.cpp:91-101`, `_Reset()` at 457 | Linux's order, the answer read with the input-ready line (or a bounded poll), and the 60 ms wait after power on |
| 7.3 | Latency Mode (feature 13) 0 when opened, 1 when closed | never written | `TouchpadProtocolHandler.cpp:183-200` | write it |
| 7.4 | When closed: surface and button switch 0 | stays on; R5 keeps reading reports nobody wants | `TouchpadProtocolHandler.cpp` (no Close) | a `Close()` that turns both off; Open turns them on again. The device itself stays powered (`HIDDevice::Close()`), as now |
| 7.5 | Order: latency, input mode, switches | input mode, switches | `TouchpadProtocolHandler.cpp:192-197` | Linux's order |
| 7.6 | Contact Count Maximum and Pad Type read with GET_REPORT | not read, so R5 does not know whether the pad is a clickpad | `TouchpadProtocolHandler.cpp` | read feature 8; pad type 0 (clickpad) is what the button handling needs |

### TrackPoint (PS/2, Elan)

| # | Linux | R5 now | Where | Fix |
|---|---|---|---|---|
| 7.7 | `E1` answers `03 4B`: variant 3 (Elan), firmware 0x4B; Linux takes it as a TrackPoint | accepts only variant `01` (IBM), so the Elan TrackPoint is driven as a plain PS/2 mouse | `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_trackpoint.cpp:44-46` | accept the variant byte of Elan as well |
| 7.8 | after detection: `E2 81 4A 80` (sensitivity 128), `E2 2C` read (configuration, `20`), `E2 81 58 FF` (drag hysteresis 255), `F3 64` (100 reports/s), `E8 03` (8 counts/mm), `E6` (scale 1:1), `F4` (enable) | none of the register writes | `ps2_trackpoint.cpp` | the same writes |

## Group 5: sleep on the ThinkPad

R5 has no system sleep yet. It only reports what the firmware offers (`cpu.cpp:436`,
`R5_POWER_F_S0IX`, `docs/POWER.md` section 5). Sleep itself is step 4 of `docs/POWER.md`
section 8, its own round after the owner's go. So group 5 is no list of differences. It is the
reference that step 4 is built against:

- Offered: `s2idle` (default) and `deep`. FADT revision 6, flags `0x0020c4a5` with
  `LOW_POWER_S0_IDLE_CAPABLE`; DSDT has `_S3_ _S4_ _PTS _WAK _LID _PRW`; LPIT present; LPS0
  device `INT33A1` (`\_SB_.PEPD`).
- All four cycles (s2idle with the RTC, deep with the RTC, lid, power button) slept and woke,
  `suspend_stats/success` 0 → 4. Wake IRQ 14 for the RTC s2idle, IRQ 9 (SCI) for lid and button.
- s2idle reached the deepest state: in a sleep of about 5 s, SLP_S0 residency 3.59 s,
  package C10 4.08 s, low-power-idle CPU residency 4.10 s.
- Wi-Fi (iwlwifi) came back after s2idle and after deep.
- The order of every device callback, the slowest callbacks, the xHCI events and the
  touchpad's I2C traffic at resume are in `reference/g5-sleep.md` of the capture.
