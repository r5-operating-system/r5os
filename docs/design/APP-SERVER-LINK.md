# Design: the link between programs and app_server

Design of 4 Dec 2026, after PR #4709 and the review of the same day (a session note, not checked in). It answers one question: what makes drawing from a program to the screen faster on R5, and is a shared-memory ring part of that.

Every claim here is a file and line, a number from the measurement run (with the command that produced it), or a cited source. Where something was not checked, it says so.

## Summary for the owner

- **The link is not where the time goes.** We measured `main` in QEMU (Skia on Lavapipe, the default). In the busiest scenario the messages themselves (`write_port`/`read_port`) cost app_server about 3 % of its CPU time. Drawing (Skia on Lavapipe) takes about three quarters. A ring can only save part of that 3 %.
- **The waiting is the real cost on the link.** A program often stops and waits for app_server to answer a question. Scrolling 5,000 files in Tracker, the Tracker window waited 8.6 s out of 30 s (29 %) for those answers. StyledEdit waited 7.6 s while typing and 8.6 s while scrolling. A ring does not remove one of these waits.
- **Most of those questions are not needed.** About three in four of Tracker's questions ask for a colour or a drawing mode that the program itself set a moment earlier, and most of the rest ask for a transform it could also know. libbe forgets these values after every `PopState()` (`View.cpp:1848-1849`). Text width is asked again for every string, and StyledEdit sets the same cursor again on every mouse move, waiting for an answer each time.
- **Recommendation: option A.** Keep ports. Let libbe remember what it already knows (view state across `PushState`/`PopState`, text widths, the cursor). In these runs that removes between three quarters and nine tenths of the waits in Tracker, and a quarter to nine tenths in StyledEdit (the high end needs the parent transform kept on the client too, see option A), with no new shared memory, no kernel change and no ABI change. That is about three AI sessions of work.
- **Do not merge #4709.** It makes each window about 22 ms slower to open in exchange for saving part of 3 %. Its kernel call for one-team areas is good work. Keep the branch, but do not merge it until something needs it.
- **Limits.** All numbers come from QEMU with Lavapipe. On the 5625U with RADV, drawing is cheaper, so the link becomes a larger share. The same counters will show that on the stick. Painter (Safe mode only) and a real window resize were not measured.

## 1. Where the time goes today, on main, with ports

### How it was measured

- **Image.** `main` at `03b175779b7` plus measurement-only counters (commit `0e1f31ab689`). That patch is not on main and was not pushed: it stays on the local branch `claude/app-server-link-design-37a973`, with the logs. Built with `scripts/build-locked.sh` (4 Dec 2026, 18:08), copied to a private image.
- **Counters.** All print once a second to the serial line, as deltas:
  - libbe, per team (`LinkSender.cpp`, `ServerLink.cpp` and `LinkReceiver.cpp`, copied into `distro/rest/src/kits/app/` by that patch, R5 snippets marked MEASUREMENT ONLY): flushes, bytes, wall time inside `write_port()`, flushes that wait for a reply and the time until the reply arrived, per request code; port reads and the time of the `read_port()` copy; team CPU time.
  - app_server (`distro/desktop/src/servers/app/ServerWindow.cpp`, same marking): per window thread, the batches, the messages, the time spent waiting for the window and Desktop locks, the dispatch time per message code, and redraws.
  - The compositor's own 10 s report lines (`gpu_debug true`; `distro/app_server/Compositor.cpp:3676-3830`): compose and draw medians, Skia's draw profile, app_server team CPU, the frame interval.
- **Runs.**
  - Run 1, all scenarios: `python3 scripts/qemu-app-server-link.py <image> <out> <tests>` (KVM, 4 vCPUs, 4 GB, 1280×800, usb-tablet; QMP drives the mouse and keyboard; `scripts/app-server-link-guest.sh` in the session).
  - Run 2, the gap: `LINK_ARGS=edit` (StyledEdit only), because in run 1 StyledEdit was started by a name that is not on the `PATH` and never opened.
  - Numbers: `py scripts/app-server-link-report.py <serial.log>`. Logs, reports and screenshots (`run1-*`, `run2-*`) and the #4709 design, ring code and diff read for point 5 (`pr4709-*`) are in `generated/app-server-link/` on that local branch, not on main.
- **What a number means.**
  - "write_port" is wall time inside the call. The woken app_server thread runs at a higher priority and may run on the same vCPU before the call returns, so this is an upper bound of the call's cost, not its CPU time.
  - "Reply wait" is the time from the flush to the reply: a full round trip, including app_server's queue.
  - A scenario's lines are those between its `begin` and `end` markers. Each counter line covers one second, so the edges can be off by up to one second.
  - Frames come from the compositor's report windows, which do not line up with the scenarios. "Per frame" figures are approximate.
- **Not measured.**
  - Painter. On `main` it draws only in Safe mode (`Compositor.cpp:86-89`: Skia is on for RADV and Lavapipe).
  - A real full-window resize. In run 2 the drag missed the corner and only moved the cursor; in run 1 the "resize" was a rubber band on the desktop.
  - Real hardware.

### The numbers (QEMU, Lavapipe, Skia)

