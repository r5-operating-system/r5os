# air/OS group 6: laptop keys and input-ready lines, Linux against R5

Round 2 of the air/OS hardware groups (`docs/design/AIROS-HW-CAPTURE.md`). The Linux
reference comes from the laptop capture of 14 Dec 2026 on both test laptops (the AMD
convertible and the Intel ThinkPad), read with `scripts/hw-trace/read-laptop-capture.py`
(`reference/g6-intel.md`). Raw captures are not in the repository.

## What Linux does

| Key | AMD convertible | Intel ThinkPad | What the OS does |
|---|---|---|---|
| Brightness up | EC query 0x12, then Notify(0x86) on the panel output below `\_SB_.PCI0.GP17.VGA_`; the keyboard also sends AT `e0 2b` (set 1 `0xab`), which Linux leaves unmapped | EC query 0x14, then Notify(0x86) on the panel output below `\_SB_.PCI0.GFX0` | `acpi_video` turns the notify into a BRIGHTNESSUP key; the desktop changes the backlight |
| Brightness down | EC query 0x11, Notify(0x87); AT `e0 2b` again (the same code as up) | EC query 0x15, Notify(0x87) | BRIGHTNESSDOWN key |
| Volume up / down / mute | AT `e0 30` / `e0 2e` / `e0 20` | the same codes | VOLUMEUP / VOLUMEDOWN / MUTE keys |
| Microphone mute | HP WMI event, scancode 0x270 (`hp-wmi`); the keyboard also sends `0x82 0x82 0x58`, which Linux ignores | ThinkPad HKEY event 0x101B, hotkey index 0x1a (`thinkpad_acpi`, EC query 0x6a) | MICMUTE key; the mixer mutes the capture, the key light follows |

The backlight did not change on Linux during the capture: the live system has no
desktop that acts on the keys. Changing the level is the OS's job on both laptops.

I2C HID input-ready lines (`/proc/interrupts`): the AMD touchpad SYNA32CB is on
`amd_gpio` pin 17, the touch screen ELAN2513 on pin 12. On the ThinkPad SYNA8007 is on
`intel-gpio` 100 of `INT34BB` (Comet Lake LP). The capture's pinctrl dump gives the
ACPI GPIO numbering of that controller: groups of 32 numbers, pad 0 → 0, 25 → 32,
51 → 64, 68 → 96, 93 → 128, 117 → 160, 141 → 192, 181 → 256, 205 → 288; pads 59-67 and
229-243 have no GPIO number. GPIO 100 is pad 72 (`IMGCLKOUT_0`), DW0 `0x40800102`
(RX inverted, TX disabled, GPIO mode). The pad registers have three DWs (16-byte stride).

## Differences in R5

| # | Linux | R5 now | Where | Fix |
|---|---|---|---|---|
| 1 | Notify 0x86/0x87 on the panel output becomes a brightness key | No driver listens to the video bus; the keys do nothing on either laptop | no `acpi_video` in `distro/` or `haiku/` | Port air/OS `acpi_video` (MIT, air/OS commit fb3d9aa): a keyboard device that sends Consumer Display Brightness Increment/Decrement |
| 2 | The desktop sets the backlight | No command sets the brightness: `screenmode` has no brightness option; the accelerant hooks `B_SET_BRIGHTNESS` exist (`radeon_hd`, `intel_extreme`) and `BScreen::SetBrightness()` reaches them | `haiku/src/bin/screenmode/screenmode.cpp` | A brightness option for the command, through `BScreen::SetBrightness()`, and default shortcuts for both keys |
| 3 | AT `e0 2b` is unmapped | Also unmapped (`kATKeycodeMap[0xaa]` is 0) | `haiku/headers/private/input/ATKeymap.h` | None; it must stay unmapped or the AMD laptop would see two presses |
| 4 | Volume and mute keys | Mapped to Consumer Volume Increment/Decrement/Mute and bound to `setvolume` by the default `shortcuts_settings`. That file is installed in the image's home; whether a new person's home under `/boot/home/users/` gets it is not checked | `ATKeymap.h`, `haiku/build/jam/images/definitions/regular:388`, `InputAgent.cpp` A person without the file gets the default list from the input agent; the image's file and the Keyboard shortcuts page have the same list (see "Shortcuts") |
| 5 | HP WMI 0x270 becomes MICMUTE | No WMI driver | none | New `hp_wmi` driver (WMI event GUID of `\_SB_.WMID`), sending Consumer Microphone Mute (or the closest usage) |
| 6 | ThinkPad HKEY 0x101B becomes MICMUTE, and the key's LED follows the mixer | No ThinkPad driver | none | New `thinkpad_acpi` driver (`LEN0268`, `MHKC`/`MHKP` event read, `MMTS` LED), sending the same key |
| 7 | MICMUTE mutes the capture in the mixer | No command toggles the input mute | `haiku/src/bin/setvolume.cpp` (output only) | A capture-mute option, bound by default |
| 8 | The ThinkPad touch screen's input-ready line is GPIO 100 of INT34BB | `InputReadyLine` knows only INT344B (Sunrise Point LP) with a fixed pad offset 0x400 and stride 8, so the ThinkPad falls back to a tight read loop | `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.cpp:44-74` | Add INT34BB with the group table above; read the pad base from the community's PADBAR register instead of a constant; stride from the controller (16 here) |
| 9 | AMD pins 12 and 17 | Known (AMDI0030) | `InputReadyLine.cpp:72` | None |

