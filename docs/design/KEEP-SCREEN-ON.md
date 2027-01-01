<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Keep the screen on (issue #5531)

Status: chosen by the owner on 15 Dec 2026 (option A, see "Decisions") and
built in the same pull request (#5537, merged on 15 Dec 2026). No test in QEMU is
recorded.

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
| Computer sleep | power service | "Put the computer to sleep after", since 25 Dec 2026 and off by default (`docs/POWER.md`, section 6, "When it sleeps by itself"). |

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
  that person is on screen again. Since 25 Dec 2026 (owner) this is so for the
  display only. A hold that keeps the computer awake counts for as long as its
  program runs, also behind the lock and also of a person who is not on screen:
  a copy, an update, sound that plays.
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
			uint32		fFlags;
			status_t	fStatus;
			uint32		_reserved[4];
};

}	// namespace BPowerKit

// The quiet C call under it, for C code (SDL) and ports
status_t	r5_power_hold(uint32 flags, const char* reason, int32* _token);
status_t	r5_power_release(int32 token);

// BPowerRoster, added at the end: the caller's own holds, for the Power page
status_t	BPowerRoster::GetHolds(BMessage* holds) const;
// kMsgPowerChanged gets B_POWER_HOLDS_CHANGED (7) when the list changes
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
| Godot (`DisplayServerR5::screen_set_keep_on(bool)`, godot-r5 fork) | Follow-up issue (the godot-r5 fork is being changed by the editor work): `true`: `new BPowerHold(B_HOLD_DISPLAY_ON, "Running <project name>")`; `false`: delete it. `screen_is_kept_on()` returns whether the hold exists and `InitCheck()` was `B_OK`. Link `r5power`. |
| SDL 3 (`distro/sdl3`) | Done: `src/video/haiku/SDL_bscreensaver.cc` and `patches/r5-screensaver.patch` give the Haiku video driver a `SuspendScreenSaver` hook. `SDL_DisableScreenSaver()` calls `r5_power_hold(B_HOLD_DISPLAY_ON, <app name, else the program's file name>)`, `SDL_EnableScreenSaver()` calls `r5_power_release()`. SDL turns the screen saver off by default while a program has its video open, so every SDL 3 game is covered; like on other systems this also holds while the game is in the background, and so delays the automatic lock, unless the program sets `SDL_HINT_VIDEO_ALLOW_SCREENSAVER` to 1 (review 15 Dec 2026: documented, not changed). `libr5power.so` is loaded at run time. Needs the package rebuilt (`build-sdl3.sh`, now revision 2) before it is in the image. |
| SDL 2 (`distro/sdl2`) | Follow-up issue: the same hook in SDL 2's Haiku driver. |
| MediaPlayer | Done: holds while a video plays (not for sound alone, not when paused or stopped; dropped when the window closes). |
| Terminal | `powerhold display|awake|both <seconds> [reason]` holds; `powerhold --list` shows the holds. |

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

## Decisions (owner, 15 Dec 2026)

1. Option A: the power service keeps the list and tells input_server which
   accounts hold the screen on.
2. The person sees it on the Power page: "Kept on by: <program> (<reason>)",
   and "Kept awake by:" for a hold that only keeps the computer awake. Not
   in the Deskbar.
3. `B_HOLD_SYSTEM_AWAKE` is in the first version.
4. MediaPlayer holds while a video plays, in the same change.
5. A hold taken while the display is already off does not turn it on; it
   only stops the timer. The display comes back with input, as always (the
   person pressing Play is input too). A screen saver that already runs
   stays until input, too.

## How it is built

- `libr5power.so` (`distro/power/lib`): `BPowerHold`, `r5_power_hold()`,
  `r5_power_release()`, `BPowerRoster::GetHolds()`. The requests
  `kMsgPowerHold`, `kMsgPowerRelease` and `kMsgPowerGetHolds` go to the power
  service's admin port (`<PowerProtocol.h>`).
- The power service (`distro/power/server/power_holds.cpp`): the list, the
  limits, the cleaned reason, the program name (the file name of the team's
  program). On every tick (5 s) it drops the holds of dead teams; a display
  hold of the account in Login's session file counts as input for "Turn off
  the display after". Limits: 8 per team, 16 per account, 64 in all. A hold
  remembers the team's program image, so it ends at `exec()` too. Tokens
  start from the time since boot, so a token from before a restart of the
  service names no new hold; the holds themselves are lost in that restart
  (`InitCheck()` stays `B_OK`, documented in LIBR5.md and R5Book). The admin
  thread only changes the list and posts `kMsgPowerHoldsChanged` to the
  service's looper, which tells the watchers of that account and of uid 0
  (`B_POWER_HOLDS_CHANGED`) and input_server when the set of holding
  accounts changed. While a hold exists the list goes to input_server on
  every tick, with a serial. Each hold, release and drop is a syslog line
  `power_daemon: hold ...`, at most 30 a minute.