Per scenario. The "program" is the one being used. "app_server link" is app_server's own `write_port` time plus its `read_port` copy time, against its CPU time.

| Scenario (length) | Program flushes /s | Program round trips /s | Program waiting for replies | app_server CPU | app_server link | Link, all teams |
|---|---|---|---|---|---|---|
| Idle desktop (20 s) | Deskbar 50 | Deskbar 6.3 | Deskbar 0.26 s | 2.5 s | 0.017 s (0.7 %) | 0.07 s |
| Tracker, 5,000 files, wheel (30 s) | 349 | 265 | 8.56 s (29 %) | 24.0 s | 0.74 s (3.1 %) | 1.63 s |
| StyledEdit typing (30 s) | 345 | 188 | 7.63 s (25 %) | 29.8 s | 0.62 s (2.1 %) | 1.45 s |
| StyledEdit scrolling (30 s) | 182 | 100 | 8.61 s (29 %) | 24.3 s | 0.33 s (1.4 %) | 0.74 s |
| Aomi, long page, wheel (30 s) | 54 | 22 | 1.25 s (4 %) | 27.1 s | 0.09 s (0.3 %) | 0.24 s |
| Desktop rubber band (30 s, run 1 "resize") | 519 | 224 | 9.66 s (32 %) | 31.9 s | 0.65 s (2.0 %) | 1.32 s |
| `window_stress` 60 s, 4 threads | 195 | 72 | 310 s summed over 4 threads | 67.2 s | 0.20 s (0.3 %) | 0.36 s |

Sources: the run 1 report (idle, Tracker, Aomi, rubber band, window_stress) and the run 2 report (StyledEdit), both from `scripts/app-server-link-report.py` and kept with the logs. The app_server CPU is the `cpuUs` delta of its `r5link` lines over the scenario.

Flushes and round trips per frame (approximate):
- Tracker: about 18 flushes and 14 round trips per composed frame (10,474 flushes, 7,940 round trips, about 583 frames).
- StyledEdit scrolling: about 11 and 6 (5,458 and 3,000; about 499 frames).
- Aomi: about 4 and 1.7 (1,635 and 654; about 392 frames). Aomi's are one `AS_BEGIN_UPDATE` and one `AS_SYNC` per frame.

### Where app_server's time goes

Tracker scrolling, 30 s: app_server used 24.0 s of CPU.
- The window threads spent 3.39 s dispatching messages: reading the arguments and recording the Skia commands. The top codes were `AS_DRAW_STRING` (5,828, 154 µs each), `AS_VIEW_SCROLL` (778, 918 µs each) and `AS_VIEW_DRAW_BITMAP` (1,944, 201 µs each).
- They waited 0.14 s for locks.
- The link calls took 0.74 s.
- The rest, about 20 s, is the Skia draw thread with Lavapipe and the compositor. The reports say "team cpu" 7.7 to 8.5 s per 10 s, "compose ... cpu" 0.26 to 0.73 s per 10 s, and draw medians of 16 to 28 ms per drawing session.

| Share of app_server CPU, Tracker scrolling | Time | Share |
|---|---|---|
| Port calls (`write_port` + `read_port` copy) | 0.74 s | 3 % |
| Window threads: parse and record | 3.39 s | 14 % |
| Compositor (compose) | about 1.6 s | about 7 % |
| Skia drawing on Lavapipe, the rest | about 18 s | about 76 % |

StyledEdit typing gives the same picture: 30 s of app_server CPU, 0.62 s of port calls, 2.70 s of dispatch.

**The link is a small share of the frame time. A ring that removed every port call would save at most 3 % of app_server's CPU in the heaviest scenario measured.**

### Which round trips, and from which calls

Tracker scrolling, 7,940 round trips in 30 s (wait in brackets):
- `AS_VIEW_GET_LOW_UI_COLOR` 1,942 (2.60 s);
- `AS_VIEW_GET_HIGH_UI_COLOR` 1,942 (2.00 s);
- `AS_VIEW_GET_DRAWING_MODE` 1,942 (1.74 s);
- `AS_BEGIN_UPDATE` 749 (0.84 s);
- `AS_VIEW_GET_PARENT_COMPOSITE` 402 (0.61 s);
- `AS_VIEW_GET_TRANSFORM`, `AS_VIEW_GET_ORIGIN` and `AS_VIEW_GET_SCALE`, 273 each (0.57 s together);
- `AS_SYNC` 62;
- `AS_GET_MOUSE` 62.

The three getters with 1,942 each are one per list row drawn. libbe keeps these values on the client (`ViewState`, `haiku/headers/private/interface/ViewPrivate.h:96-181`) and asks app_server only when its copy is marked invalid (`BView::HighColor()`, `haiku/src/kits/interface/View.cpp:2448-2465`). `BView::PopState()` marks everything invalid except the view colour (`View.cpp:1848-1849`), and `PushState()` drops the parent composite (`:1829`). So a row drawn between `PushState()` and `PopState()` costs three round trips the next time the row asks for a value it set itself.

