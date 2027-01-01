<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# Touch screens and convertibles (design, 23 Dec 2026)

What has to change so that R5 can be used with a finger or a pen: from the touch controller to the application, turning the screen, a folded computer, an on-screen keyboard, sizes, and a Settings page.

This is the design. What is built says so, with its date. Each step at the end gets a brief of its own.

"The reference convertible" is the AMD64 test computer with a touch screen that folds all the way round. "Not yet investigated" means exactly that: nobody has looked, or what was found does not answer it.

Mockups, in `docs/design/touch-mockup/` (light and dark; open them from the repository, they use the pictures of `settings-mockup/`):

- `settings.html`: the Touch screen page.
- `keyboard.html`: the on-screen keyboard, in Haiku's keyboard drawing, on the desktop and on Sign in.
- `sizes.html`: window, menu, Tracker and Deskbar for a mouse and for a finger, and text selection.
- `rotation.html`: the turned desktop, and Rotation on the Display page.

## In short

1. **One finger works as a mouse, and no more than that.** Since the reset fix of 16 Dec 2026 a tap is a click on the reference convertible. At that time a finger could not scroll or open a menu. Since 25 Dec 2026 it can (steps 1 to 4 below are built).
2. **Old programs keep working with the mouse messages they know.** A tap is a click, a moving finger scrolls, press and hold is the secondary click. Programs that want more can ask for it.
3. **Turning the picture is done in app_server,** so it works with every graphics card and without one.
4. **Knowing that the computer is folded is the least certain part.** It needs a Linux capture before any code.
5. **There is one on-screen keyboard,** used by the desktop, Sign in, the lock screen, the installer and recovery.

## The owner's choices

Approved by the owner on 23 Dec 2026, in these questions:

| | Question | Choice |
|---|---|---|
| T1 | What a moving finger does in a list or page | It scrolls. Press and hold gives the secondary click; press and hold, then move, drags |
| T2 | When controls get larger | When the computer is folded. Settings also has Always and Never. The larger area for a finger is always there |
| T3 | How the picture turns when folded | By itself, with a lock in the Deskbar. Never by itself as a laptop |
| T4 | Place of the on-screen keyboard | Along the bottom, full width; the window moves up when needed |
| T5 | More files in Tracker | Checkmarks, only in touch use |
| T6 | What follows after one finger works | Pinch and the Touch screen page; then the keyboard, turning and folding |
| T7 | AMD Sensor Fusion Hub driver | Clean room, as the last step |
| T8 | The Touch screen page | As in the mockup |
| T9 | Look of the keyboard | "The keyboard must look like a Haiku/BeOS keyboard, not like every keyboard of today" (translated). So: the drawing of Haiku's Keymap program |
| T10 | Edge of the keyboard on the desktop | A yellow tab, with a box that puts it away |

The owner also said that a tap works as a click on the reference convertible since the fix of 16 Dec, and that it has no pen to test with.

## What exists today

### Issues

