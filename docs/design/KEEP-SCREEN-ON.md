<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Keep the screen on (issue #5531)

Status: design, waiting for the owner's choice. No code yet.

## The problem

A video player, a slide show or a game wants the screen to stay on while it
runs. On R5 nothing lets a program ask for that. After the idle time in the
person's settings the screen saver starts, and after the power settings' time
the display goes off, even in the middle of a film. Godot's
`screen_set_keep_on()` is a quiet no-op on R5 for now, and SDL's
`SDL_DisableScreenSaver()` would be the same.

Other systems have a call for it: `SetThreadExecutionState` on Windows, power
assertions on macOS, `org.freedesktop.ScreenSaver.Inhibit` on Linux. Haiku has
none (nothing in `haiku/headers/os` or `haiku/src`), and the R5 libraries have
none yet.

## What is there today

Two separate timers decide that the person is away:

| Timer | Where | What it does |
|---|---|---|
| Screen saver | input_server, the screen saver filter (`ScreenSaverFilter.cpp`) | Counts from the last input event. At the person's blank time it asks input_server, which asks the input agent of the person on screen (`IS_R5_START_SCREEN_SAVER`) to start `screen_blanker` as that person. Never on Sign in, the lock screen or the administrator prompt. |
| Display off | power service (`power_daemon`, `PowerPolicy::Tick()`, every 5 s) | Reads `idle_time()` from app_server. After "Turn off the display after" (Power page) it calls `BScreen::SetDPMS(B_DPMS_OFF)`; the next input turns it on. |
| Computer sleep | power service | Not yet: sleep is step 4 of `docs/POWER.md`. The setting is gray. |

The power service already has the Power Kit (`libr5power.so`,
`BPowerRoster`), an admin port where the kernel names the sender's team and
uid (`docs/LIBR5.md`, "Admin requests"), and a watcher list with a per-team
limit. Login tells input_server who is on screen; the lock screen and Sign in
are "nobody on screen".

## What a hold does

A program takes a **hold** and keeps it while the screen must stay on. Two
kinds, like macOS:

- **Keep the display on**: no screen saver, no display off. For video,
  slides, games. This is what Godot and SDL ask for.
- **Keep the computer awake**: the display may go off, the computer does not
  sleep. For a long download or a backup. It does nothing until sleep exists
  (POWER.md step 4), but the call is there from the start so programs do not
  change later.

A hold never stops the person:

- **The lock still works.** Locking by hand (Deskbar, the shortcut) works as
  always, and closing the lid still does what the Power page says. A lock that
  comes with the screen saver waits as long as the screen saver does, as on
  Windows and macOS. Behind the
  lock nobody is on screen, so no hold counts and the display goes off on the
  normal timer.
- **Only the person on screen counts.** A hold of a hidden desktop (fast user
  switching) or of the guest behind the lock is kept but has no effect until
  that person is on screen again.
- **It ends by itself.** When the object is deleted, or the program quits or
  crashes, the hold is gone. The service checks every hold's team on its timer
  (`get_team_info()`, at most 5 s late). Team numbers are not reused soon on
  R5, so a dead team's hold cannot pass to a new program.
- **A limit per program** (8, like the watchers) and in all (64), so one
  program cannot fill the list.
- **The person can see it** (see "How the person sees it" below).
- **Every program may ask.** It is not an administrator request: keeping your
  own screen on does not change the computer. A standard account may hold its
  own screen; it can never hold another person's.

## The API (Be style, `AGENTS.md` "LibR5")

An object the program keeps, in the Power Kit, built on a C call:

```cpp
// <PowerRoster.h>, libr5power.so, added at the end
enum power_hold_flags {
	B_HOLD_DISPLAY_ON		= 0x01,	// no screen saver, no display off
	B_HOLD_SYSTEM_AWAKE		= 0x02	// no sleep (from POWER.md step 4)
};

namespace BPowerKit {

class BPowerHold {
public:
						BPowerHold(uint32 flags, const char* reason);
							// reason: one short line the person sees,
							// "Playing a video"
						~BPowerHold();		// releases the hold

			status_t	InitCheck() const;	// B_OK, B_NO_INIT (no service,
											// Safe mode), B_BUSY (limit)
			uint32		Flags() const;
private:
			int32		fToken;
			uint32		_reserved[4];
};

}	// namespace BPowerKit

// The quiet C call under it, for C code (SDL) and ports
status_t	r5_power_hold(uint32 flags, const char* reason, int32* _token);
status_t	r5_power_release(int32 token);
```

Usage, like a `BAutolock`:

```cpp
fKeepOn = new BPowerKit::BPowerHold(B_HOLD_DISPLAY_ON, "Playing a video");
...
delete fKeepOn;		// or the program quits
```

The library is `libr5power.so`, the Power Kit: it is already in both images,
MIT, and already talks to the power service over its admin port. A new library
for two calls is not worth it.

## Ports

| Port | Hookup |
|---|---|
| Godot (`DisplayServerR5::screen_set_keep_on(bool)`, godot-r5 fork) | `true`: `new BPowerHold(B_HOLD_DISPLAY_ON, "Running <project name>")`; `false`: delete it. `screen_is_kept_on()` returns whether the hold exists and `InitCheck()` was `B_OK`. The editor's own "keep screen on" setting maps to the same call. |
| SDL 2 and 3 (`distro/sdl2`, `distro/sdl3`) | The Haiku video driver gets a `SuspendScreenSaver` hook: `SDL_DisableScreenSaver()` calls `r5_power_hold(B_HOLD_DISPLAY_ON, <app name>)`, `SDL_EnableScreenSaver()` calls `r5_power_release()`. SDL already turns the screen saver off by default while a game runs, so every SDL game is covered. |
| MediaPlayer | Takes a hold while a video plays (not for music, not when paused). |

## Options

### A. One owner: the power service (recommended)

The hold goes to the power service's admin port. The service keeps the list
and the team checks. It skips "Turn off the display" while a hold of the
person on screen exists, and later the sleep timer. It tells input_server
"held" or "free" through input_server's admin port (uid 0 only); the screen
saver filter treats "held" like fresh input.

- Good: one place that knows every hold, the same place as the display and
  sleep timers and the Power page. The Settings Power page can list who keeps
  the screen on. Sleep (step 4) needs no second design.
- Cost: one new message from the power service to input_server.

### B. One owner: input_server

The hold goes to input_server's admin port, which already knows who is on
screen. The screen saver filter checks it. The power service asks
input_server before it turns the display off.

- Good: the screen saver part is the smallest change.
- Bad: input_server is about keys and the mouse, not power. Sleep would have
  to ask input_server too, and the Power page would read the list from a
  service that has nothing else to do with power.

### C. Fake activity

The library "touches" the idle timers every 30 seconds while the program
holds, as if the mouse moved. No list anywhere.

- Good: smallest code, a dead program stops touching by itself.
- Bad: nobody can see who keeps the screen on, so the person cannot find the
  program that does. It cannot tell "display on" from "computer awake". Any
  program could use the same door to hide that the person is away. Not the
  BeOS way of asking a server for something.

**Recommendation: A.** The power service already owns "when does the screen
go off" and "when does the computer sleep"; keeping the screen on is the
other side of the same choice. One list means one place the person can look,
and sleep gets it for free later.

## How the person sees it

Options for the owner (can be combined):

1. **Power page**, under the Sleep grid: "Kept on by: MediaPlayer (Playing a
   video)". Recommended, smallest.
2. **Deskbar**: the PowerStatus (battery) item's tooltip gets the same line.
3. **No override button.** To get the screen to sleep, the person quits the
   program or locks the screen. Windows and macOS do the same.

## Questions for the owner

1. Option A, B or C? (Recommended: A.)
2. Where should the person see it: the Power page, the Deskbar battery
   tooltip, both, or nowhere? (Recommended: the Power page.)
3. Keep "Keep the computer awake" in the first version, though it only
   works once sleep exists? (Recommended: yes, so programs never change.)
4. MediaPlayer takes a hold while a video plays, in the same change?
   (Recommended: yes, it is the most common case and a good test.)

## Test (after the choice)

A small command-line tool `powerhold` (`powerhold display 60` holds for 60 s)
and a QEMU check: screen saver blank time 1 minute; with a hold no
`screen_blanker` team starts in 90 s; after the tool quits or is killed it
starts within the blank time; behind the lock the hold has no effect. The
power service writes each hold and release to the syslog, so the lead can
check it without looking at the screen.