StyledEdit typing, 5,640 round trips:
- `AS_VIEW_GET_PARENT_COMPOSITE` 1,271 (2.31 s);
- `AS_GET_STRING_WIDTHS` 1,754 (2.12 s);
- `AS_BEGIN_UPDATE` 412 (0.70 s);
- `AS_GET_FAMILY_AND_STYLE_IDS` 434 (0.66 s);
- `AS_VIEW_GET_DRAWING_MODE` 402 (0.58 s);
- transform, origin and scale, 447 each (1.17 s together).

`BFont::GetStringWidths()` asks app_server every time and keeps nothing (`haiku/src/kits/interface/Font.cpp:1036-1063`).

StyledEdit scrolling, 3,000 round trips: `AS_BEGIN_UPDATE` 604 (4.13 s, 6.8 ms each, because app_server is busy with `AS_VIEW_SCROLL` at 5.6 ms each), `AS_VIEW_GET_DRAWING_MODE` 604 (2.04 s), `AS_VIEW_GET_PARENT_COMPOSITE` 591 (1.35 s), transform, origin and scale 397 each.

Moving the mouse over StyledEdit (run 2, "resize"): 864 `AS_SET_VIEW_CURSOR` round trips in 30 s (2.2 ms each). `BTextView` sets the cursor on mouse moves (`haiku/src/kits/interface/TextView.cpp:4904-4918`), and `BView::SetViewCursor()` waits for the reply by default (`View.cpp:1180-1202`, `sync = true`).

Desktop rubber band (run 1): Tracker sent 4,429 `AS_SYNC` (7.2 s of waiting) in 30 s.

Idle desktop: Deskbar sends `AS_GET_WINDOW_LIST` about 6 to 14 times a second, 1 to 9.5 ms each, in every scenario. It also makes about 50 small flushes a second (`AS_FILL_RECT`, `AS_STROKE_LINE`). That is a cost to the battery while nothing happens. It is outside this design (a follow-up).

### Opening and closing windows

360 windows in 61.1 s with 4 threads: about 170 ms per window.
- `AS_CREATE_WINDOW` took 128 ms from request to reply.
- The window threads waited 544 s in total, summed over all threads, for the window and Desktop locks.
- `AS_SHOW_OR_HIDE_WINDOW` took 83 ms per message in dispatch, `AS_ACTIVATE_WINDOW` 73 ms.
- All port calls of all teams together took 0.36 s, about 1 ms per window.

#4709 added about 22 ms per window (its own QEMU pair: 122 against 100 ms per window). That is about 20 times what the ports of a whole window cost here. (This run's 170 ms is not comparable with #4709's 100 ms: another tree, counters on, and Skia on Lavapipe.)

### What this means for a ring

- The most a ring can save is the port calls: 3 % of app_server's CPU in the heaviest scenario, and at most about 1.6 s of thread time per 30 s across all teams (the "Link, all teams" column, itself an upper bound).
- It does not change the round trips. Those are 25 to 32 % of the waiting time of the program being used. The `FlushWithReply()` spin of #4709 (20 µs, `kReplySpinTime`) is far below the 0.6 to 7 ms a reply takes here, because the reply waits behind drawing work in app_server.
- **Is the ring the wrong project?** On these numbers, yes.

## 2. What Haiku does now, exactly

Sources: `main` at `03b175779b7`. `haiku/...` is the Haiku tree as checked in; `distro/...` is the R5 copy that replaces it at apply time.

### The buffer and when it is sent

- The link buffer starts at 2048 bytes and may grow to 65536 (`haiku/src/kits/app/link_message.h:17-18`, `kInitialBufferSize = 2048`, `kMaxBufferSize = 65536`). The port message code is `'_PTL'` (line 15).
- `LinkSender::StartMessage()` flushes when the new message does not fit, or when the current message starts after the watermark `kInitialBufferSize - 24` = 2024 bytes (`haiku/src/kits/app/LinkSender.cpp:50`, `:99-103`). So a burst of drawing goes out in pieces of about 2 KiB, one `write_port()` each. The comment at `:96-98` says the buffer size is deliberately not used, "to not delay the time between buffer flushes too much".
- A single attachment of 64 KiB or more travels in an area: `create_area()` plus `_kern_transfer_area()` to the server team (`LinkSender.cpp:168-205`).
- `LinkSender::Flush()` is one `write_port()` (or `write_port_etc()` with a timeout) of the whole buffer (`LinkSender.cpp:424-458`).
- `ServerLink::FlushWithReply()` is `Flush(B_INFINITE_TIMEOUT, true)` followed by `GetNextMessage()` on the reply port (`haiku/src/kits/app/ServerLink.cpp:45-52`). That is a full round trip: the caller sleeps until app_server has read, handled and answered the request.
- On the receiving side `LinkReceiver::ReadFromPort()` first waits for a message with `port_buffer_size_etc()` (inside `AdjustReplyBuffer()`), then copies it out with `read_port()` (`distro/rest/src/kits/app/LinkReceiver.cpp:227-251` on main). `HasMessages()` looks at the rest of the buffer and at `port_count()` (`:131-136`).

### When a window flushes