## Level on the screen

The owner chose (14 Dec 2026) to design an on-screen level for brightness, volume and
microphone mute now. Mockup: `generated/LEVEL-OSD-MOCKUP.html` (local). The owner approved it on 14 Dec 2026: it follows
the theme as the notifications do, light and dark, round with R5 Modern, square with R5, Haiku's
look with Classic, the plain panel without glass; bottom centre, above a Deskbar at the bottom;
shown on a key press, gone 1.5 s after the last one with a 150 ms fade. Haiku has no brightness,
microphone or keyboard-light icon, so the level's icons are drawn new (owner, 14 Dec 2026), as one
family in the style of zuMi's Speaker icon (hvif-store.art #1068, MIT): glossy gradients, a thick
black outline, seen at an angle. The speaker is zuMi's own icon, unchanged. Volume later moved
to Haiku's own round speaker (below), so zuMi's icon is no longer used and needs no credit.

| Icon | State |
|---|---|
| Microphone on and off | approved: a tilted microphone, metal head with grille, blue band, black handle; off adds a red cross |
| Keyboard light off, low, high | approved: one keycap in perspective that lights up itself (grey, soft yellow, nearly white), with three rounded yellow lines above it that start apart, short for low and long for high; no glow |
| Brightness off, low, high | approved: the plainest sun in the Haiku way, a disc with one yellow-to-orange gradient and eight rounded lines with space between them, disc and lines outlined in dark orange-brown; short lines for low, long for high; off is a dark grey sun with dark lines. Its outline is not zuMi's thick black one |
| Volume low, medium, high | approved: Haiku's round Speaker icon (Haiku, Inc., MIT; hvif-store.art #324), unchanged colours, made smaller at the left; one, two or three arcs at the right in the sun's yellow (#ffb800) with its dark orange-brown outline (#8a4a00) and rounded ends, all inside the icon, so volume and brightness read as one set and stay visible on the dark theme |
| Volume off | approved: the same speaker with Haiku's own red cross from Speaker Box Muted taken over unchanged (path, #800000 outline, #ffabab to #ea0606), at full size at the lower right of the speaker |

The approved shapes become HVIF through a generator script, like the Writan icons, with a line in
`docs/ICONS.md`. Every source shape is Haiku's (MIT) or drawn new for R5 (MIT).

| Piece | Uses | New? |
|---|---|---|
| Window | `BWindow`, `B_BORDERED_WINDOW_LOOK`, `B_FLOATING_ALL_WINDOW_FEEL`, `B_AVOID_FOCUS`, `B_NOT_*` flags | no |
| Theme | the same look helper as the notifications (`distro/notifications/NotificationStyle.cpp`): corners from `theme_corner_radius()` (round with R5 Modern, square with R5), colours from `ui_color()`, Classic (Haiku) as Haiku with no glass and no transition | no |
| Glass | `set_view_glass()` / `set_window_corner_radius()` as the notifications do; plain theme panel without a GPU or with glass off | no |
| Fade | window effects animation setting (`window_effects()` & `B_WINDOW_ANIMATIONS`); without it, show and hide at once | no |
| Level bar | the notifications' track and fill (R5), `BControlLook::DrawStatusBar()` (Classic) | no |
| Percent | `BStringView`, `BStringFormat`/`BNumberFormat` for the percent | no |
| Icons | the approved level icons above, HVIF in `osd_server.rdef`, via `r5_vector_icon_bitmap()` | new (owner) |
| Brightness and microphone icons | Haiku has none | new icons, through `docs/ICONS.md` (owner) |
| Position | `BScreen::Frame()`, Deskbar place from `BDeskbar::Location()` | no |
| Who shows it | air/OS's `osd_server` (MIT; `headers/private/osd/OnScreenDisplay.h`, `src/servers/osd/`), started by the launch daemon at the first `kMsgShowLevel`; `screenmode -b` and `setvolume` send it, as in air/OS | port (owner, 14 Dec 2026), restyled to the approved level |
| Brightness value | `BScreen::GetBrightness()` / `SetBrightness()` | no |
| Volume value | `BMediaRoster` mixer parameter (as `setvolume`) | no |

## Decisions of 14 Dec 2026 (owner)

- The level is air/OS's `osd_server`, with its `screenmode -b` and `setvolume` messages, restyled to
  the approved level and given two more kinds: microphone and keyboard light.
- Difference 8 (the ThinkPad's input-ready line on INT34BB) moves to the group 7 pull request: the
  same i2c_hid files, and air/OS's `GpioInterrupt.cpp` has to be merged into R5's
  `InputReadyLine` in one change.
- Keyboard light. On both laptops the firmware changes the light itself; the OS only shows the
  level. Linux (`thinkpad_acpi`): HKEY event 0x1012, level from `MLCG` bits 0-1 (0 to 2),
  supported when `MLCG` bit 9 is set. Linux (`hp-wmi`): WMI events 0x30021aa, 0x33221aa and
  0x36421aa (off, level 1, level 2), which Linux ignores; whether the AMD convertible sends them
  is not checked. Both drivers send the level to `osd_server`; nothing sets the light.

## As built (14 Dec 2026)

The owner approved the places in `generated/G6-PLEKKEN.md` (local) on 14 Dec 2026.

| Piece | Place |
|---|---|
| Key queue of a keyboard device, keyboard light device | `distro/kernel/headers/private/drivers/r5_hotkeys.h` (`R5HotkeyQueue`, `R5KeyboardLight`), `r5_keyboard_light.h` (`/dev/power/keyboard_light/<driver>/<n>`: a read gives `{level, maximum}` and waits for the next change; `/dev/power/microphone_light/<driver>/<n>`: write an `int32` 0 or 1) |
| Brightness keys | `drivers/display/acpi_video` (air/OS), Consumer Display Brightness Increment/Decrement |
| ThinkPad keys | `drivers/power/acpi_thinkpad`: Phone Mute (Telephony page), the keyboard light level, the microphone key's light (`MMTS`) |
| HP keys | `drivers/wmi/WMIHP.cpp`, in Haiku's WMI driver next to `WMIAsus.cpp`: Phone Mute, the keyboard light level (0 to 2) |
| Level on the screen | `osd_server` (`src/servers/osd`, `headers/private/osd/OnScreenDisplay.h`), a system service (uid 0) started with the system; its window is handed to the desktop on screen like the mount_server's (`r5_is_shared_ui_service()` in app_server). It watches the keyboard light devices and switches the microphone lights |
| Commands | `screenmode -b +/-f` steps to multiples of f and shows the level; `setvolume` shows the level after `-m`, `-u`, `-t`, `-i`, `-d`; `setvolume -M` toggles every mute switch in the "Input" group of the audio input's parameter web and shows the microphone state |
| Shortcuts | `R5DefaultShortcuts.h` (in `shortcut_catcher`): mute, volume up and down, brightness up and down (steps of 1/16), microphone. The input agent runs it while `shortcuts_settings` is missing; the Keyboard shortcuts page of Settings (#5658) shows it then and writes it with the first change, and its Defaults puts it back; `scripts/generate-default-shortcuts.py` writes the image's file from it |
| Icons | `scripts/generate-level-icons.py` writes them into `osd_server.rdef`; `docs/ICONS.md`, "On-screen level icons" |

Limits: `setvolume -M` finds the group by its English name "Input" (Haiku's HD Audio driver); a driver that names it otherwise has no microphone key. The HP driver publishes its keyboard light device on every HP with the WMI BIOS interface, also on a model without a keyboard light; the level then never shows. Only the ThinkPad has a microphone light. Anyone who can send a message to `osd_server` can show a level or switch the microphone light; it cannot change the volume, brightness or the mute.

Later the same day the owner chose one icon per kind: the volume is Haiku's Speaker alone (no arcs; the bar shows how loud) and the same speaker with the cross when muted; the brightness is one sun and the dark sun at 0. The microphone and keyboard light icons stay as approved. Every crossed-out icon has the same cross: Haiku's from Speaker Box Muted, at the same size and place (owner, 14 Dec 2026). The microphone level has no bar, so its panel is as wide as the icon and the text (owner's choice D of the mockup `generated/LEVEL-MIC-OPTIONS.html`).