- Since 23 Dec 2026 (issue #5596) the program chooses the token and sends it
  along, and the service keeps a hold by team and token. A call finds the
  admin port in the service's list of ports, without its looper, keeps it for
  the next call, and waits at most 50 ms for the answer. A request that is in
  the port is carried out, so a late answer is `B_OK` and the hold can be
  released. The library's tokens start from the time since boot too, so a
  token from before `exec()` does not come back.
- input_server (`IS_R5_SET_SCREEN_SAVER_HOLD`, only from uid 0 running
  `/boot/system/servers/power_daemon`): keeps the set of accounts, and
  ignores a list whose serial is not newer than the last. A list older than
  15 s counts as empty, so a power service that quit or hangs holds nothing. The screen saver filter asks `_r5_input_server_screen_saver_held()`
  on its check (at most every 5 s); it is true only when the account on
  screen is in the set and the screen is not Sign in, the lock or the
  administrator prompt. Then the filter counts it as input. A screen saver
  that already runs stays; the blank corner still starts it.
- The Power page (`distro/settings/PowerModule.cpp`): the two lines in the
  Sleep box, hidden while there is no hold, updated on
  `B_POWER_HOLDS_CHANGED`. A long line is cut; its tooltip has the whole
  line.

## Test (QEMU)

Build the image as usual (the change touches libr5power, the power service,
input_server and its screen saver filter, Settings and MediaPlayer). The
catalogs of Settings (Power) and MediaPlayer get two and one new strings;
export them after the build (`scripts/catalogs.py export`).

1. **Automatic, about 5 minutes.** Boot, sign in. In the Screen saver
   preference turn the screen saver on with "Start screen saver after"
   1 minute (any module). Copy `distro/power/tools/powerhold/test-powerhold.sh`
   into the guest and run `sh test-powerhold.sh` in a Terminal. Do not touch
   the mouse or the keyboard until it ends. A screen saver that already runs
   (for example because the preference was turned on after more than a
   minute without input) does not spoil the run: each step takes its hold
   first and only then quits the screen saver, because quitting it is not
   input and without a hold the filter starts it again within 5 s. A screen
   saver that does not quit (a password is set) stops the test with exit 2
   ("CANNOT RUN"). A good run prints, and writes to the serial log through
   `/dev/dprintf`:

   ```
   powerhold-test: list powerhold	team <n>	uid <n>	display 	QEMU test
   powerhold-test: listed ok
   powerhold-test: held, start: no screen saver ok
   powerhold-test: held ok
   powerhold-test: list empty after kill ok
   powerhold-test: screen saver after kill ok
   powerhold-test: short hold: no screen saver ok
   powerhold-test: released ok
   powerhold-test: awake hold listed ok
   powerhold-test: no screen saver right after the display hold ok
   powerhold-test: awake hold does not hold the screen saver ok
   powerhold-test: syslog ... power_daemon: hold <n> by powerhold (team <n>, uid <n>), flags 0x1
   powerhold-test: syslog ... input_server: screen saver held for 1 accounts
   powerhold-test: done ok
   ```

   "held, start" means no screen saver 10 s after the hold was taken and a
   running one was quit; "held" means none for 100 s with a blank time of
   60 s; "screen saver after kill" means the service noticed the killed team
   and the screen saver came back. A screen saver is left running at the end.
   When "held" fails, grep the syslog for `input_server: screen saver` (the
   list arrived, or was refused from the wrong team) and
   `power_daemon: input_server did not take` (the send failed).
2. **Power page.** Run `powerhold display 0 "QEMU test" &`, open
   Settings › Power: the Sleep box ends with "Kept on by: powerhold (QEMU
   test)". `kill %1`: the line goes within 5 s. With `powerhold awake 0 &`
   the line is "Kept awake by: powerhold (powerhold)".
3. **MediaPlayer.** Play a video file: `powerhold --list` shows
   `MediaPlayer ... display  Playing a video`. Pause: the list is empty.
   Play a sound file: the list stays empty.
4. **Lock.** With `powerhold display 0 &` running, lock the screen from the
   Deskbar: the lock screen comes as always. Unlock; the hold still counts
   (`powerhold --list`).
5. **Display off** (optional; QEMU's display may not turn off): with the lock
   open, set Power › "Turn off the display after" to 1 minute. Without a hold
   the syslog shows `power_daemon: idle, turning the display off` after a
   minute without input; with `powerhold display 0 &` it does not. Start
   `powerhold display 0 &` from an SSH shell while the display is off: it
   stays off until a key or the mouse (decision 5).

Not tested by this: fast user switching (the hold of a hidden person must not
count; it follows from the session file and the uid on screen), and the
SDL 3 hook (needs the rebuilt package).