- `BWindow::Flush()` takes the window lock and flushes (`distro/desktop/src/kits/interface/Window.cpp:791-797`). `BWindow::Sync()` sends `AS_SYNC` and waits for the reply (`:801-813`).
- An update is a round trip and a flush. On `_UPDATE_` the window sends `AS_BEGIN_UPDATE` with `FlushWithReply()` and gets the window position, size and the list of views to draw (`Window.cpp:1333-1400`). It then calls `Draw()` for each view, sends `AS_END_UPDATE` and flushes (`:1430-1432`). Every repaint after a scroll, an expose or `Invalidate()` goes this way.
- `BView` flushes by itself in `Invalidate()` (`haiku/src/kits/interface/View.cpp:4814-4844`), `ScrollTo()` (`:1747`), `Show()`/`Hide()`, `SetViewColor()` and a few others (the `fLink->Flush()` calls listed by `grep` in `View.cpp`). Drawing done outside an update stays in the buffer until the watermark, an explicit `Flush()`, or the next call that flushes.
- `BWindow::task_looper()` does not flush after each message (`Window.cpp:3124-3235`); the Be Book describes this buffering as intended: `Flush()` sends the window's "App Server-bound messages" and returns, `Sync()` also waits for them to be processed (Be Book, BWindow, https://www.haiku-os.org/legacy-docs/bebook/BWindow.html, read 4 Dec 2026).

### Which calls wait for a reply

- `BView` has 24 `FlushWithReply()` calls (`grep -c` on `View.cpp`). Most are getters behind a client-side cache: `HighColor()` asks the server only when `B_VIEW_HIGH_COLOR_BIT` is not valid (`View.cpp:2448-2465`); the same holds for `PenSize()`, `LowColor()`, `DrawingMode()`, `Origin()`, `Scale()` and the others. The uncached ones are `GetMouse()` (`:1625`), `GetClippingRegion()` (`:2999`), `EndPicture()` (`:4579`), `DragMessage()` (`:1534`) and `SetViewCursor()` (`:1201`).
- Font metrics are not cached on the client. `BFont::GetStringWidths()`, and so every `StringWidth()`, is a round trip on the application link (`BPrivate::AppServerLink`) each time it is called (`haiku/src/kits/interface/Font.cpp:1036-1063`, `:1009-1030`). `GetHeight()` caches the result in the `BFont` object only (`:1185-1203`). `GetEscapements()`, `GetEdges()`, `GetBoundingBoxes...()` and `GetHasGlyphs()` are round trips too (`Font.cpp:1100-1375`).
- `BWindow` has about 30 `FlushWithReply()` calls (`grep` on `Window.cpp`), nearly all for rare window operations (`SendBehind`, `IsFront`, `SetSizeLimits`, decorator settings), plus the `AS_BEGIN_UPDATE` above.

### The server side

- Each window has a `ServerWindow` thread. `_MessageLooper()` reads a message, takes the window lock, takes the Desktop's single-window read lock (or the all-windows write lock for some codes), dispatches, and keeps going while `HasMessages()` says yes, up to 70 messages or 10 ms, before it lets the Desktop lock go (`distro/desktop/src/servers/app/ServerWindow.cpp:4388-4550` on main, the limit at `:4530`).
- `AS_SYNC` answers after earlier commands were carried out; on R5, for an offscreen window drawn by the GPU it also waits for the compose thread (`ServerWindow.cpp:1134-1156`, R5 snippet M12).
- `AS_BEGIN_UPDATE` and `AS_END_UPDATE` go to `Window::BeginUpdate()` / `EndUpdate()` (`:1158-1166`).

### What is shared memory already

- Bitmap pixels: app_server allocates them from areas made by `ClientMemoryAllocator` with `create_area(..., B_READ_AREA | B_WRITE_AREA | B_CLONEABLE_AREA)` (`haiku/src/servers/app/ClientMemoryAllocator.cpp:271-272`), and the client maps them with `clone_area()` in `ServerMemoryAllocator` (`haiku/src/kits/app/ServerMemoryAllocator.cpp:95-97`). `DrawBitmap()` of a `BBitmap` therefore sends only a token over the link, not the pixels. Note: `B_CLONEABLE_AREA` means any team that knows the area id can clone it; that is Haiku's model for bitmaps today and is why #4709 needed a one-team area for anything app_server must trust.
- `BDirectWindow` maps the frame buffer and gets the clipping list in a shared `direct_buffer_info` (`haiku/src/kits/game/DirectWindow.cpp:391-399`, `:482-491`).
- R5's compositor gives each window its own buffer (`docs/GRAPHICS.md`, compositor); the pixels never cross the link.

### BeOS R5

The Be Book (BWindow and BView pages, as above) documents the same contract: drawing calls are buffered per window, `Flush()` sends them, `Sync()` waits, and `OpenViewTransaction()` makes `Flush()` a no-op until `CommitViewTransaction()` (BWindow page). The wire format and the buffer size of BeOS R5 itself are not public; not checked.

## 3. What others do

Each row: what goes through shared memory, what goes through messages, how the reader wakes up, the cost to set up, and the defence against a hostile client. Every fact has its source; "not in the source" means the page read did not say it.