| Issue | State on 23 Dec 2026 | What it says |
|---|---|---|
| [#4775](https://github.com/r5-operating-system/r5os/issues/4775) | closed on 23 Dec | A finger on the touch screen does nothing (seen on 1 Dec). A tap works since #5594 |
| [#5671](https://github.com/r5-operating-system/r5os/issues/5671) | open; closed on 25 Dec, built (#6016) | A Touch screen page in Settings; touch screens are listed on the Mouse page |
| [#5342](https://github.com/r5-operating-system/r5os/issues/5342) | open | Pinch to zoom in Aomi; R5 delivers no pinch yet |
| [#4686](https://github.com/r5-operating-system/r5os/issues/4686) | open | Aomi dark mode and scaling; its pinch part moved to #5342 |
| [#5673](https://github.com/r5-operating-system/r5os/issues/5673) | open | Settings per touchpad |
| [#2576](https://github.com/r5-operating-system/r5os/issues/2576) | open | A kernel crash on a tablet computer with a touch screen (imported Haiku #16962) |
| [#5226](https://github.com/r5-operating-system/r5os/issues/5226) | closed | Which interrupt line I2C devices use; R5 kept its own way |
| [#4549](https://github.com/r5-operating-system/r5os/issues/4549) | open | Real GPIO interrupts. Until then the first touch can be up to 16 ms late |

R5 had no issue for the on-screen keyboard, the folded state or sensors. The new ones are listed under "Steps".

### In R5 and Haiku

| Part | Where | State |
|---|---|---|
| Touch controller over I2C | `i2c_hid`, changelog of 22 Nov, 1 Dec and 16 Dec 2026 (#4518, #4760, #5594) | Starts. On 15 Dec the reports were garbage; on 16 Dec, with the proper reset, they were valid 61-byte finger reports in all three starts |
| HID reports to a tablet | `haiku/src/add-ons/kernel/drivers/input/hid_shared/TabletProtocolHandler.cpp` | One finger only |
| Tablet in input_server | `haiku/src/add-ons/input_server/devices/tablet/TabletInputDevice.cpp` | Sends mouse messages |
| Position on the screen | `distro/rest/src/servers/input/InputServer.cpp` | Always the main screen, never turned |
| Smooth scrolling | `distro/rest/headers/os/interface/Input.h` | `be:wheel_phase` and its constants exist, from the touchpad |
| Touchpad or touch screen | `distro/settings/PointingDevices.h`, `TouchpadModule.cpp` | A touch screen counts as a tablet, never as a touchpad |
| Focus in a text field | `distro/desktop/src/kits/interface/Window.cpp` | input_server is told that a view that takes text has the focus |
| Unfinished on-screen keyboard | `haiku/src/add-ons/input_server/devices/virtualkeyboard/` | Not in the image; its own TODO lists stuck modifier keys |
| Keyboard drawing | `KeyboardLayoutView`, `KeyboardLayout`, `Keymap` of Haiku's Keymap program | Already built into the Keyboard page of Settings |
| Kind of computer | `distro/power/lib/R5Chassis.h` | `r5_get_chassis_type()` knows convertible, tablet and detachable |
| HP firmware calls | `distro/kernel/src/add-ons/kernel/drivers/wmi/WMIHP.cpp` | R5's own driver; does not ask for the folded state |
| Turning the picture | `distro/display/amd/dm/r5_amd_display.c` | Fixed at 0 degrees; app_server cannot turn either |
| Row for it on the Display page | `docs/design/SCALING.md` | The place of Rotation is reserved, under Scale |

### In other Haiku-based systems

Both are MIT for the files named here. Every file is checked again when it is taken over, and a commit that takes one gets the `Ported-from:` trailers.

| Source | What | State there |
|---|---|---|
| [RenkuOS/Source](https://github.com/RenkuOS/Source) 439, 440, 442 | app_server turns the screen, input_server turns touch with it, and a setting in Screen | merged |
| RenkuOS 545 | A press reports its own position, not the one before | merged |
| RenkuOS 546 | A finger press counts as one click | open |
| RenkuOS 1035, 1037 | Ignore touch on a built-in panel that is off | merged |
| RenkuOS 1259, 1260 | An accelerometer driver (Kionix) and a program that turns the screen | merged |
| [air/OS](https://github.com/airos-works/haiku) `TabletProtocolHandler.cpp`, `TabletInputDevice.cpp` | All fingers with an identity, palms, and bounds checks | in its tree |
| air/OS `accelerometer.h`, `TabletServer`, `tabletmode` | One interface for hinge, accelerometer and tablet switch; a command to pretend that the computer is folded | in its tree |
| air/OS `MobileTouchFilter`, `mobile_keyboard` | A touch filter and an on-screen keyboard for its phone shell | in its tree. Parts come from Renku Mobile (MIT); word lists and emoji have other licenses (CC BY 3.0, Apache-2.0, Unicode) |
| Haiku Trac 9545 | A proposal for multi-touch messages | open, never built |

air/OS's hinge driver is for another kind of hardware and was left out of R5 on 14 Dec 2026 (`docs/design/AIROS-FEATURES.md`).

### What is not known about the reference convertible

- What its second tablet is for. The recording of 25 Dec 2026 shows that it is a pen, with a report of its own; there is no pen here to test with.
- How it reports that it is folded, and whether the firmware itself turns off the keyboard.
- Which sensors are behind the AMD Sensor Fusion Hub. The device is present (PCI `1022:15e4`), and R5 has no driver.

## 1. From finger to application

### 1.1 Make one finger work

**Exists.** The reports arrive, and a tap works as a click. **Missing.** These faults were found by reading the code. How often each one shows on the reference convertible is not yet investigated:

| Fault | Effect |
|---|---|
| A finger press gets click count 0, because the count is only kept for buttons | A program that looks at the count ignores the tap |
| The press is sent before the move | The press lands where the pointer was before |
| app_server updates its last position only on a move | `screen_where` of the press is the old place, also when the order is right |
| When the finger leaves the glass and the controller also says "out of range", the release is not sent | The button can stay down. Depends on the descriptor |
| `fSwitches[5]` is written past its end by a report with more than five tip switches | Memory damage in the kernel. Whether this explains #2576 is not yet investigated |

**Options.** (a) Repair these one by one in Haiku's file. (b) Take air/OS's version of both files, which already handles all fingers and the bounds, and add the fix for `screen_where` from RenkuOS.

**Recommendation: b.** It is one change, it brings the fingers that 1.3 needs, and it avoids repairing code that is then replaced. Each fault above is checked in the result.

**Built (step 1, 25 Dec 2026).** From the recording: the touch screen sends up to five fingers in one report of 61 bytes and says that it follows ten, so six or more come in two reports. A finger has a tip switch, a number, a width, a height and a place; there is no confidence bit and no "in range". The glass gives its size in millimetres. The faults, in the result:

| Fault | Now |
|---|---|
| Click count 0 | The tip counts as a click; the filter of 1.2 counts taps |
| The press before the move | The move goes first, in the tablet add-on and in the one for virtio |
| `screen_where` of the press | app_server takes the place from the press and the release too (RenkuOS) |
| No release when out of range | A pen that is down and goes out of range is released. A finger screen without that bit was never affected |
| `fSwitches[5]` | Bounded. The first seven writes past it hit fields that are set right after it or are not used (pressure, range, tilt). With the five fingers of the reference convertible nothing was written past it. So it probably does not explain #2576 |

One fault was not in the table and was found while reading: a report that came in while no one was waiting for it was lost. A finger and a pen share one input, so the last report, "lifted", could be the one, and the button stayed down. The driver keeps up to 32 reports for a touch screen or pen now, and 16 for the I2C touchpad, which had the same fault. The keyboard and mouse handlers wait in the same way and were left as they are.

### 1.2 Programs that only know a mouse

**Missing.** Today a touch is a mouse with a button that is held: moving a finger over a list selects or drags, and does not scroll.

**Options.**

- (a) Keep that. Nothing to build, but no program scrolls with a finger.
- (b) An input_server filter, for touch screens only, that turns fingers into the messages programs know. No program has to change.
- (c) Teach the Interface Kit's lists and text views about fingers. The best result, but old static or own-drawn views get nothing.

**Recommendation: b, and later c for text selection only.** The filter does this:

| Finger | Message |
|---|---|
| Tap | Move, press, release, with click count 1; a second tap makes 2 |
| Move over content | `B_MOUSE_WHEEL_CHANGED` with `be:wheel_phase`, and it glides on |
| Press and hold | Secondary click |
| Press and hold, then move | Drag |
| Move on a window tab, scroll bar, slider or window edge | Drag at once |
| Two fingers | Pinch or two-finger scroll, see 1.3 |

A press is held back until it is clear what the finger does. air/OS uses 500 ms for press and hold and 20 pixels of play. R5 takes a distance in millimetres when the descriptor gives the size, so a dense screen is not twitchier.

The filter cannot know on its own what is under the finger. app_server can: it knows tabs and edges, and a view can say "a drag starts here at once". So a drawing program needs a way out of the filter; that is the view flag in 1.3. For an old drawing program, press and hold, then move, still draws.

A tap must stay a real event of a device (`be:r5_event`), or windows of the system refuse it. The filter runs inside input_server, so this holds if it changes the original message instead of making a new one. This is checked in the step that builds it.

**Built (step 2, 25 Dec 2026).** `distro/rest/src/add-ons/input_server/filters/touch`. `TouchGestures.cpp` decides, without messages or threads, and is tested on the host; `TouchFilter.cpp` turns that into messages. The owner's choices of 25 Dec 2026: the menu of press and hold opens **when the finger is lifted** (the circle grows once it was held long enough), and the mouse arrow **disappears** at the first touch and comes back with the mouse or the touchpad.

| What | Value |
|---|---|
| Play before a finger scrolls | 3 mm, or 20 units when the glass does not say how large it is |
| Press and hold | 500 ms, or 250 to 800 on the Touch screen page |
| Second tap | Within the double-click time; it counts at the place of the first tap when it is within twice the play |
| Glide | From 250 units a second, slower by a factor e every 0.35 s, at most 6000. A new touch stops it and clicks nothing |

The filter runs in input_server and so its messages are marked as real there, like those of the device. What another program puts in is not.

What is under the finger: the filter sends app_server the place of a new touch, and app_server answers over the administrator port (`r5_admin_send()`; input_server takes the answer only from uid 0). It says "drags" for a tab, an edge or a corner of a window and for a view with the flag **`B_TOUCH_DRAGS`** (bit 17, in `View.h`). Haiku's scroll bars, sliders, color controls and split views have it, and in R5 the arrangement of screens in Display, the color picker, Sound Recorder's tracks, GLTeapot, Double Pebbles, Patience and WavePebble 3D. Without an answer in 100 ms the finger scrolls.

A page follows the finger exactly when it uses `BScrollBar` or reads `be:wheel_pixel_delta_y`. A program that knows only whole wheel steps scrolls in steps.

### 1.3 Several fingers and pinch

**Missing.** Everything after the driver. No message for a second finger exists in Haiku.

**Options.** (a) Only a finished pinch message. (b) Only raw fingers, and each program works out the gesture. (c) Both.

**Recommendation: c, pinch first.** New messages, sent only to a view that asks for them, so nothing changes for existing programs:

- A pinch message: the point between the fingers, the scale since the start, and the same begin, change and end phases as scrolling. The touchpad can send the same message, so #5342 is solved for both.
- A touch message: all fingers, each with an identity, a phase, a position and, where present, the pressure.
- A view asks for them in the way `SetEventMask()` works. A view that receives raw touches is not filtered.

Names and numbers are chosen in the step itself. They are additions to `InterfaceDefs.h` and `Input.h`; the size of `BView` and its virtual functions do not change. The flags of a view have bits left; 17 is `B_TOUCH_DRAGS` (1.2).

**Built (step 3, 25 Dec 2026).** A view asks with `SetEventMask(B_PINCH_EVENTS)` or `SetEventMask(B_TOUCH_EVENTS)` (`View.h`). `Input.h` has the messages: `B_PINCH_CHANGED` and `B_TOUCH_CHANGED`. Unlike the other events of a mask, these only come for fingers in the view, or in a child that does not ask itself. R5Book, "B_PINCH_CHANGED" and "B_TOUCH_CHANGED", is the description for programs.

| Two fingers | What happens |
|---|---|
| Both the same way | It scrolls, in every view |
| Apart or together | A pinch in a view that asks; elsewhere they scroll with the point between them |
| Resting or tapping | Nothing is clicked, no menu opens |
| One is lifted | It ends. The other does nothing until all are up |
| A second one while the first drags | It is ignored |

Which of the two it is, is decided once: when they moved more than the play of 1.2, by whether the distance between them changed more than their middle moved. A pinch begins at scale 1 at that moment. The driver gives all fingers at once now (`MS_READ_CONTACTS`, `keyboard_mouse_driver.h`), up to ten, each with the number it keeps. There is no pressure in the message: the reference convertible does not report it.

The touchpad sends the same pinch to the view under the pointer. I2C touchpads and Elan touchpads say how far apart the fingers are; PS/2 touchpads do not, and do not pinch.

Aomi asks for a pinch when its engine has `r5_servo_pinch()` (r5servo 0.9.0-6). The page is enlarged around the point between the fingers, without a new layout.

### 1.4 Palms

**Missing.** The confidence bit of the report is not read. **Options.** (a) Trust the controller. (b) Also ignore large contacts. (c) Ignore fingers while a pen is near.

**Recommendation: a and c.** (b) only if the test shows it is needed: thresholds guessed without a measurement are wrong on the next computer.

**Built (step 3, 25 Dec 2026).** Both. A contact that the controller calls a palm does nothing, and a finger that becomes one is canceled: nothing is clicked. While a pen is near the glass or on it, fingers do nothing, and one that was down when the pen came is canceled. **The reference convertible has no confidence bit** (1.1), so there only the controller itself can leave a palm out, and the pen. Whether (b) is needed there is not yet investigated.

### 1.5 Pen

**Exists.** The tablet code passes on pressure, tilt and the eraser, and Haiku programs can read `be:tablet_pressure`. **Missing.** Pen and finger are not told apart, and the button on a pen has no setting (it has one since step 4).

**Recommendation.** The pen stays a precise pointer, as now: it draws, selects and drags at once, without the filter. The pen button gives a secondary click by default. Hover moves the pointer. Handwriting is not part of this design.

**Built (step 3, 25 Dec 2026).** The pen is told apart from a finger by its own report and skips the filter. With the button on the pen held, the tip gives a secondary click. The button alone, without the tip, clicks too, as before. Not tried with a real pen.

## 2. The right screen

**Exists.** With HDMI as the main screen, a touch on the panel lands on HDMI (`docs/DISPLAY-CORE.md`). RenkuOS ignores touch on a panel that is off.

**Options.** (a) Always the main screen. (b) Always the built-in panel. (c) A built-in touch screen (I2C) belongs to the built-in panel; a USB touch screen gets a choice of screen.

**Recommendation: c.** The choice is kept per device and per monitor, with the key that Display already uses for a monitor. A USB touch screen starts on the screen whose size in millimetres matches the report descriptor, and otherwise on the main screen. When the panel is off, its touches are ignored.

**Built (25 Dec 2026)**, and since step 4 with the choice of a screen for a touch screen that is not built in (the Touch screen page). `r5_find_touch_screen()` in `distro/rest/src/servers/input/R5TouchScreenPlace.h` is the rule. A driver that cannot say which screen is built in (VESA, QEMU) gets the screen it does not know, or else the main one. A pen of a display goes with its touch screen.

input_server maps the position once: device, then the turn of that screen, then the rectangle of that screen. The result is in the units programs use, so the Scaling design (`docs/design/SCALING.md`) needs one more factor in the same place and no second mapping.

## 3. Turning the screen

### 3.1 The picture

**Options.**

- (a) app_server and the compositor draw turned, as RenkuOS does. Works on every graphics card, with Lavapipe, and in Safe mode.
- (b) Display Core turns the picture in hardware. Less work per frame, but AMD only, and it depends on the plane, the format and the memory layout. Not yet investigated per GPU.
- (c) Both: a first, and b later where it can be shown to work.

**Recommendation: a, with b as a possible speed-up later.** RenkuOS's code is for a software copy. R5 also has the compositor, where the turn is one matrix at the last step. So the two paths are:

| Path | How |
|---|---|
| GPU or Lavapipe compositor | The last pass draws turned; blur, shadow and glass come before it and do not change |
| CPU drawing and Safe mode | A turned copy to the front buffer, from RenkuOS |

The pointer is drawn in software while the screen is turned, until Display Core's pointer is shown to turn as well. Video overlays are off while turned. `BWindowScreen` games keep the unturned mode; this limit is written in R5Book.

### 3.2 What programs see

`BScreen::Frame()` gets the turned size, and windows get the messages they already get when the resolution changes. The API is a pair of calls next to the Display calls. Windows that fall off the screen are moved back in, and return to their old place when the screen turns back.

### 3.3 When it turns

By hand works on every computer: Rotation on the Display page (0, 90, 180, 270 degrees, per monitor), and a shortcut. Turning by itself needs the sensor of part 4.

**Options.** (a) It turns by itself. (b) A button appears and the picture turns after a tap. (c) Only by hand.

**Recommendation: a while folded, with a lock in the Deskbar.** Never by itself while it stands as a laptop, unless the person sets that on the Touch screen page. The picture turns after the new position has held for about half a second. Only the built-in panel turns by itself. (Chosen: T3.)

Sign in and the lock screen follow the same rotation. The boot picture does not turn.

## 4. Convertible

### 4.1 Knowing that it is folded

**Missing.** Everything. Three ways, none tested in R5:

| Way | For | Against |
|---|---|---|
| HP firmware (WMI), the call Linux uses for the device mode | Small; R5 has an MIT driver for the same interface | HP only. A Linux bug report says that it never fires on an older computer of the same family |
| AMD Sensor Fusion Hub | Gives the folded state and, more importantly, the accelerometer, so turning by itself needs it anyway | Linux's driver is GPL, and no public AMD document was found |
| Reading from the lid or the accelerometer | No extra driver | The lid says open or closed, not folded; one accelerometer cannot tell a folded computer from a tilted one |

**Recommendation.** First a Linux capture on the reference convertible that says which way works there. Then the firmware call if it works, for the folded state. The Sensor Fusion Hub second, for turning by itself.

The interface to the rest of R5 is one, whatever the source: laptop, tent, stand, tablet, or unknown. air/OS's `accelerometer.h` has this shape and is MIT. A computer that does not say anything is "unknown" and behaves as a laptop.

### 4.2 The Sensor Fusion Hub and its license

Linux's `amd-sfh` is GPL-2.0-or-later and new R5 code is MIT, so nothing is copied from it.

| Option | |
|---|---|
| (a) Clean room, as for the I2C touchpad and the speaker amplifier (`docs/LICENSING.md`) | One session reads the Linux source and the capture and writes only facts: registers, commands, sizes and order. Another session, which never sees the source, writes the MIT driver |
| (b) A separate GPL driver | Faster, but a kernel add-on under the GPL needs its own review, and other Haiku-based systems cannot take it as MIT |
| (c) Not at all | Turning stays by hand on AMD convertibles |

**Recommendation: a.** The author of this document has not read the Linux source.

### 4.3 What the rest does when folded

- Keyboard and touchpad off, so that the hand behind the screen types nothing. The power button and volume keys stay on. An external keyboard or mouse stays on.
- The on-screen keyboard is offered (part 5), sizes for touch are used (part 6), turning by itself is allowed (part 3).
- Unfolding undoes all of it at once. If the state is unknown, or the program that watches it stops, the keyboard is on. A computer must never be left without a way to type.

input_server ignores the built-in keyboard and touchpad; this needs to know which keyboard is the built-in one. The state is kept by a service in the family of the Power Kit, and announced to programs with a message.

**Options for who keeps the state.** (a) A new server. (b) `power_daemon`, which already watches the lid. **Recommendation: b,** because it has the lid, the chassis type and the settings already.

### 4.4 What is built: the accelerometer

Since 25 Dec 2026 R5 has a driver for the accelerometer behind the AMD Sensor Fusion Hub, PCI `1022:15e4` (`amd_sfh`, option a of 4.2). It has not run on a real computer yet. The facts it is written from are in `docs/specs/AMD-SFH-SPEC.md`.

- **For programs:** `/dev/sensor/accelerometer/<n>` with air/OS's `accelerometer.h`. `r5_accelerometer.h` adds the raw numbers of the sensor and `r5_accelerometer_down()`, which says which edge of the screen is down.
- **Who may open it:** the person whose desktop is shown, and root (`kR5DeviceModes` in devfs, a seat device like a joystick). When another person's desktop comes to the front, the device goes to that person; a program that has it open keeps it.
- **`r5accel`** in the Terminal shows what is measured, `r5accel --watch` twice a second.
- **It runs only while a program has it open.** The first open starts it, the last close stops it. A sleep stops it too, and the next read after the wake starts it again.
- **What waits:** an open at most 1 second for the hub, normally 2 ms; the first read at most until 1 second after the start, normally 200 ms. Both end when the program gets a signal. The last close, a sleep and a shutdown wait at most 250 ms, normally 1 ms. After a start that failed, the next one is tried after 10 seconds; until then an open returns the same error at once.
- **The memory the hub writes to** is one page, always the same one. It is not freed while the hub may still write to it. After every stop the hub loses its access to memory (PCI bus mastering).
- **What counts as an answer:** the number of the accelerometer, no error, and the state that was asked for. The register keeps the last answer, so R5 looks at it before each command. After one stop without an answer, later ones are not believed either, because they can be the late answer to that one. The page is then kept until the next start of the computer. A register that reads all ones is a device that is gone; that ends the wait with an error.
- **1 g is taken as 9,807.** That is a choice, not proven. The facts leave 9,807 and 10,000. At rest the values were 9 after a division by 1000, never 10, which fits 9,807 better. `r5accel` prints the raw numbers and their length, so one start of the computer settles it. The difference is 2 %, too little to matter for turning.
- **Not used:** the gyroscope and the operating-mode sensor, which do not answer for ten seconds. Chromebooks and the HP ProBook x360 435 G7 are not supported; the last one needs interrupts. The older protocol (V1) is off: it has never been tested, and it never says that it stopped, so there the page is kept for good. `v1 true` in `/boot/system/settings/kernel/drivers/amd_sfh` turns it on; the syslog says so. The two HP ENVY x360 models for which the driver corrects the list of sensors (13-ag0xxx and 15-cp0xxx) need that setting too when their hub speaks V1.

**What turning by itself (#5815, #5818) needs from it.** A program that keeps the device open while turning is allowed, reads it about five times a second, and asks `r5_accelerometer_down()`. It turns after about half a second of the same edge, and keeps the last one for "unknown" and for a flat screen. It closes the device when turning is locked or not allowed, so that the hub stops.

**What one accelerometer can and cannot say about folding (#5816).** It is behind the screen, and says how the screen is held.

- Top edge down fits a tent. It is also a laptop that somebody holds upside down.
- Left or right edge down is nearly always somebody who holds it as a tablet.
- A laptop and a stand look the same, and so do a tablet on a table and a laptop that is opened flat (180 degrees).

So it can never be the reason to turn the keyboard off. The folded state needs another source.

## 5. On-screen keyboard

### 5.1 One keyboard

**Options.** (a) Finish Haiku's `virtualkeyboard`. (b) Take the phone keyboard of air/OS. (c) Haiku's `KeyboardLayoutView`, the keyboard drawing that the Keyboard page of Settings already shows, in an R5 library.

**Recommendation: c.** (Chosen: T9.) It looks like Haiku because it is Haiku's own drawing, and the keymap of the person decides the letters, so every layout R5 knows works. (a) starts at boot, is one window for everything and has stuck keys. (b) is made for a phone screen and brings word lists with other licenses. Its way of typing (a small input_server device that accepts keys from one program) is a good example, and is MIT.

The view is shared by:

| Place | How it is shown |
|---|---|
| Desktop | A program of the session shows it in a window that never takes the focus |
| Sign in, lock screen, administrator prompt | In the window itself, as part of the program that asks |
| Installer and recovery | Same as Sign in; the minimum image has it too |

### 5.2 Safety

A program that can type into any window could also answer the administrator prompt. So the input_server device takes keys only from the session's own keyboard program, checked by the sender the kernel names, as with the Admin Kit (`docs/LIBR5.md`). On Sign in, the lock screen and the administrator prompt the desktop's keyboard is not accepted at all: those windows have their own, which writes straight into their own field. Keys never go to a log. A password field shows no enlarged letter above the finger.

### 5.3 When and where

It appears after a **touch** in a text field when no keyboard is in use: folded, or no keyboard connected. Not after a mouse click. A keyboard button in the Deskbar opens it at any time. It goes away when the focus leaves the field or a real key is pressed.

Haiku tells input_server which view has the focus only for views that support input methods (`B_INPUT_METHOD_AWARE`). Text fields do. For Terminal, games and programs that draw their own text, the Deskbar button is the way. Whether WebPositive and Aomi do is not yet investigated.

**Place** (chosen: T4, a): (a) along the bottom, and the window moves up when the text field would be covered; (b) a floating panel that you drag. **Recommendation: a.** The keys are larger, and what you type stays visible. On Sign in it is always along the bottom.

**Look** (chosen: T9 and T10). A whole keyboard, as in Keymap, and not the few round keys of a phone:

- The drawing is `Generic laptop` (`distro/rest/data/system/data/KeyboardLayouts/`): Escape, F1 to F12, the number row, gray special keys with their names in small capitals, the L-shaped Enter key and the arrows. There is no second page for numbers and signs, because they all have a key.
- The keys are drawn by `be_control_look`, in the colours of the theme, as on the Keyboard page. A key that is pressed looks pressed; no balloon appears above it.
- On the desktop the panel has a yellow tab with the name Keyboard. Its box puts the keyboard away. On Sign in, the lock screen, the installer and recovery there is no tab, only the word Hide.
- The drawing fills the width. A key is at most about a third wider than high, and the panel at most half the height of the screen; on a wide screen the keys are then centred.

**Keys.** Shift, Ctrl, Option and Cmd stay down after a tap, for one key; a second tap holds them until the next tap. So every shortcut can be typed with one finger. Dead keys work as on a real keyboard, and are coloured as in Keymap. Holding a key repeats it. Dragging a key onto another, which swaps them on the Keyboard page, is off here. Suggestions, swiping, voice and emoji are not part of this design.

## 6. Sizes and places to touch

Microsoft's guidelines for touch ask for about 7.5 mm, or 40 by 40 units at 100 %, for things you tap, and newer pages for 44. On a 15.6 inch Full HD screen at 100 %, a menu row of 22 pixels is 4 mm high. A larger Scale helps everything at once; that is the Scaling design, and is not repeated here.

**Options.** (a) Make everything larger for everybody. (b) Change nothing visible, and only make the area that reacts larger. (c) b always, plus larger controls in **touch use**.

**Recommendation: c.** Touch use is on when the computer is folded; the Touch screen page can also set it to always or never. (Chosen: T2.)

| Part | Always, for a finger only | In touch use |
|---|---|---|
| Window tab | Buttons react to a finger in a larger area around them | Tab 38 high, buttons 20 |
| Window edge and corner | A finger grabs up to 4 mm around it | Same |
| Scroll bar | Moving a finger over the content scrolls | 22 wide |
| Menus | They stay open after a tap; submenus open with a tap | Rows 38 high |
| Buttons, checkboxes, menu fields | The words next to a checkbox react too | At least 32 high, with more room between them |
| Tracker | Tap selects, double tap opens, press and hold gives the menu | List rows 40 high, and a checkmark on each item to select more than one |
| Deskbar | Same | Rows 42 high, with a keyboard button and a rotation lock |
| Text | A tap places the cursor; press and hold selects a word | Same, plus two handles and a bar with Cut, Copy, Paste and Select all |

The larger area works only for a finger: the message says that it came from a touch. A mouse behaves exactly as before.

In touch use, the sizes come from the same place as the font size today: `be_control_look` and the decorator. A program that uses the layout kit grows with it. A program with fixed positions keeps its old size, because growing would cut off its controls; there the larger area for a finger is all it gets. `docs/design/TRACKER-2027.md` still has an open question about a preview button for touch; the press-and-hold menu can hold it.

### Glass, and without a GPU

The keyboard panel and the turn button use the same frosted glass as the Deskbar (`docs/LOOK.md`). Without a GPU, and in Safe mode, they get the plain panel colour of the theme with a line around them. Keys, menus and lists are never see-through. Both are in the mockups. Showing the keyboard slides in with a GPU, and appears at once without one.

## 7. The Touch screen page

**Exists.** Issue #5671. The Mouse and Touchpad pages, and the way they tell devices apart.

**Recommendation.** A page **Touch screen** under Devices, between Printers and Touchpad by name, in an add-on of its own. The card and subtitle: "Fingers, pen and on-screen keyboard". It is listed only when a touch screen or pen is present. A touch screen is then no longer on the Mouse page. It is not locked, because the settings belong to the person.

| Box | Contents |
|---|---|
| Fingers | Use the touch screen; the screen it belongs to; time for press and hold; a circle where you touch |
| Pen | Ignore fingers while the pen is near; the button on the pen. Only with a pen |
| Try it | A field that shows taps, scrolling and pinching |
| Folded or without a keyboard | Larger controls (When folded, Always, Never); turn off the keyboard and touchpad when folded |
| Turning the screen | Turn the picture with the computer; also when it is not folded. Only with a sensor |
| On-screen keyboard | When it appears; size; the button in the Deskbar |

A box for hardware that is not there is left out, so a USB touch screen on a desktop computer gets a short page. Rotation by hand is on Display, because it belongs to a monitor and also exists without touch. The settings for Sign in are those of the computer, in the way the other settings before sign-in are kept.

An own icon is needed. The mockup uses the one of Display.

**Built (step 4, 25 Dec 2026):** the boxes Fingers, Pen and Try it. The other three come with the steps that make them work. The owner's choices of 25 Dec 2026:

- Fingers and Pen on the left, Try it on the right over the full height, until the later boxes are there.
- The icon is the flat screen with a hand on the glass, without the wrench.
- Try it names what was done: Tap, Double tap, Press and hold, Drag, Scroll, Pinch.
- The subtitle is the full line at once.
- Turning the touch screen off without a mouse or a touchpad asks first, and turns it on again after 12 seconds without an answer.

The values are in `distro/rest/headers/private/input/touchscreen_settings.h`, one file per person (`Touchscreen_settings`). The page writes it and sends the values to input_server, which reads the file when another person comes on screen. Sign in uses the defaults. `docs/SETTINGS.md` describes the page.

## Steps

Each step is useful by itself. "QEMU" is `usb-tablet` for one finger, `virtio-multitouch-pci` for more (present in the QEMU 10.2.1 we use), and a command that pretends the computer is folded, as air/OS's `tabletmode` does. Haiku's `virtio_input` knew no touch screen; step 1 added it. The test is `scripts/touch-guest.sh`.

| Step | What | QEMU can test | Needs the reference convertible |
|---|---|---|---|
| 0 | Linux capture (below), and collect the HID descriptor from R5 | nothing | all of it, one session |
| 1 | One finger works: the faults of 1.1, the built-in panel, no touch when the panel is off | click count, position, order, two screens | the real reports, HDMI as main screen |
| 2 | The filter: tap, scroll, glide, press and hold, drag | everything with one finger | whether times and distances feel right |
| 3 | More fingers, pinch, palms, pen; pinch in Aomi (#5342) | fingers and pinch. No pen: `usb-wacom-tablet` is a drawing tablet with a driver of its own | palms. A real pen needs another computer |
| 4 | Touch screen page (#5671), with the boxes that work by then | everything | nothing extra |
| 5 | On-screen keyboard on the desktop, then Sign in, lock screen, administrator prompt, installer and recovery | everything, including that another program cannot type | whether the size feels right |
| 6 | Rotation by hand, with touch turned along | all four directions; with Lavapipe, CPU drawing and Safe mode | the GPU path and the pointer |
| 7 | Folded state: firmware call, `power_daemon`, keyboard and touchpad off | everything after the driver, with the pretend command | the driver, and that unfolding always gives the keyboard back |
| 8 | Sizes: larger areas for a finger, then touch use and text selection | everything | whether it feels right |
| 9 | Sensor Fusion Hub driver in a clean room, and turning by itself | the rules, with pretend values | the driver |

Issues: steps 1 and 2 [#5812](https://github.com/r5-operating-system/r5os/issues/5812), step 3 [#5813](https://github.com/r5-operating-system/r5os/issues/5813), step 4 [#5671](https://github.com/r5-operating-system/r5os/issues/5671), step 5 [#5814](https://github.com/r5-operating-system/r5os/issues/5814), step 6 [#5815](https://github.com/r5-operating-system/r5os/issues/5815), steps 0 and 7 [#5816](https://github.com/r5-operating-system/r5os/issues/5816), step 8 [#5817](https://github.com/r5-operating-system/r5os/issues/5817), step 9 [#5818](https://github.com/r5-operating-system/r5os/issues/5818).

Steps 4, 5, 6 and 8 do not wait for the sensors. To save the owner's time the real machine is needed four times: step 0; steps 1 to 4 together; steps 5 to 8 together; and step 9.

### The one Linux capture (step 0)

All in one session on the reference convertible, by a script, so nothing has to be typed. The script is `scripts/hw-trace/capture-laptop.sh`, steps `fold` and `touch`, in the same start as the recording for sleep; `docs/design/SLEEP-LINUX-CAPTURE.md`, "Folding", says where each of these is saved:

1. The HID report descriptors, and raw reports of one finger, five fingers and a palm.
2. `evtest` of the touch screen, the keyboard, the touchpad and the tablet switch, while folding to tent, stand and tablet, and back.
3. The firmware's device mode (HP WMI) in each position, and its events.
4. Which sensors `amd-sfh` finds, and their values in each position and when turned.
5. An mmiotrace from loading `amd-sfh` through one full fold, for the clean-room facts.
6. The chassis type in the firmware's tables.
7. Whether keys and touchpad still send anything when folded, without help from the system.

Raw captures stay out of the repository, because they can contain serial numbers.

## Open questions

None for the owner. Still to be investigated, by the step that needs it: input methods in WebPositive and Aomi (step 5), turning in Display Core and its pointer (step 6), which keyboard is the built-in one (step 7).

## Sources

- R5: the files and issues above; `docs/DISPLAY-CORE.md`, `docs/LOOK.md`, `docs/SETTINGS.md`, `docs/LICENSING.md`, `docs/design/SCALING.md`, `docs/design/AIROS-FEATURES.md`, `distro/TODO.md`.
- Haiku, RenkuOS and air/OS: the files and pull requests above, read on 23 Dec 2026.
- Microsoft: "Guidelines for touch targets" and "Touch interactions" on learn.microsoft.com, for sizes and press and hold.
- Linux: only public facts about `hp-wmi` (device mode query, kernel bug 211741) and the license headers and file list of `amd-sfh`.
