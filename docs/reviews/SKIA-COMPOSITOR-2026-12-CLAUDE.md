# Audit of Skia drawing and the compositor (Claude, 6 Dec 2026)

Independent audit after `generated/SKIA-COMPOSITOR-AUDIT-BRIEF.md`. Base:
`origin/main` at `fff0355c119` with open PR #4939
(`claude/skia-followups-a0aacc`, head `a01064a25b7`) applied. Line numbers
of `distro/app_server/skia/SkiaPainter.cpp` and
`distro/app_server/drawing/AlphaMask.cpp` are those of the #4939 branch;
every other line number is `origin/main`. Findings only: no code changed,
nothing built, booted or run. The Gemini review was not read.

"Confirmed" means the path was followed to the cited lines with the trigger.
"Plausible" means the mechanism is in the code but the final step (timing,
driver behaviour, measured cost) was not proven; the row says what would
confirm it.

## Samenvatting voor de eigenaar

**Aantallen.** 26 bevindingen: 2 crash (A1-4 plausibel; A3-1 deels,
alleen boven de apparaatlimiet), 4 hangs (A1-3 en A1-5 bevestigd, A1-1 en
A3-2 plausibel), 0 geheugencorruptie, 3 verkeerd beeld, 11 traag, 6 klein.
Daarnaast vier conclusies zonder bevinding (de fix van #4936, de oorzaak van
de tweede crash, de directe verloop-weg van #4939, de R5-regels).

**Is de fix van #4936 compleet?** Ja, voor wat hij moest oplossen. Elke plek
die de compose slots, `fPendingFence` en de slotlijsten aanraakt, doet dat nu
onder `fComposeSlot`; `_PollPendingFence()` kijkt na het wachten opnieuw
onder de lock. De tweede crash (`_EndSplash`, boot 2) heeft dezelfde oorzaak:
de splash-buffers gaan als laag mee in de slotlijsten, dus de dubbele
`clear()` haalde ook hun teller te ver omlaag. Wat overblijft: op Lavapipe
wacht het leegmaken van de slots zonder tijdslimiet terwijl de admin-thread
de slot vasthoudt (A1-3), en de "leeg maken voor lezen"-haak kan een
verwijderde compositor aanroepen (A1-4).

**Waarom programma's bleven hangen bij afsluiten.** Het tekenende
blokkeerprogramma houdt tijdens één hele `DrawPicture` de leeslock van het
bureaublad en van zijn venster vast. Daarbinnen wacht de Skia-rem (#4917) op
volledige GPU-runs, op Lavapipe seconden per keer. Een venster dat sluit
heeft de schrijflock nodig; Haiku's lock laat dan ook geen nieuwe lezers meer
toe, dus alle andere vensters schuiven aan achter elkaar en achter het
blokkeerprogramma. Sinds #4910 wacht een programma dat stopt onbeperkt op
zijn vensters. Zo ontstaat een file van tientallen seconden per venster. Met
#4939 telt de rem meer tekenopdrachten mee, dus wacht het blokkeerprogramma
vaker en langer. Dat verklaart de 3 hangende programma's en de 49 vensters
in `window_stress`. Bewezen is het mechanisme in de code, niet dat het de
oorzaak van die drie was (A1-1).

**Waar de tijd op Lavapipe heen gaat.** Lavapipe is een CPU die GPU speelt.
Per afgeronde vorm (ellips, rand, tekst) doet Skia vier stappen: dekking in
een kladbeeld tekenen, dat kopiëren, het doel kopiëren, en mengen met de R5
shader. Elke kopie breekt een render pass af. Daarbij: 4x MSAA en maar 2
Lavapipe-threads standaard, de rem wacht telkens een volledige run (soms
twee) terwijl het programma stilstaat, en tekenen en uitvoeren lopen voor
één venster nooit tegelijk. Snelste winst, op volgorde: (1) de rem buiten de
bureaubladlock en met één run vooruit, (2) MSAA 1 en meer threads op
Lavapipe (meten), (3) afgeronde vormen zonder kladbeeld en zonder
doelkopie, (4) uniforme maskers zonder textuur.

**De tien belangrijkste.**

1. A1-1 Hang: rem wacht binnen de bureaubladlock, file bij sluiten.
2. A4-4 Traag: rem wacht op een volledige run, soms twee.
3. A1-3 Hang: slots leegmaken zonder limiet op Lavapipe bij wisselen van gebruiker.
4. A4-1 Traag: vier GPU-stappen en twee kopieën per afgeronde vorm.
5. A1-5 Hang: venster sluiten houdt de entry-lock vast tijdens een run.
6. A4-2 Traag: 4x MSAA standaard op Lavapipe.
7. A4-3 Traag: 2 Lavapipe-threads standaard.
8. A1-4 Crash (plausibel): drain-haak roept een verwijderde compositor aan.
9. A3-1 Eén te groot venster zet het hele bureaublad op de CPU.
10. A2-1 Verkeerd beeld (plausibel): maskercache kijkt niet naar de inhoud.

**Niet gedekt.** Niet elk `AS_*`-commando en niet elke tekenmodus is regel
voor regel met Painter vergeleken; gebied 2 en de vijandige invoer van
gebied 4 zijn steekproeven (zie "Scope and limits"). Geen enkele bevinding
is getest.

## Conclusions without a finding

- **#4936 is complete for its bug.** Every write of `slotBuffers`,
  `slotImages`, `slotSignals`, `slotInFlight` and `fPendingFence` is under
  `fComposeSlot`: `_FreeComposeSlot()` (`Compositor.cpp:2400-2415`, logs when
  not), `_DrainComposeSlots()` from `SetHidden()` (`:611-624`), the paused or
  hidden pass (`:1928-1932`), the frame (`:1985` onwards, `:2024`, `:2038`,
  `:2906`), `_DrainForRead()` (`:2460`), `CompositorShare.cpp:29`,
  `CompositorVulkan.cpp:605`, `:653`. `_PollPendingFence()` waits without the
  slot and re-checks `fPendingFence` under it before freeing (`:2278-2283`).
  Only the compose thread submits or sets `fPendingFence` true, so the
  re-check is enough.
- **Boot 2 (`_EndSplash`) has the same root cause.** The splash parts are
  layers (`CompositorAnimations.cpp:246-252`); layer buffers are pushed into
  `slotBuffers` (`Compositor.cpp:3026`, `:3071`). A slot cleared twice drops
  the splash buffers' count by one too many, and the last legal release in
  `_EndSplash()` (`CompositorAnimations.cpp:311-316`) then went below zero.
  All `_EndSplash()` callers run on the compose thread or after it ended.
- **#4939's direct gradient matches Painter for `B_OP_OVER`.** Painter's
  `blend_color_hspan_over` (`haiku/src/servers/app/drawing/Painter/
  drawing_modes/DrawingModeOver.h`) only tests `colors->a > 0` and assigns
  or blends by coverage, which is what `gradient_direct_effect()` with
  `kSrcOver` does (`SkiaPainter.cpp:191-210`, `:1531-1578`).
  `_ReadsDestination()` (`:1500-1515`) returns true for every mode but
  `B_OP_COPY` and `B_OP_OVER`, so no other mode loses its destination.
- **R5 rules in the changed code.** #4939: every new R5 block in Haiku files
  (`AlphaMask.cpp`) and in R5 files carries an MIT SPDX snippet; the new
  test and scripts have MIT headers; no string patch, no device value, no
  user-visible text. Nothing found.

## Area 1: crashes, memory and threads

| id | severity | file:line | trigger | what happens | proposed fix | status | origin |
|----|----------|-----------|---------|--------------|--------------|--------|--------|
| A1-1 | hang | `distro/desktop/src/servers/app/ServerWindow.cpp:2698`, `:3401-3423`, `:4484-4497`; `distro/app_server/skia/SkiaDrawingEngine.cpp:245-266`, `:458-480`; `haiku/src/system/libroot/os/locks/rw_lock.cpp:121`, `:180`; `distro/rest/src/servers/app/ServerApp.cpp:300-335`; #4939 `SkiaPainter.cpp:1401-1407`, `:1570-1572` | A program plays a long `BPicture` (the `app_quit_stress` blocker) while other programs close windows. | `AS_VIEW_DRAW_PICTURE` runs as one message with the Desktop read lock and the window's parallel access held. Inside, every op over `PendingLimit()` calls `_WaitForPending()`, which waits for whole GPU runs (seconds on Lavapipe) with both locks held. A closing window's `~ServerWindow` asks `LockAllWindows()`; Haiku's `rw_lock` counts the waiting writer and refuses every new reader, so every other window and the Desktop thread queue behind it. The queue is FIFO: the blocker's next picture can enter between two writers, so N closing windows wait about N pictures. Since #4910 `~ServerApp` waits for its windows without a limit, so the client team stays. #4939 counts the direct draws too, so the blocker waits more often, and its pictures got longer (CHANGELOG of #4939: 23 windows over 3 s, 3 teams hung 300 s). | Never wait for the GPU with a Desktop lock held. Move the throttle wait out of `Draw::~Draw()`: set a flag, and wait in `ServerWindow::_MessageLooper()` after `UnlockSingleWindow()` (between messages, no lock). Inside one picture, cap the memory with a run request instead of a wait (`Wake()` only). Keep the #4910 wait but log the holder. | plausible: the lock path and the waits are confirmed; that this convoy is what hung the 3 teams is not. Confirm with the thread list of a hung team and app_server (`ps -a`, `threads` in the debugger): the closing `ServerWindow` in `rw_lock_write_lock`, the blocker in `SkiaGpu::Finish`. | R5 (wait inside the lock, #4917; unbounded app wait, #4910); lock design Haiku |
| A1-2 | minor | `distro/app_server/skia/SkiaGpu.cpp:1842-1848`, `:1745-1757` | Many draws over the limit, runs that end while nobody waits. | `_ReleaseWaiters()` releases `fWaiters` counts on `fDoneSem` at every run end, also for waiters that already left on a timeout. The count grows; a later `Finish()` takes those counts at once and spins through its loop until they are gone. | Use a condition variable, or release only for waiters still blocked (count them under a lock). | confirmed (counting); cost not measured | R5 |
| A1-3 | hang | `distro/app_server/Compositor.cpp:611-624`, `:2353-2390` (`:2371`), `:2424-2448`, `:2454-2464` | Desktop switch (Sign in, log out, fast user switching) on Lavapipe while a long compose or a long Skia run is in flight. | `SetHidden(true)` runs on the admin thread (`AppServer::_HandleAdminRequest` -> `Desktop::Deactivate`), holds `fComposeSlot` and calls `_DrainComposeSlots()`. `_WaitComposeSlot()` only gives up after `kFenceLimit` when `!fOnLavapipe`; on Lavapipe it loops until the fence signals. The compose fence waits for the Skia semaphores of the runs (2048-op pictures took 25-49 s). The switch, the admin request and every screen read through `_DrainForRead()` wait that long; with a lost Lavapipe device that never reports an error they wait forever. | Do not wait in `SetHidden()`: move the slot's lists to a retire list that the compose thread frees when the fence signals, as `_PollPendingFence()` does. Or a bounded wait on Lavapipe too, then `KeepImageMemory()` as on RADV. | confirmed (no limit on Lavapipe); duration not measured | R5 (#4771, #4936) |
| A1-4 | crash | `distro/app_server/AccelerantHWInterface.cpp:1509-1514`, `AccelerantHWInterface.h:113-120`, `distro/app_server/Compositor.cpp:905-916` | A screen read (`FrontBuffer()`, cursor, screenshot) on one thread while the desktop's compositor is deleted (log out, the CPU mode). | `_DrainCompose()` loads the hook and the cookie without a lock and calls the hook. `~Compositor` clears them under `fComposeSlot`, which the reader does not hold, and then deletes the object. A reader that loaded both before the clear calls `_DrainForRead()` on freed memory (`atomic_get(&self->fAsyncInFlight)`, `BAutolock _(self->fComposeSlot)`). | Call the hook under a lock the destructor also takes (a small `BLocker` in `AccelerantHWInterface` around the load and the call, taken by `SetComposeDrain()`), or keep the compositor referenced while the hook runs. | plausible: the window is a few instructions wide; confirm with a stress of `screenshot` during log out, or by review agreement | R5 (6 Dec, `SetComposeDrain(NULL, NULL)` in `~Compositor`) |
| A1-5 | hang | `distro/desktop/src/servers/app/Window.cpp:230-237`; `distro/app_server/skia/SkiaDrawingEngine.cpp:335-345`; `distro/app_server/skia/SkiaGpu.cpp:1307-1330`, `:1353-1720` (`:1489`, `:1683`, `:1708`); `distro/app_server/Compositor.cpp:2003` | A window closes while a Skia run is between its snap and its fence wait (insert, submit, `Drawn()`, pipeline sync). | `~Window` holds `fEntryLock` (`LockEntries()`) while it deletes the engine; `~SkiaDrawingEngine` calls `RemoveTarget()`, which waits for `SkiaGpu::fLock`. `RunWork()` holds `fLock` through `insertRecording()` of every target (CPU work on Lavapipe), the submit, every `Drawn()` (which takes each window's parallel-access read lock) and `syncPipelineData()`. The compose thread takes `fEntryLock` in every frame while it holds `fComposeSlot` (`:1985`, `:2003`), so no frame composes, and `SetHidden()` and `_DrainForRead()` wait for the slot. No cycle found, so it ends, but every window close during a run freezes the screen for that part of the run. | Let `RemoveTarget()` not wait: mark the target dead under a small lock of its own and let `RunWork()` drop it; or delete the engine before `LockEntries()` and only unbind under it. | confirmed (lock chain); length of the stall not measured | R5 |
| A1-6 | minor | `distro/app_server/Compositor.cpp:3015-3030`, `:2380-2386` | RADV with direct scanout after a slot whose fence timed out in `_WaitComposeSlot()`. | The failed wait sets `slotInFlight[slot] = false` but leaves `slotSignals[slot]`, `slotBuffers[slot]` and `slotImages[slot]`. The next async frame on that slot swaps the old signals into the local `signals` and returns: those semaphores are never given back to `SkiaGpu`. The buffers are only released at the next clear, while the GPU may still use them (no `KeepImageMemory()` on that path when the reason is "device lost"). | On a failed wait, keep the lists and `KeepImageMemory()` for any reason; in the async path, return the swapped-out signals with `ReturnSignals()` only after their fence. | plausible (needs a fence timeout on RADV) | R5 |
| A1-7 | minor | `distro/app_server/skia/SkiaGpu.cpp:1699-1702` | One failed insert or submit. | The items go to `sLeftovers` for good, with their `BReference<SkiaImage>`, surfaces and recordings: window images and Graphite memory stay until app_server ends. Only once per session, because the GPU drawing then goes off. | Free `sLeftovers` in `DestroyContext()` after the context is gone. | confirmed | R5 |

## Area 2: drawing matches Painter

| id | severity | file:line | trigger | what happens | proposed fix | status | origin |
|----|----------|-----------|---------|--------------|--------------|--------|--------|
| A2-1 | wrong picture | #4939 `distro/app_server/skia/SkiaPainter.cpp:1589-1650` (`:1598-1605`) | A view's clipping mask (`ClipToPicture`, `BeginLayer`) is regenerated in the same `AlphaMask` object with the same bitmap size, e.g. after a scroll or a new canvas geometry. | The cache key is the mask's address, its bitmap size, outside opacity, inversion, clipping and the pattern origin, not its contents or a generation. The old mask shader is reused: the drawing is clipped by the old shape. | Add a generation counter to `AlphaMask` (bumped in `_Generate()` and `SetCanvasGeometry()`) and key the cache on it. | plausible: confirm that `SetCanvasGeometry()` re-runs `_Generate()` on the same object for a scroll, then draw a clipped view and scroll it | R5 |
| A2-2 | wrong picture | #4939 `distro/app_server/skia/SkiaPainter.cpp:697-733`, `:735-773` | A program draws a client `BBitmap` over 16 MiB (e.g. 2200 by 2000 B_RGBA32) after changing bytes between the 64 sampled words. | The cached texture is shown again for up to 31 draws, until the full hash every 32 lookups. Painter always shows the current bytes. | Hash in full up to a higher limit, or hash the changed rows a program reports (`BBitmap::ImportBits` paths), or a dirty flag set by app_server's own writes plus a full hash every few draws. | confirmed (by design, documented in the comment) | R5 |
| A2-3 | wrong picture | `distro/app_server/skia/SkiaDrawingEngine.cpp:545-555`, `distro/app_server/skia/SkiaGpu.cpp:1371-1378` | A window whose image cannot be made (see A3-1). | Until the next run turns the GPU drawing off, that window "draws nothing" (comment at `:551`); its buffer keeps the old image. Short, but visible as a stale window. | Same fix as A3-1. | confirmed | R5 |

## Area 3: GPU path and fallback

| id | severity | file:line | trigger | what happens | proposed fix | status | origin |
|----|----------|-----------|---------|--------------|--------------|--------|--------|
| A3-1 | crash / slow | `distro/app_server/skia/SkiaGpu.cpp:1099-1135`; `distro/app_server/skia/SkiaPainter.cpp:390-402`; `distro/app_server/skia/SkiaDrawingEngine.cpp:545-555` | A program makes a window larger than the device's `maxImageDimension2D` (16384 on RADV and Lavapipe), or one whose image does not fit in memory. | `NewImage()` passes the size to `vkCreateImage()` without a limit check: an extent over the limit is invalid usage, undefined in the driver (no validation layer). When it fails cleanly, `ReportFailure("window image")` stops the GPU drawing of the whole desktop for the session (decision 8), so one program can put every window on the CPU. | Check the size against `VkPhysicalDeviceLimits` before `vkCreateImage()`. For one window that cannot get an image, draw that window with Painter into its own buffer instead of turning the desktop off, or refuse the size in the compositor's buffer allocation. | confirmed (no check, desktop-wide fallback); driver behaviour over the limit plausible | R5 |
| A3-2 | hang | `distro/app_server/skia/SkiaGpu.cpp:1396-1404`, `:1621-1629` | A GPU that stops without reporting a lost device (a hang the kernel does not reset), with a read-back or a `Finish()` waiter. | The draw thread loops on `vkWaitForFences` with 1 s slices until `fAbandoned`, which only `Abandon()` sets, which needs the compositor to see a lost device. The compose fence has a 15 s limit on RADV, so the compositor turns off after that; on Lavapipe it never does. Every program that draws over the limit waits 5 s per `_WaitForPending()` meanwhile. | A total limit on the run fence wait (as `kFenceLimit`), then `ReportFailure("fence timeout")`. | plausible (needs a silent GPU hang) | R5 |
| A3-3 | minor | `distro/app_server/Compositor.cpp:1830-1847` (`:1838`) | A lost device while Skia draws. | No restart after a reset when `fSkia != NULL` (decision 8): every RADV reset puts the session on the CPU, also a reset another client caused (stick 72). Known decision, listed because the brief asks what is left behind: nothing is retried later in the session. | Step 6 of the ladder (documented as open). | confirmed | R5 |

## Area 4: speed and safety

### Where the time goes on Lavapipe

The blocker picture is full-window `FillRect` with a linear gradient plus
thick `StrokeEllipse`. After #4939 the gradient is one direct draw. The
ellipse still goes through `_DrawCoverage()` and `_Composite()`. Lavapipe
runs every GPU step on the CPU, with Mesa's tiling, so work per render pass
and per copy is paid in CPU time and memory bandwidth.

| id | severity | file:line | trigger | what happens | proposed fix | status | origin |
|----|----------|-----------|---------|--------------|--------------|--------|--------|
| A4-1 | slow | #4939 `distro/app_server/skia/SkiaPainter.cpp:1859-1897`, `:1348-1420` | Any antialiased shape, stroke or bitmap with a transform that is not a direct draw: an ellipse, a thick line, a round rect on a glass window, linear-light edges. | Four GPU steps per op: clear and draw the coverage in the window-sized scratch surface, `makeImageSnapshot()` of it (a copy), `makeImageSnapshot()` of the destination (a copy), the R5 shader pass. Each snapshot of a surface with pending draws ends Graphite's render pass on it, so op N+1 starts a new pass on both surfaces: per op two passes with load and store, two copies, and a pipeline with three child images. | (1) Analytic coverage in the R5 shader for rects, ovals, round rects and thick lines (signed distance), no scratch. (2) Read the destination as an input attachment: window images already have `VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT` (`SkiaGpu.cpp:1104-1108`); Graphite's dst-read strategy can use it instead of a copy. (3) Extend the direct draw (as `_DirectColor`, `_DirectGradient`) to strokes on opaque targets. | confirmed (op structure); the cost per pass on Lavapipe is plausible: confirm with `gpu_debug` (`kCountComposite`, `kTimeInsert`, `kTimeFenceWait`) per picture | R5 |
| A4-2 | slow | `distro/app_server/Compositor.cpp:508-509`; `distro/app_server/skia/SkiaGpu.cpp:985-986` | Default settings on Lavapipe. | `gpu_lavapipe_msaa` unset means 4: Graphite draws paths into 4x multisampled targets and resolves them, four times the fragment work and memory on a CPU. | Measure the blocker with `gpu_lavapipe_msaa 1`; if the picture matches (the coverage is still antialiased by Skia's analytic paths), make 1 the Lavapipe default. | confirmed (default); gain not measured | R5 |
| A4-3 | slow | `distro/app_server/Compositor.cpp:391-399` | Default settings on Lavapipe, QEMU with 4 or 12 CPUs. | `LP_NUM_THREADS` is set to 2 when the setting is absent, so llvmpipe rasterises with two threads whatever the machine has. | Measure 0 (Mesa's own count) and the CPU count minus one; pick the default from that. | confirmed (default); gain not measured | R5 |
| A4-4 | slow | `distro/app_server/skia/SkiaDrawingEngine.cpp:434-480`; `distro/app_server/skia/SkiaGpu.cpp:1361`, `:1437`, `:1723-1727`, `:1731-1765` | A window draws more than `PendingLimit()` (64 MB minimum, about 25 full-window ops of 1000 by 650) before a run. | `_WaitForPending()` calls `Finish()`, which takes a new ticket. A run covers only the ticket it read at its start (`:1361`), so when a run is already going the wait lasts the rest of that run plus one whole new run. On Lavapipe `RunWork()` waits for its own fence before it delivers (`waitNow = fOnCpu`), so the drawing thread records nothing while Lavapipe renders: recording and rendering never overlap for that window. With waiters, `holds` is false (`:1437`) and the run takes every window's work, so the blocker's wait also pays for everybody else's drawing. | Wait only for the run that took this target's previous snap (keep the ticket of the last snap in the target), so one run can be in flight while the program records the next part. And see A1-1: never with a Desktop lock held. | confirmed (logic); the share of the 24.9 s is not measured | R5 (#4917) |
| A4-5 | slow | #4939 `distro/app_server/skia/SkiaPainter.cpp:1401-1407`, `:1567-1572`, `:1714-1736`; #4939 `CHANGELOG.md` runs 2 and 3 | Different mixes of draws between builds and runs. | What counts toward the throttle changed three times (#4917: copies only; #4939 run 2: every direct draw; run 3: draws that used to copy plus direct gradients, not one-colour fills). The number of waits per picture, and so the blocker time (9.8 s, 24.9 s), follows that rule and the other windows' load (A4-4), not the work itself. | Count the real cost: bytes Graphite will allocate (copies, uploads, MSAA targets) for memory, and a separate op or pixel budget per run for latency; report both in `gpu_debug`. | plausible: the variance is explained by the counting rule only on paper; confirm with two runs on one build with `gpu_debug` | R5 (#4917, #4939) |
| A4-6 | slow | `distro/app_server/skia/SkiaGpu.cpp:1275-1296`, `:1299-1330`; `distro/app_server/skia/SkiaPainter.cpp:265-283`, `:311-327`; `distro/desktop/src/servers/app/Window.cpp:230-237` | `window_stress` (open and close windows) while another program draws on Lavapipe. | Every new window's target calls `NewRecorder()` and `AddTarget()`, every closed one `RemoveTarget()` and `DeleteRecorder()`; all four wait for `SkiaGpu::fLock`, which `RunWork()` holds through snap, insert, submit and `Drawn()` of all windows (only the fence wait drops it). Closing also holds `fEntryLock` (A1-5) and the Desktop write lock queue of A1-1. A window opened or closed per run, with runs of seconds, gives tens of windows per 120 s; 4 Dec had shorter runs. | Short lock for the target list only; snap under it, then insert and submit without it. Plus A1-1 and A1-5. | plausible: confirm with the threads of `window_stress` during the test (waiting in `SkiaGpu::NewRecorder` or `rw_lock_write_lock`) | R5 |
| A4-7 | slow | #4939 `distro/app_server/skia/SkiaPainter.cpp:1589-1650` | Drawing inside `BeginLayer()` with an opacity (a `UniformAlphaMask`), or under any mask, with bounds that change from op to op. | For each op whose bounds are not inside the cached bounds, a CPU image of width by height is filled row by row through `combine_hspan()` twice and uploaded. A uniform mask has one value everywhere. | A uniform mask is a shader uniform, not a texture; for a real mask, cache the whole mask once per generation (A2-1) and sample it with an offset. | confirmed | R5 |
| A4-8 | slow | #4939 `distro/app_server/skia/SkiaPainter.cpp:735-773`, `:697-730` | `DrawBitmap` of a client bitmap up to 16 MiB, e.g. a video or a browser page every frame. | Every lookup hashes all its bytes on the CPU (up to 16 MB per draw), also when the texture is then reused. | Keep the sample for large bitmaps and trust app_server's own write paths; or hash on a worker while the previous texture is drawn. | confirmed | R5 |
| A4-9 | slow | `distro/app_server/skia/SkiaGpu.cpp:928-945`, `:1281`, `:1723-1727`; #4939 `distro/app_server/skia/SkiaPainter.cpp:890-925` | Several windows drawing on Lavapipe (the 6 Dec runs: app_server 1417-1438 MB, 1166 MB before). | Memory that scales with windows: each target has its own Recorder with `fGpuBudgetInBytes = fRecorderBudget`, its own window-sized scratch surface (and an LCD one for subpixel text), may hold up to `PendingLimit()` (at least 64 MB) of pending GPU images before it waits, and 4x MSAA targets for paths (A4-2). Two compose slots keep the window buffers of the last frames. Which of these grew between 4 and 6 Dec is not known; flat memory means a bound, not a leak. | Count it: log per target the recorder's `currentBudgetedBytes()`, the scratch sizes and the pending bytes in `gpu_debug`; lower `PendingLimit()` on Lavapipe; one shared scratch per Recorder size class. | plausible (candidates only) | R5 |
| A4-10 | slow | `distro/app_server/Compositor.cpp:2467-3080` (`asyncScanout` at `:3013-3015`) | Lavapipe. | The async (two frames in flight) path is off on Lavapipe; every compose waits up to `kFenceSlice` for its fence and then polls each period. With runs of seconds a frame waits on the semaphores of the newest run, so the screen updates once per run. Expected, listed because it is where the screen time goes. | None needed beyond A4-1 to A4-4. | confirmed | R5 |
| A4-11 | slow | `distro/desktop/src/servers/app/ServerWindow.cpp:4540-4547` | One drawing message that runs long (a picture, `DrawBitmap` of a large bitmap with a wait). | The 70-messages-or-10-ms rule that lets writers in only applies between messages; one picture holds the Desktop read lock for its whole length (Painter 7.4 s, Skia 24.9 s for 2048 ops). Haiku has the same, but Skia makes the message 3 to 5 times longer. | Covered by A1-1: no GPU wait inside the lock. Optionally let `ServerPicture::Play()` yield the read lock every N ops when a writer waits. | confirmed | Haiku (made worse by R5) |

### Values from programs (safety)

| id | severity | file:line | trigger | what happens | proposed fix | status | origin |
|----|----------|-----------|---------|--------------|--------------|--------|--------|
| A4-12 | minor | `distro/app_server/skia/SkiaGpu.cpp:1099-1102` | A window or offscreen bitmap size from a program. | Only `<= 0` is refused; see A3-1 for the size over the device limit. | See A3-1. | confirmed | R5 |
| A4-13 | minor | #4939 `distro/app_server/skia/SkiaPainter.cpp:1611-1615` | A masked draw with large bounds. | `new uint8[width * 2]` and an `SkBitmap` of width by height: both are bounded by the window's surface (bounds are intersected with it before), so no overflow; with a 16384-wide surface the row buffer is 32 KB. No finding beyond A4-7's cost. | None. | confirmed | R5 |

## Scope and limits

- Read in full: the compose loop, `_PollPendingFence()`, `_WaitComposeSlot()`,
  `_FreeComposeSlot()`, `_DrainComposeSlots()`, `_DrainForRead()`, the
  async and sync submit paths of `_Compose()`, `SetHidden()`,
  `~Compositor` (first part), `ClippingChanged()` buffer part,
  `_RestartAfterReset()` and `_TurnOff()` (window part), `AddWindow()`,
  `RemoveWindow()`, `SkiaGpu.h`, `SkiaGpu::RunWork()`, `Finish()`,
  `Abandon()`, `Shutdown()`, target add and remove, `SkiaTarget` lifetime,
  `SetSurface()`, `Snap()`, the texture cache, `SkiaDrawingEngine::Draw`,
  the throttle, `FrameBufferChanged()`, `ReleaseBuffer()`, the whole #4939
  diff, `~ServerWindow`, the `ServerWindow` message loop, `~ServerApp`'s
  window wait, Haiku's userland `rw_lock`.
- Sampled, not complete: area 2. Only the paths #4939 touches, the direct
  colour and gradient rules, the mask shader and the texture cache were
  compared with Painter. Not compared: every `B_OP_*` with every alpha mode,
  line patterns and pen sizes, `BPicture` nesting with state, every colour
  space and `B_FILTER_BITMAP_BILINEAR`, tiling, overlays, text and subpixel
  text (`SkiaText.cpp`), `SetTransform` beyond the identity checks.
- Not covered: multi-monitor and hot-plug, glass, shadows and blur
  (`CompositorEffects.cpp`), swapchain resize and present
  (`CompositorVulkan.cpp` beyond the slot locks), shared images
  (`CompositorShare.cpp` beyond its lock), `SkiaOffscreen.cpp`, the GPU
  self-tests, the libbe side, and the hostile-input checks added on 3 and
  4 Dec (`3bf6b1f63d7`, `b328c8d3fca`, `349167d53c4`), which were not
  re-read.
- Nothing here was built, booted or measured. Every "gain" is a proposal
  to measure.