| System | Shared memory | Messages | Wake-up | Set-up | Hostile client |
|---|---|---|---|---|---|
| Chrome GPU command buffer | the command ring and transfer buffers (client "writes commands into some shared memory") [C1] | `Flush`/`OrderingBarrier` send the put offset; `WaitForGetOffsetInRange` waits [C2] | an IPC per flush carries the put offset [C1][C2]; no spin described | a transfer buffer + `SetGetBuffer` IPC [C2] | "Assume the client can go rogue"; every command and every shared-memory offset is validated [C1] |
| Wayland | pixels only: a `wl_shm` pool is a file descriptor the compositor `mmap`s; buffers are carved from the pool [W1] | all requests, as 32-bit words on one Unix socket per client [W2] | the socket; libwayland queues requests (`want_flush`) and sends with `sendmsg(MSG_DONTWAIT)` on flush or when the buffer reaches its 4096-byte default [W3] | one pool per client, buffers by offset [W1] | not in the sources read (SIGBUS on a truncated pool: not checked) |
| Fuchsia Flatland | images in sysmem buffers, "No copies are made" [F1][F2] | commands are enqueued, `Present()` commits them [F1] | one deadline-scheduled render thread; each session on its own dispatcher [F1] | a multi-step sysmem token negotiation per buffer collection [F2] | flow control: a `Present()` needs a present credit; without one the server returns `NO_PRESENTS_REMAINING` and errors close the channel [F3] |
| macOS WindowServer | not in the sources read | clients call through MIG-generated Mach messages; each framework has a server loop on its own thread [M1] | Mach message | not in the sources read | the 2016 analysis treats WindowServer as an attack surface reachable from sandboxed apps [M1] |
| Android | buffers by handle (gralloc); "Buffer contents are never copied by BufferQueue" [A1] | Binder carries the handles [A1] | SurfaceFlinger "wakes only when there's work to be done", on VSync [A1][A2] | a layer requested through WindowManager [A2] | not in the sources read |
| X11 | MIT-SHM: image data in a System V segment the server attaches [X1] | the core protocol on the socket; Xlib's output buffer is 16384 bytes by default (`XLIBDEFAULTBUFSIZE`, libX11 1.8.14 `OpenDis.c`) [X2] | the socket | `XShmAttach` per segment [X1] | segments readable and writeable only by the client's uid where the server can learn it [X1] |

What the comparison says:

1. **Of the systems compared, only Chrome puts drawing commands from an untrusted client into a shared ring that the server parses**, and Chrome does it to a GPU process that validates every command and every offset as its first design goal [C1]. Wayland, Android and Fuchsia move *finished pixels* through shared memory and keep the commands on a message channel [W1][A1][F1].
2. **The work per frame is cut on the client, not on the link.** Android records `View#draw` into a display list on the UI thread and replays it on the RenderThread (Android "Slow rendering" guide [A3]; "The system captures these commands into a display list" [A4]). Only the finished buffer goes to SurfaceFlinger [A1]. Flatland and Wayland send one batch per frame and a commit (`Present()`, `wl_surface.commit`) [F1][W4].
3. **Batching sizes.** Chrome flushes the command buffer automatically when 1/16 of the ring is pending while the service is idle (1/2 while it is busy), and also every 500 µs, checked every 100 commands (`kAutoFlushSmall = 16`, `kAutoFlushBig = 2`, `kPeriodicFlushDelayInMicroseconds = 500`, `kCommandsPerFlushCheck = 100`, `gpu/command_buffer/client/cmd_buffer_helper.h`/`.cc`, main) [C2]. libwayland's default buffer is 4096 bytes [W3], Xlib's 16384 [X2]. Haiku's 2024-byte watermark is the smallest of these.
4. **Round trips are the old enemy.** The XCB paper's argument is that Xlib "often blocks for a full round trip" on requests that need a reply, and that latency, not bandwidth, limited X clients [X3]. XCB's answer was to send the request and collect the reply later, not shared memory.
5. **Measured gains.** None of the sources read gives a number for a command ring against a socket or port. Not checked beyond those sources.

