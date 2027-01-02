<!-- SPDX-License-Identifier: MIT -->
# Sleep on the Intel laptop: the steps

For the first real sleep of the Intel laptop (`docs/POWER.md`, section 6). About fifteen minutes.

**R5 must be on the disk inside the laptop.** From a USB disk it stays awake, on purpose ([#5941](https://github.com/r5-operating-system/r5os/issues/5941)).

## Before (the lead)

Put this in `/boot/system/settings/kernel/drivers/sleep`, owned by root, and restart:

```
s3 true
automatic true
```

`automatic true` makes Sleep in the menu and the lid work. S3 goes first because it loses the most. For the second round, `s0ix true` is added; S0ix then comes first.

## Round 1: S3

Plug in the external screen and a USB mouse. Play a song in MediaPlayer. Save your work first.

| # | Do | See |
|---|---|---|
| 1 | Deskbar menu, Sleep | Both screens go off, and the light of the laptop goes slowly on and off |
| 2 | Wait 20 seconds, press the power button briefly | Both screens come back within 10 seconds |
| 3 | Move one finger, then scroll with two, then tap | The pointer moves and the page scrolls. The first movement may come a second late |
| 4 | Listen | The song goes on |
| 5 | Open a website | Wi-Fi joins by itself within half a minute |
| 6 | Move the USB mouse, and put in a USB stick | Both work |
| 7 | Press the microphone key, and Fn with the space bar | The microphone light and the keyboard light follow |
| 8 | Pull out the external screen. Close the lid, wait 20 seconds, open it | It slept, and wakes by itself |
| 9 | Do steps 3 to 7 once more | The same |
| 10 | Do step 8 three more times | It wakes every time |

## Round 2: S0ix

Add the line `s0ix true`, restart, and do steps 1 to 9 again. The light can behave differently.

If a screen stays black: wait one minute, hold the power button for 10 seconds, and note the step. Do not go on with that round.

## After (the lead)

In the syslog:

| Line | Means |
|---|---|
| `sleep: cannot sleep: ...` | that driver or device still refuses |
| `i2c_hid: ...: switched on after the sleep: No error` | the touchpad came back without a reset |
| `i2c_hid: ...: reset after the sleep: ...` | it needed a reset; the text after it says whether that worked |
| `i2c_hid: ...: failed to fetch HID report: ...` | a read failed. After five of these lines it stays quiet until a read works. The set-up is tried five times, in about 15 seconds |
| `pch_i2c: the controller did not come back ...` | the controller has no power, or is still in reset |
| `input ready: the pad lost its settings in the sleep: ...` | the firmware changed the pad, and R5 put it back (or could not) |
| `sleep: S0ix: rested ...` | how deep S0ix was |

## When the touchpad does not come back

Then record Linux on this laptop before anything is changed, once with S3 and once with S0ix (`s2idle`):

- an mmiotrace of both I2C controllers (00:15.0 and 00:15.1) from before the sleep until after the first touch, including the private registers from 0x200 on;
- the debug lines of `i2c_hid` for the same time.

`docs/design/SLEEP-LINUX-CAPTURE.md` has the way to record.