Sources (read 4 Dec 2026):
- [C1] Chromium, "GPU Command Buffer" design document, https://www.chromium.org/developers/design-documents/gpu-command-buffer/ (old design note; mentions Pepper/NaCl).
- [C2] Chromium `gpu/command_buffer/client/cmd_buffer_helper.h` and `.cc`, https://chromium.googlesource.com/chromium/src/+/main/gpu/command_buffer/client/ (main branch, 4 Dec 2026); sync tokens: `docs/gpu/sync_token_internals.md` (main).
- [W1] The Wayland Book, "Shared memory buffers", https://wayland-book.com/surfaces/shared-memory.html.
- [W2] The Wayland Book, "Wire protocol", https://wayland-book.com/protocol-design/wire-protocol.html; Wayland protocol documentation, https://wayland.freedesktop.org/docs/book/Protocol.html.
- [W3] libwayland `src/connection.c` and `src/wayland-private.h` (`WL_BUFFER_DEFAULT_SIZE_POT 12`), GitHub mirror https://github.com/wayland-mirror/wayland, main branch, 4 Dec 2026.
- [W4] The Wayland Book, "Frame callbacks", https://wayland-book.com/surfaces-in-depth/frame-callbacks.html.
- [F1] Fuchsia, "Flatland", https://fuchsia.dev/fuchsia-src/concepts/ui/scenic/flatland.
- [F2] Fuchsia, "Life of a Flatland image", https://fuchsia.dev/fuchsia-src/concepts/ui/scenic/life_of_a_flatland_image.
- [F3] Fuchsia FIDL reference `fuchsia.ui.composition`, `Flatland.Present`, https://fuchsia.dev/reference/fidl/fuchsia.ui.composition.
- [M1] Keen Security Lab, "WindowServer: The privilege chameleon on macOS (Part 1)", 22 Jul 2016 (OS X 10.11), https://keenlab.tencent.com/en/2016/07/22/WindowServer-The-privilege-chameleon-on-macOS-Part-1/. Apple's own pages (IOSurface, Cocoa view guide) did not load; where macOS keeps window pixels is not checked.
- [A1] Android, "BufferQueue and Gralloc", https://source.android.com/docs/core/graphics/arch-bq-gralloc.
- [A2] Android, "SurfaceFlinger and WindowManager", https://source.android.com/docs/core/graphics/surfaceflinger-windowmanager.
- [A3] Android, "Slow rendering", https://developer.android.com/topic/performance/vitals/render ("Record View#draw on the UI thread", "DrawFrame on the RenderThread").
- [A4] Android, "Profile GPU rendering", https://developer.android.com/topic/performance/rendering/profile-gpu.
- [X1] MIT-SHM extension, version 1.0 (X11R7.7), https://xorg.freedesktop.org/archive/current/doc/xextproto/shm.html.
- [X2] libX11 2:1.8.14-1, `src/OpenDis.c`, https://sources.debian.org/src/libx11/2%3A1.8.14-1/src/OpenDis.c.
- [X3] B. Massey, J. Sharp, "XCB: An X Protocol C Binding", USENIX ALS 2001, https://www.usenix.org/legacy/publications/library/proceedings/als01/full_papers/massey/massey.pdf (quoted from the search summary of the paper; the PDF text could not be extracted here).

## 4. The options, side by side

The expected gains below are upper bounds taken from the point 1 numbers: what disappears if the step works fully. They are QEMU with Lavapipe.

Rules that hold for every option:
- the libbe ABI and the public headers stay unchanged;
- ports always stay as the fallback;
- `BMessage` events to `BLooper` ports are not touched.

### (A) Keep ports; cut round trips and flushes

- **A1. Keep the view state valid across `PushState()`/`PopState()`.**
  - What: libbe keeps a stack of its own `ViewState` copies. `PopState()` restores the copy, with its valid flags, instead of clearing them (`View.cpp:1848-1849`). app_server's state after a pop is by definition the state at the matching push, so the client already knows it.
  - Where: `ViewState` is private (`haiku/headers/private/interface/ViewPrivate.h:96`). `BView` only holds a pointer to it (`haiku/headers/os/interface/View.h:821`), so a stack inside `ViewState` changes no public layout.
  - Expected gain:
    - Colours and drawing mode alone: Tracker scrolling 5,826 of 7,940 round trips (6.34 s of 8.56 s waiting, 74 %).
    - With the parent composite and transform as well: 7,047 (7.52 s, 88 %).
    - StyledEdit typing: 0.67 s (drawing mode and pen size), up to 4.15 s with the composite.
    - StyledEdit scrolling: 2.09 s, up to 4.49 s of 8.61 s.
  - The parent composite: `TransformTo()` asks app_server for `AS_VIEW_GET_PARENT_COMPOSITE` when its copy is not valid (`View.cpp:1984-2004`), and `PushState()` drops that copy (`:1829`). Keeping it means libbe computes the composite at a push the way app_server does. That rule is in app_server's view state code (not checked in detail for this design). A1 can ship without it and add it as a second step.
  - Risk:
    - A wrong cached value draws wrong colours. A test can compare every cached getter with an uncached one, in a debug build.
    - Code that changes the state outside libbe would break the assumption. None is known; app_server changes a view's state only on the client's request (not checked for every handler).
- **A2. Cache text widths on the client.**
  - What: a libbe-wide cache keyed by font family and style id, size, spacing and the string. It is invalidated when the font list revision changes (`FontList::_RevisionOnServer()`, `Font.cpp:86`, `:303`).
  - Expected gain: StyledEdit typing, 1,754 `AS_GET_STRING_WIDTHS` round trips (2.12 s). `AS_GET_FAMILY_AND_STYLE_IDS` (434, 0.66 s) can be cached the same way. Tracker typing on the desktop (run 1): 367 width and 352 escapement round trips.
  - Risk:
    - Memory: the cache needs a size limit.
    - A font setting that changes the widths (hinting, the font itself) must clear the cache. Today that is the revision.
    - Glyph widths that depend on the R5 display scaling must be part of the key. That comes later with the scaling work.
- **A3. Do not resend an unchanged cursor.** `BView::SetViewCursor()` waits for a reply by default (`View.cpp:1180-1202`). If libbe remembers the last cursor token per view and skips an identical one, the 864 round trips (1.88 s waiting) of a mouse moving over StyledEdit go away.
  - Risk: none known. The reply only confirms that app_server took the cursor, which it already has.
- **A4. Fewer plain flushes.** A larger watermark (today 2,024 bytes, `LinkSender.cpp:50`), and one flush per update instead of one per 2 KiB. Flushes without a reply are only 2,534 of Tracker's 10,474 and 4,717 of StyledEdit's 10,357 when typing.
  - Expected gain: at most those `write_port` calls, about 0.2 s per 30 s in Tracker (79 µs average, an upper bound as above).
  - Risk: drawing arrives later at app_server within a frame. Chrome flushes every 500 µs for that reason (point 3).
  - The smallest gain of A. Do it last, or not at all.
- **Security for A:** no new shared memory and no new kernel call. Everything stays inside the client's own process.
- **Work:** A1 and A3, one session. A2, one session. Measurement with the existing counters, one session. About three AI sessions.

### (B) One ring per application, not per window

- Expected gain: at most the port calls, 0.7 % to 3.1 % of app_server's CPU and up to 1.6 s of thread time per 30 s across teams (point 1). Round trips unchanged.
- Set-up: once per application. The area id can come back in the `AS_CREATE_APP` reply, so the 22 ms per window of #4709 goes away.
- Risk:
  - All windows of a program share one ring. Either every window thread takes a lock on the client to write, or each writes its own records with an atomic reservation. app_server must then hand records to the right window thread, which means an extra copy or a dispatcher thread. app_server's per-window threads (`ServerWindow::_MessageLooper()`) read their own ports today.
  - Lost wakes (point 5).
  - app_server parses memory the client can still write. The copy before parsing of #4709 stays necessary.
- Work: the #4709 code cannot be reused as it is (it is per link). About 3 to 4 sessions plus a security review.

### (C) A ring set up lazily, on the first link that really sends a lot

- Expected gain: the same as B on the links that get one, which here would be the one window being used. At most 3 % of app_server's CPU.
- Set-up: only for busy links. The area id needs a new message or a reply that already exists, because the window is already open.
- Risk: as B, plus a link that changes from port to ring while it runs, so ordering across the switch must be proven. #4709 already handles a mix of port and ring with markers.
- Work: 2 to 3 sessions on top of #4709, plus the wake fix (point 5).

### (D) Retained or recorded drawing

- What: the client records a view's drawing once (`BPicture` exists: `BView::BeginPicture()`/`EndPicture()`, `View.cpp:4579`), and app_server replays it without new commands crossing the link. Android does this on the client side, with display lists replayed on the RenderThread (point 3).
- Expected gain on the link: the commands that cross. The link is not the cost here.
- Expected gain on drawing: app_server's drawing is 76 % of its CPU when Tracker scrolls. A retained picture saves only if app_server keeps the result (a cached texture) and does not draw the picture again. That is a drawing-engine project (Skia, compositor), not a link project. Not measured.
- Risk: every application would have to draw into pictures, or libbe would have to do it for them. That is a big behaviour change for invalidation and clipping.
- Work: several sessions. Not part of this design.

### (E) A combination

A first. Look at a ring again only when a measurement on real hardware shows that the link has become large (point 6).

### Side by side

| Option | Measured upper bound (QEMU) | What it does to round trips | New shared memory | Kernel change | Work (AI sessions) |
|---|---|---|---|---|---|
| A1 state across push/pop | 74–88 % of Tracker's waits; 9–54 % of StyledEdit's | removes them | no | no | 1 (with A3) |
| A2 width cache | 2.1 s of StyledEdit's 7.6 s waiting when typing | removes them | no | no | 1 |
| A3 cursor | 1.9 s of 30 s while the mouse moves over text | removes them | no | no | (with A1) |
| A4 fewer plain flushes | ≤ 0.2 s of `write_port` per 30 s | none | no | no | 1 |
| B ring per application | ≤ 3.1 % of app_server's CPU | none | yes, parsed by app_server | yes (#4709's) | 3–4 |
| C lazy ring | ≤ 3.1 % of app_server's CPU | none | yes | yes | 2–3 |
| D retained drawing | not measured; the link is not its gain | fewer commands | maybe | no | several |

## 5. If a ring stays in

(Applies only if point 6 keeps a ring step.)

- **Lost wake.** In #4709 the writer clears `readerSleeping` with an exchange and then sends the wake with `write_port_etc(..., B_RELATIVE_TIMEOUT, 0)` and ignores the result (`distro/desktop/src/kits/app/LinkRing.cpp:307-320` on `claude/app-server-ring` at `98728651bb`). A full port (`B_WOULD_BLOCK`) is harmless: the reader then has port messages to read, and it peeks the ring again before it sleeps. Any other failure (for example `B_INTERRUPTED` from a signal, or `B_NO_MEMORY`) leaves the flag at 0 with no wake sent, so no later publish sends one either, and the reader sleeps on its port until some unrelated port message arrives. That is a permanent stall for that window, which matches the blank Tracker desktop seen once (not reproduced; review of 4 Dec). The Dekker order itself (store head, full fence, load flag on the writer; store flag, full fence, peek on the reader, `:586-600`) is correct as written. A provably free design: the wake must not depend on a send that can fail silently. Either retry the send until it is accepted or the port is gone, and set the flag back to 1 when the send fails; or wake the reader with a kernel object that cannot drop a signal, such as a semaphore count per link (`release_sem_etc()` with `B_DO_NOT_RESCHEDULE`). The second is simpler to prove, but app_server's window thread waits on its port today, so it would wait on two objects. Haiku has `wait_for_objects()` for that, with `B_EVENT_READ` for a port and `B_EVENT_ACQUIRE_SEMAPHORE` for a semaphore (`haiku/headers/os/kernel/OS.h:635-666`); app_server does not use it anywhere today (`grep` over `haiku/src/servers/app`, `distro/desktop/src/servers/app` and `distro/app_server`).
- **No new round trip.** The area id goes into the existing `AS_CREATE_WINDOW` reply, which `_MessageLooper()` already sends before it reads anything (`ServerWindow.cpp:4392-4410` on main). app_server attaches its side before that reply is flushed, and that one flush is forced onto the port (the review's point).
- **The kernel work of #4709.** `_kern_r5_share_area()` and `B_R5_ONE_TEAM_AREA` are additive, documented (`docs/KERNEL.md` on that branch) and covered by `r5_link_ring_test`. They are needed for any area app_server must trust, not only for a ring. Keep them if a ring stays; otherwise leave them unmerged with the branch, since nothing else on main needs them today.

## 6. Recommendation, and a measurement plan

**Recommendation: option A (A1, A3, A2, in that order), with A4 only if the measurement after A1 to A3 still shows plain flushes worth cutting.**

- #4709: recommended to close without merging, when the owner decides. The branch stays for its kernel call and its tests.
- No ring work until a measurement on the 5625U, with RADV and the same counters, shows that port calls take more than 10 % of app_server's CPU in one of these scenarios.

Plan:

- The same image runs with each step on and off. For the measurement only, each step reads a switch at libbe start-up (an environment variable such as `R5_LINK_NO_STATE_CACHE=1`), so one boot can run every scenario both ways. The switch is removed before merging.
- The counters of this round are applied again for the measurement only (they never go to main), and the scripts are reused:
  - `scripts/qemu-app-server-link.py`, `scripts/app-server-link-guest.sh` (with the StyledEdit path fixed, and the resize corner found by `hey` instead of a fixed point);
  - `scripts/app-server-link-report.py`.
- One build and one QEMU run for all steps together, at most one more for gaps.

| Step | Scenario | Must improve | Threshold, else drop the step |
|---|---|---|---|
| A1 | Tracker, 5,000 files, wheel, 30 s | Tracker round trips (7,940) and Tracker reply wait (8.56 s) | round trips at least 50 % lower **and** reply wait at least 40 % lower; frame interval median not more than 10 % worse |
| A1 | StyledEdit scrolling, 30 s | StyledEdit reply wait (8.61 s) | at least 20 % lower |
| A3 | mouse moving over StyledEdit, 30 s | `AS_SET_VIEW_CURSOR` round trips (864) | at least 90 % lower |
| A2 | StyledEdit typing, 30 s | `AS_GET_STRING_WIDTHS` + `AS_GET_FAMILY_AND_STYLE_IDS` round trips (2,188), StyledEdit reply wait (7.63 s) | round trips at least 80 % lower **and** reply wait at least 20 % lower |
| A4 | Tracker and StyledEdit, as above | plain flushes and summed `write_port` time | flushes at least 50 % lower **and** `write_port` time at least 30 % lower, with no worse frame interval or input latency |
| all | window_stress 60 s, Aomi scroll, idle | windows per minute, Aomi frame interval, app_server CPU at idle | no worse than 5 % (guard only) |

Real hardware: the same run on the 5625U stick, as part of a planned stick round, not a stick of its own. It also answers the ring question: if the port calls stay below 10 % of app_server's CPU with RADV, the ring stays closed.

Not in this plan (follow-ups):
- Deskbar's idle polling (`AS_GET_WINDOW_LIST` 6 to 14 times a second, and about 50 flushes a second at idle).
- Skia's draw cost on Lavapipe, which is where app_server's time goes (M13 performance work).

## 7. Status (6 Dec 2026)

Option A is built: A1 (view state across `PushState`/`PopState`), A3 (cursor) and A2 (text widths and font IDs, with the `font_generation` counter in app_server's shared read-only memory). A4 is not built. The details, the mistake found on the way (an unread `AS_SET_VIEW_CURSOR` reply) and the test runs are in `CHANGELOG.md`, entry of 6 Dec 2026.

Against the thresholds of section 6 (QEMU, Skia on Lavapipe, not RADV; scenarios of 12 s instead of 30 s, caches on and off in the same boot):

| Step | Threshold | Result | Kept |
|---|---|---|---|
| A1 Tracker | round trips −50 %, reply wait −40 %, frame interval not more than 10 % worse | −83 to −88 %, −81 %, 18 → 15 ms | yes |
| A1 StyledEdit scrolling | reply wait −20 % | −43 % | yes |
| A3 | `AS_SET_VIEW_CURSOR` round trips −90 % | −98 to −99 % | yes |
| A2 | round trips −80 %, reply wait −20 % | −78.6 to −79.7 %, −90 % | yes, by the owner's decision: the rest are first-time strings |
| guard | `window_stress`, Aomi, idle no worse than 5 % | not comparable: another session's jam ran in every run | not proven |

Still open: the guard numbers on a quiet host, and the same run on the 5625U with RADV in a planned stick round.
