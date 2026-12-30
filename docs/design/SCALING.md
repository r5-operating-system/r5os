<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# Scaling (design, 12 Dec 2026)

R5's own design for display scaling (HiDPI, fractional, per monitor). The owner chose it on 12 Dec 2026, in nine questions (V1 to V9 below). It is not a port of RenkuOS/Source #1228. That draft takes the font-size route, and the research on it is in the git-ignored `generated/RENKU-1228-SCALING.md`. This design follows "Scaling later" in `docs/APP-SERVER-GPU-DRAWING.md` (15 Nov 2026), which kept a scale factor open in Skia and the compositor for this work.

Each phase below gets a brief of its own. All five are built (24 and 25 Dec 2026); how they work is in the parts "Phase … as built" at the end, and for phase 5, how a program deals with a larger desktop, in `CHANGELOG.md` (25 Dec 2026).

Mockup: `docs/design/scaling-mockup/display-scale.html`. It shows the Display page with the Scale menu open in two states: frosted glass with a GPU, and the plain theme panel without one.

## The model in one paragraph

Programs keep thinking in the same units as today. A window of 400 by 300 stays 400 by 300 for the program, `BScreen::Frame()` reports the screen in those units, and a font of 12 is still 12. app_server draws each window at the scale of its screen. The canvas gets one outer matrix (the factor already reserved in `SkiaDrawingEngine::SetScale()` / `SkiaPainter::SetScale()`), and the window image is allocated in real pixels. Text is rasterised by `SkFont` at its real size, and lines, shapes, gradients and the program's vector drawing go through the same matrix. All of that is sharp at any scale, with no change to the program. Only a bitmap that a program made itself at a fixed pixel size is enlarged: exactly (nearest) at 200 % and 300 %, filtered (bilinear) at 125, 150, 175 and 250 %. R5's own libraries render their icons at the real size, so those stay sharp too. This works because Haiku programs send drawing commands to app_server, not finished pictures. As a result, an old Haiku program stays sharper under this model than an old program on Windows or macOS.

## How Windows and macOS do it

| | Windows 10/11 | macOS | R5 (this design) |
|---|---|---|---|
| Units a program sees | Pixels. A DPI-aware program reads the DPI (`GetDpiForWindow()`) and scales itself; per-monitor-v2 programs get `WM_DPICHANGED` | Points. The system multiplies by the backing scale (1 or 2, rarely 3); a program reads `backingScaleFactor` only for its own bitmaps | Like macOS: logical units; a program reads the scale (`r5_` call) only for its own bitmaps |
| Old programs | Not DPI-aware → drawn at 100 % and stretched as a bitmap: blurry text. "System (Enhanced)" GDI scaling sharpens some GDI text | Non-Retina programs drawn at 1× and pixel-doubled: blocky but not blurry | Drawn through app_server at the real size: sharp text and shapes. Only their own fixed-size bitmaps are enlarged (mix filter) |
| Steps | 100, 125, 150, 175, 200 %, … (custom 100–500 %) | No percentages: "Looks like" resolutions (Larger text ↔ More space), rendered at 2× and downsampled to the panel | 100, 125, 150, 175, 200, 250, 300 %, drawn directly at that factor. No 2×-and-downsample, which would cost Lavapipe far too much |
| Per monitor | Yes (since 8.1) | Yes | Yes (phase 4). A window takes the scale of the screen that holds most of it, as on both |
| Where | Settings › System › Display › Scale | System Settings › Displays | Settings › System › Display, Scale row of the selected screen |
| Default | Recommended value from the panel's size and resolution | Default "Looks like" per panel | Recommended value from the monitor's size (EDID) and mode, set on first start and for a new monitor |
| Applied | At once (some old programs need a sign-out) | At once | At once; Revert and Defaults as on every page |

## Decisions (owner, 12 Dec 2026)

| # | Question | Choice | Matches |
|---|---|---|---|
| V1 | How programs get larger | app_server draws larger (logical units, Skia factor), not the font-size route and not a compositor stretch | macOS model |
| V2 | One scale or per screen | Per screen, with one scale for everything as the first step | Both |
| V3 | Page | Display, in the box of the selected screen. **The Scale row is not locked**: it is a personal setting, stored per person and per screen | Windows |
| V4 | Control | A menu of steps 100, 125, 150, 175, 200, 250, 300 %, the recommended one marked "(recommended)", applied at once | Windows |
| V5 | Developer call | `r5_` C calls in libr5ui, not in libbe | (`AGENTS.md`) |
| V6 | Safe mode | Always 100 %. Painter cannot scale sharply; the font size remains the way to get larger text there | – |
| V7 | Program bitmaps | Mix: nearest at 200 % and 300 %, bilinear at the other steps | macOS at 2×, Windows in between |
| V8 | Default | The recommended scale, automatically, on first start and for a monitor not seen before; a screen set before keeps its choice | Both |
| V9 | After the comparison with Windows and macOS | Keep V1 to V8 | – |

## Decisions for phase 2 (owner, 24 Dec 2026)

| Question | Choice |
|---|---|
| More than one screen, before phase 4 | One scale for all of them. Every screen shows the same value and the hint line says "on all screens" |
| When the recommended scale comes by itself (V8) | After phase 3 and a stick. Until then everyone starts at 100 %, and the menu only marks the recommended step |
| Which steps a screen offers | Those with room for the smallest Settings window (910 by 560). 1280x800 goes to 125 %, 1920x1080 to 175 % |
| The recommended step on a laptop | The nearest step, as on every screen. Not one step more: what is closer already looks larger. On 25 Dec the owner chose smaller steps for every screen, see "The recommended step" |
| The sentence in `AGENTS.md` | Approved as written there, with the same meaning in `docs/SETTINGS.md` |

## The page (Settings › System › Display)

This is the page with a scale per screen (phase 4). What phase 2 has is in "Phase 2 as built".

- In the "Screen N – name" box the rows are Resolution, Refresh rate, **Scale**, Rotation, then Main screen and Apply. Under Scale is one hint line: "Makes text, apps and the desktop larger on this screen. Changes right away."
- Scale is a `BMenuField` with the seven steps. The step R5 recommends for that screen carries "(recommended)".
- The lock does not cover Scale. With the lock closed, the other rows and Workspaces are grey and Scale stays active. The page is still marked as locked in the list. `AGENTS.md` ("Display is a page under System. It stays gray until an administrator opens the lock") and `docs/SETTINGS.md` need one added sentence for this exception. That edit goes with phase 2, after the owner's OK on the text.
- Each screen tile in the arrangement (`BScreenArrangement`) shows its scale under its name, as an additive tile caption.
- A choice applies at once, without Apply and without the 12-second "keep this?" question. Revert puts back every screen's scale from when the page was opened. Defaults puts back the recommended scale of each screen.
- In Safe mode the menu is grey and reads "100 %", with the hint "Safe mode always draws at 100 %."
- With one screen the menu stays. Only the multi-screen rows go away, as today.
- Glass: the page is part of the Settings window, which follows `set_window_glass()` (`docs/r5book/appearance-effects.html`). Without a GPU it is the plain theme panel. The mockup shows both.
- The page fits 1030 by 610 at font 12 without a scrollbar.

## Developer calls (libr5ui, `R5UI.h`, added at the end, described in `docs/LIBR5.md` in the same change)

Quiet calls, C functions with the `r5_` prefix, like `find_directory()`:

- `status_t r5_screen_scale(screen_id id, float* scale)`: the scale of a screen (1.0 in Safe mode).
- `status_t r5_window_scale(const BWindow* window, float* scale)`: the scale the window is drawn at now (the screen holding most of it).
- `status_t r5_screen_recommended_scale(screen_id id, float* scale)`: the recommended step for the screen's size and mode.
- `status_t r5_set_screen_scale(screen_id id, float scale)`: only Settings calls it (as with `set_window_effects()`); the value is stored for the signed-in person and that monitor key.

A window learns about a change through Haiku's existing `B_SCREEN_CHANGED`, which carries an added `float "r5:scale"` field. This change is additive: the existing fields stay. Most programs never need any of this. A program uses it only when it renders its own bitmaps and wants them sharp: render at `size * scale` and draw the bitmap into the logical rectangle, which is 1:1 in real pixels. Icons need nothing: they have a sharp picture (phase 3).

Phase 2 added two calls that this list did not have, `r5_screen_scale_steps()` and `r5_screen_chosen_scale()`. The final list is in `docs/LIBR5.md`, "Display scale". They are not in libbe, and `BScreen`/`BWindow` do not change.

## Phases

Each phase ends in its own PR, build, QEMU check and, for phase 1 and phase 4, a stick.

### Phase 1: one scale in app_server (no setting yet; a debug setting turns it on)

- `SkiaDrawingEngine` / `SkiaPainter`: use the reserved factor as the outer matrix. Text at the real `SkFont` size. Alignment helpers round in real pixels. Bitmap filter per V7.
- Window image and buffer in real pixels (frame × factor). The compositor composes them 1:1 on the screen.
- Coordinates: input_server delivers real pixels, and app_server converts them to logical units before hit-testing and messages. `BScreen::Frame()`, window frames, `BView::ConvertToScreen()` and the Deskbar position are in logical units. The screen mode on the Display page stays in real pixels.
- Decorators (`R5Decorator`, `R5ModernDecorator`, Haiku's) draw through the same engine and need no change. Their sizes stay `font size / 12` in logical units.
- Shadow and frosted glass (`Compositor.cpp`, `CompositorEffects.cpp`): blur radius, shadow size, offset and corner radii × the factor.
- Cursors (`CursorManager`): the system cursors at the real size. Vector or 2× sources are chosen in the brief. A program's own cursor bitmap is enlarged with the V7 filter.
- Safe mode (Painter): the factor is always 1.
- `BWindowScreen` keeps the whole screen in real pixels. `BDirectWindow` gets a factor of 1 and is composed enlarged (V7 filter). Both are checked in the brief.
- Lavapipe: the same path. The cost of more pixels is measured, not tuned (`docs/APP-SERVER-GPU-DRAWING.md`).
- The compare set's `--scale <f>` (reserved in M12) checks Skia at 1.25, 1.5 and 2 against Painter under a `BAffineTransform`. It is a list to read, not a pass line ("The compare set at a scale", below).

### Phase 2: the setting and the calls

- The `r5_` calls in libr5ui (above), `docs/LIBR5.md` and R5Book (a "Scaling" section under Appearance).
- Storage: per person and per monitor key (`r5_monitor_key.h`; `screen-<id>` without monitor information). The value is applied at sign-in and on a person switch (Login / `r5-desktop`). It is not a system file and needs no administrator.
- The recommended scale: from the monitor's physical size (`BScreen::GetMonitorInfo()`, EDID) and the mode. The one of the seven steps that comes nearest to 123 logical pixels per inch (owner, 25 Dec 2026; it was 96). A laptop panel follows the same rule (owner, 24 Dec 2026). The table is in "Phase 2 as built".
- First start and a new monitor get the recommended step (V8).
- Which steps Settings offers for a screen: a step that leaves too few units is not offered. 200 % on 1280x800 leaves 640x400 units: the Deskbar menu has too little height, and "All apps" lies over the name in the account strip (seen in QEMU, 24 Dec 2026). The smallest size in units is set in the phase 2 brief.
- Settings › Display: the Scale row, the tile caption, the lock exception, Revert and Defaults. The `AGENTS.md` and `docs/SETTINGS.md` sentences, after the owner's OK.

### Phase 3: sharp pictures in R5's own code

- An icon keeps its size and gets a second picture with more pixels, which app_server draws on a scaled desktop. `BIconUtils::GetVectorIcon()` and `libr5icons` make it, so `r5_draw_bitmap_1to1()` and `BIconView` need no change. R5's programs make their icons again on `B_SCREEN_CHANGED` (`docs/ICONS.md`, rule 4, gets the scale beside the font). The first text here was another way; "Phase 3 as built" says why it changed.
- Tracker, Deskbar, Settings home cards, libr5ui (`BCard`, `BPageHeader`, `BScreenArrangement`), Sign in, the installer, Writan and Aomi (Servo's device pixel ratio) are each checked at 125, 150 and 200 %. A fixed pixel size in R5 code is a finding: it becomes logical, or is rendered at the real size.
- The Settings window numbers (1030×610, list 200, card 280) are logical units and grow by themselves. No change to `AGENTS.md`.

### Phase 4: a scale per screen

- One factor per screen. A window takes the factor of the screen that holds most of its area. While it is dragged it keeps its factor, and on release it switches and is redrawn. The part of a window that hangs over a screen with another factor is resampled by the compositor (V7 filter).
- The arrangement of screens is shown in logical units, so screens of different scales line up by their logical edges. (The first text said the stored `multi_screen_place` is in units too. It stays in pixels; "Phase 4 as built" says why.)
- The mouse crossing between screens of different scales: the position is mapped through logical units, so the pointer does not jump.

### Phase 5: checks and documentation

- QEMU at 100, 125, 150, 200 and 300 % for the shipped programs. The results go into `CHANGELOG.md`.
- A stick boot on the release-supported GPU and on the second AMD64 machine (Intel graphics), plus one boot without a GPU (Lavapipe).
- What's new (user language), R5Book, `docs/LOOK.md` ("Radius follows UI scale / font size" becomes concrete).

## Inventory: piece → what exists today → what is missing

| Piece | Today | Missing (phase) |
|---|---|---|
| Fonts, `be_plain_font`, `ServerFont` | Font size per person (Fonts page); Skia rasterises at any size | Nothing for programs. Text at the real size under the factor (1) |
| `BControlLook`, `R5ControlLook`, `R5ModernControlLook` | Sizes from `be_plain_font` (size / 12), drawn through app_server | Nothing: scaled by the engine (1) |
| `R5Decorator`, `R5ModernDecorator` | `Font().Size() / 12` | Nothing: drawn by the engine (1) |
| Icons, `libr5icons`, `BIconView`, `r5_draw_bitmap_1to1()` | Vector icons rendered at the asked size; redraw on `B_FONTS_UPDATED` | Done (3): a sharp picture beside the bitmap, made again on a scale change |
| `BBitmap`, `BIconUtils`, `BIcon` | One picture, in memory the program shares with app_server | Done (3): a sharp picture beside it, compared at each drawing |
| Caches of icons (Tracker, Deskbar, libr5ui) | Per size | Done (3): also per scale |
| Aomi (Servo) | `r5_servo_set_scale()` with the font size | Done (3): times the scale, sizes and places in pixels |
| Cursors (`CursorManager`) | Fixed small bitmaps | Cursors at the real size (1) |
| libr5ui classes | Sizes from the font | Done (2, 3): scale caption on screen tiles, copies keep the sharp picture |
| Settings window 1030×610, list 200, card 280 | Fixed numbers in `SettingsWindow.cpp` | Nothing: logical units (3, check only) |
| Shadow and frosted glass | Pixel sizes in `Compositor.cpp`, `CompositorEffects.cpp` | × factor per screen (1) |
| Compositor | Composes window buffers 1:1 | Done (1, 4): buffers in real pixels, frames in logical units; a part of a window on a screen with another scale is a layer of its own |
| Skia GPU and CPU raster | `SetScale()` reserved, always 1 | Use the factor, real-pixel alignment, V7 filter (1) |
| Lavapipe | Same path | Measure only (1, 5) |
| Safe mode (Painter) | Cannot scale sharply | Factor fixed at 1 (1) |
| Multi-monitor | Display Core, monitor key, `GetMonitorInfo()` | Done (4): `VirtualScreen` has a scale and a logical frame per screen, `r5_move_pointer()` in input_server, `R5ScreenPlaces.h` for app_server and Display |
| Setting | None. `docs/SETTINGS.md` names an unbuilt "Scale" | Display page Scale row, per person and screen, outside the lock (2) |

## Risks to settle in the briefs

- **Fractional steps and thin lines.** At 125 % a 1-unit line was 1 or 2 real pixels, depending on its position. Settled on 29 Dec 2026: see "Lines of one width".
- **Programs that size by pixels and also scale by the font size.** They grow twice, once by the font and once by the factor. That is correct: a person who set font 18 and 150 % asked for both.
- **`BDirectWindow`, `BWindowScreen`, OpenGL and Vulkan views.** A Vulkan or GL surface must be created in real pixels, or it will be enlarged. Mesa's swapchain size and `BVulkanView` are checked in phase 1.
- **Speed without a GPU.** 150 % has 2.25 times as many pixels. On Lavapipe that is CPU time. It is measured and reported, not a reason to change the path.

## Phase 1 as built (24 Dec 2026)

### Turning it on

Phase 1 had a test setting, `gpu_scale <percent>` in the driver settings. Phase 2 removed it: the line does nothing now. The scale is what the signed-in person chose on Display.

The scale is only used while Skia draws and the compositor runs (GPU, Lavapipe or Skia CPU). Otherwise it is 100 %: Safe mode, `gpu_draw false`, no compositor. When that changes during a session (the desktop goes to Painter, a `BWindowScreen` takes the screen) the desktop changes scale as it does for a new screen mode, and programs get `B_SCREEN_CHANGED`. The syslog line is `app_server: display scale 100% -> 150%, desktop 1280x720`.

### The map (`src/servers/app/R5Scale.h`)

`r5_scale_map` goes from logical units to pixels and back. A map belongs to a window or a screen, and its anchor is the left top corner. A rectangle is mapped by its edges, `floor(units * scale + 0.5)`, so rectangles that touch in units touch in pixels. `UnitX()` and `UnitY()` are the exact inverse: every pixel belongs to one unit of that map. The mouse uses the map of the screen and a window is drawn with its own, so a click can be reported one unit beside the one shown (Known limits). The first and the last pixel of a screen can lie in a unit of a window that is one outside the screen's units; such a unit is drawn too. `scripts/test-r5-scale.cpp` checks this on the host for all seven steps.

A screen has `ceil(pixels / scale)` units, so its last pixels belong to a unit too.

### Who counts in what

| Part | Unit |
|---|---|
| Programs, windows, views, decorators, `BScreen::Frame()`, messages, the event dispatcher, `DamageLogical()` | logical |
| Window buffers, `Compositor`, frame buffer, pointer in `HWInterface`, stored screen configurations | pixels |
| input_server: devices, `fMousePos`, screen edges | pixels |
| input_server: `"where"` for filters, input methods and `set_mouse_position()` | logical |

input_server gets the scale and each screen's logical frame with the screens (`be:screen_scale`, `be:screen_logical`), only when the scale is not 1. An event then also carries its exact pixel in a private field, so slow movements are not lost between two units.

### What is drawn how

- **Skia, GPU and CPU:** one outer matrix. Text, shapes and gradients at their real size. Unrotated rectangles, thin lines and bitmaps on whole pixels. Bitmaps with V7's filter.
- **Layers and alpha masks** (`BView::BeginLayer()`, `ClipToPicture()`, `ClipToShape()`): drawn at the real size, on the pixels they end up on.
- **Shadow, frosted glass, corners, edge line:** lengths times the scale.
- **Pointers:** the system's at their real size. A program's pointer and the picture of a drag are enlarged bitmaps.
- **Scrolling:** copied when the distance is a whole number of pixels, else drawn again.
- **Screen shots:** `BScreen::GetBitmap()` gives the logical size, scaled down (owner, 24 Dec 2026). Sign in reads the desktop behind the administrator prompt from its own hidden desktop, which can have another scale: the place goes through the pixels (`AppServer::R5ReadShownScreen()`, `r5_scale_onto()`).
- **Vulkan views:** the surface has the size of the view in pixels (`AS_R5_VIEW_PIXELS`), so its images are shown 1:1. A program that makes its images as large as the view it sees gets them enlarged.
- **OpenGL views:** drawn at the logical size and enlarged by the compositor (owner, 24 Dec 2026).
- **`BDirectWindow`:** gets its own memory of the logical size, and app_server draws that into the window up to 60 times a second (owner, 24 Dec 2026). At 100 % it writes to the screen, as before.
- **`BWindowScreen`:** the desktop goes to 100 % while it has the screen.

### The compare set at a scale

`r5-draw-compare --scale` compares Skia on a scaled screen with Painter under a `BAffineTransform`. It is not a pass line; the set at 100 % is. Under a transform Painter leaves out its own rules for whole pixels and its short cuts, and Skia on a scaled screen follows them, as at 100 %. So some cases are meant to differ, also at 2.

At 2 the count went from 328 to 286 of 508 with phase 1 (QEMU, Lavapipe, 24 Dec 2026): 51 cases from ok to FAIL and 9 from FAIL to ok. For each group the new output is the one R5 wants, because it is what Painter and Skia both draw at 100 %, at twice the size:

| Cases | What differs | Checked with |
|---|---|---|
| `bitmap-unscaled`, `mode-copy-bitmap`, and `-unscaled` and `-x2-nearest` of `rgb32`, `rgba32` and `cmap8` (14) | Only the alpha byte. In `B_OP_COPY` Painter copies the bitmap's bytes, alpha included. Under a transform its general path writes alpha 255. `rgb16` and `gray8` have alpha 255 themselves and stay ok. | Counting the pixels whose alpha is not 255 gives the reported shares: 88.6, 25.4, 85.2, 92.2 and 3.6 %. Not counted for `cmap8`. |
| `gradient-copy-*` and `gradient-over-*` (16) | Not the gradient. The operation first fills a strip with a colour of alpha 128 in `B_OP_COPY`. Painter writes that alpha, but 255 under a transform (127 apart). | The strip outside the rectangle is 14.7 % of the pixels and 2772 inner pixels, the reported numbers. Outside the ellipse it is 22.3 %, plus the 1.8 % of the edges that differed before. |
| `gradient-vertical-rect` (2) | At 100 % a vertical gradient has one colour for each row, from the first stop to the last. On a scaled screen that is one for each row of pixels. Under a transform Painter takes it from a table of 256 colours. | Both formulas for every row: 4 at most, 54.1 % of the pixels. |
| `stroke-rect-pen1`, `-pen3` (4) | Painter adds half a unit to put an odd pen in the middle of a pixel, but not under a transform. Its outline is one pixel too far to the left and the top at 2. | The code. |
| `stroke-polygon`, `stroke-triangle`, `stroke-miter`, `stroke-pen` (15) | The same half unit. A `BPicture` stores a triangle as a polygon. With a pen of 2.5 the shift is 1.5 pixels, because the edge of the pen also goes to a whole pixel. | The same lines moved by one pixel differ in 5.6 to 8.6 % of the pixels (reported 5.5 to 8.6). |

`edge 99.00 px` is no distance. It is the value for "the position check failed": a pixel with at least half ink has no such pixel within one pixel in the other image. A line that is moved by exactly one pixel sits on that limit. An edge of 50 % ink that Skia draws a little lighter, as it also did before, is then enough.

The nine that became ok are `clip-picture`, `clip-shape`, their inverses and `clip-nested`: masks and clipping now follow the scale. Bitmaps made larger or smaller with a filter, and `-x0.7-nearest`, failed before as well. At 1.25 and 1.5 bitmaps are also filtered (V7), and edges lie on whole pixels where Painter's are soft; those lists were not compared case by case.

`clip-region` says nothing about clipping, at any scale: `ServerWindow` reads the clipping of a picture with another layout than `BView::ConstrainClippingRegion()` sends, so the region never gets into the picture. That is in Haiku too, and phase 1 does not change it ([#5950](https://github.com/r5-operating-system/r5os/issues/5950)).

### Known limits

- Lines of one unit have one width ([#6460](https://github.com/r5-operating-system/r5os/issues/6460)); what that does not reach is under "Lines of one width".
- Every window has a grid of its own, so a moved window keeps its pixels (owner, 24 Dec 2026). Where two windows touch in units, or a window touches the edge of the screen, the two grids can leave one pixel between them at 125, 150, 175 and 250 %. The compositor then shows the last pixel of a window there once more (`r5_find_seam()`, `Compositor::_FindSeams()`), so its border is one pixel thicker in that place. Nothing is drawn again by the program. Two windows can also lie over each other by one pixel; that stays. A window that opens or closes gets the pixel when its animation is done. `scripts/test-r5-scale.cpp` checks that no gap is left and counts the overlaps.
- The mouse counts on the grid of the screen. At 125, 150, 175 and 250 % the unit a click reports can be the one beside the unit shown there, so a click on the outermost pixel of a button can miss it, and one just beside it can hit. At 100, 200 and 300 % it is always the same unit. app_server could use the grid of the window for its events, but `input_server` turns the place a program gives to `set_mouse_position()` into a pixel on the grid of the screen, and it knows no windows. A program that puts the pointer back after every move, as many games do, would then read a unit more or less each time and keep turning. Both have to change together.
- A window over two screens can be one pixel off the grid of the second one.
- A pattern (`B_MIXED_COLORS`, a program's own) stays 8 by 8 pixels of the screen at every scale, so it looks finer when the desktop is larger. Its dots are single pixels. Enlarged by 1.25, 1.5 or 1.75 some would be one pixel and some two, and an even grey would show stripes.
- A pointer larger than the hardware can show is drawn by the software pointer.
- A drag that is going on while the scale changes keeps its picture.

## Lines of one width (29 Dec 2026, #6460)

At 125, 150, 175 and 250 % one unit has a pixel more in some places than in others. A line of one unit took all of its unit, so a button could have a thin top and a thick bottom. Now every line of one unit has the same width: the scale rounded down, and at least one pixel. That is 1 pixel at 125, 150 and 175 % and 2 at 250 %. At 100, 200 and 300 % nothing changes.

The width is rounded down because a wider line does not always fit in its unit. It would then lie over its neighbour, and a part that is drawn again could leave a rest of it. Chromium also rounds the width of a border down ([its change](https://chromium.googlesource.com/chromium/src/+/d1b0fc8e45dcbe00e9060a3dba87c398425ae178), which says that Firefox and WebKit do so too). No code was taken. What WPF does was not looked up.

### Who draws lines

The number of places in the source that call each function, 29 Dec 2026:

| Part | `StrokeLine` | `AddLine` | `StrokeRect` | `FillRect` | Round rectangles |
|---|---|---|---|---|---|
| Classic controls (`HaikuControlLook`) | 21 | 55 | 1 | 31 | 2 |
| R5 and R5 Modern controls (`R5ModernControlLook`) | 16 | 4 | 5 | 16 | 22 |
| `BeControlLook` | 19 | 270 | 8 | 21 | 0 |
| `FlatControlLook` | 9 | 32 | 1 | 21 | 1 |
| Classic window border and tab, R5's tab (`DefaultDecorator`) | 25 | 0 | 2 | 5 | 0 |
| R5 window border (`R5Decorator`) | 1, for four sides | 0 | 0 | 0 | 0 |
| R5 Modern window border and tab | 4 | 0 | 0 | 3, in rows | 0 |
| Interface Kit | 45 | 59 | 9 | 50 | not counted |
| Tracker | 8 | 14 | 11 | 19 | not counted |
| Deskbar | 14 | 11 | 4 | 15 | not counted |
| Settings | 29 | 0 | 8 | 28 | not counted |
| libr5ui | 30 | 0 | 11 | 27 | not counted |

All of these go through app_server's `SkiaPainter`, so the change is there and reaches every program. A horizontal or vertical line, a line array, the outline of a rectangle, a round rectangle or an ellipse with a pen of 1, and a filled rectangle of one unit wide or high all follow it.

### The rule

Thinner lines alone are not enough: next to each line a pixel is left over, and it would show what was there before. No fixed rule for one drawing call can say which side of the unit that pixel is on. "Fill, then draw the outline of the same rectangle" needs the other side than "draw the outline, then fill the inside".

So the painter remembers the last lines and fills of a window (`src/servers/app/R5ThinLines.h`, where the whole rule is written down). In short:

- A line lies at the left or top of its unit. The right side and the bottom of a frame lie at the right or bottom, so a frame keeps its size.
- A fill or a line that touches a line starts where that line ends, and so takes the pixel that is left over.
- If nothing touches it, the pixel shows what was painted there before. If nothing was painted there, the line covers it, as it did before this change. No pixel is left unpainted.
- Three to five lines next to each other on nothing, the border of a Classic window, share their spare pixels. The first and last keep the width of a line and the middle one gets the rest.
- A frame closes at its round corners. The two arcs of a line have one centre, so the line is as thick there as on its sides. A corner of at most three units counts in widths of a line and looks as at 100 %: 3 pixels at 125, 150 and 175 %, 6 at 250 %. With a larger one the square contents of a scroll view cover the inside of the arc, and a hole was left.
- A line can also be what two fills leave: the whole shape in the colour of the line, and a face one unit smaller over it. The cards of libr5ui (`r5ui_fill_framed()`) and the choices in the account dialogs of Settings are drawn so. A fill inside another fill or inside a round rectangle therefore leaves the width of a line at each side where one unit is left. With two units left all round it leaves twice the scale, rounded down: 2 pixels at 125 %, 3 at 150 and 175 %, 5 at 250 %. Three rings inside each other are even; a further one can be a pixel wider, so that the inside stays near its place.
- An update of a part of a window gives the same pixels as drawing all of it. app_server passes the painter the view and the clipping that the program asked for, apart from the part that is dirty. A line outside that part is still remembered.

Other ways that were looked at: thinner lines without a memory (gaps in the colour of the background), a pen rounded to the nearest pixel (lies over its neighbour), a separate pass at the end of an update (does not know which fill belongs to which line), and changing each control look and program (many places, and programs of others would not be reached).

### Window borders and tabs

Some things around the painter had to change, only at these four steps:

- The spare pixel inside the line of a window border has the panel colour (the menu colour for a menu). Next to white contents that can be seen as one pixel of the panel colour.
- The close and zoom buttons of R5 and Classic were a bitmap of one pixel per unit, which was enlarged and looked soft. They are drawn at the real size now.
- The glass buttons of R5 Modern were made of small runs of one colour per unit. They are lines and rectangles now, and a square has the colour of its middle row.

- The compositor draws the edge along round window corners. An edge of one unit now has the width of the other lines. A wider one is rounded to the nearest pixel, as before.

The round corners of the active tab in Classic (`HaikuControlLook`) use one clipping for the frame and the bevel, so the two know each other. The inactive tab of a tab view in R5 Modern no longer draws its face under its line. At a whole scale both should give the same pixels.

### Limits

- A single point, a line shorter than three units and a pen other than 1 are as before. So are the inverting and other special drawing modes, a view with a transform, and an alpha mask.
- The seams between windows are as before.
- A view that is one unit wide and has only a view colour is as before, because nothing is painted under it. The line beside the filters on the search page of Appsolutely is one.
- The spare pixel inside a window border also ends a line that runs up to it. At 150 % the line under the tabs of a tab view can stop one pixel before the right border.
- The rule for small corners goes up to three units. With a larger font the frame of a scroll view has a larger radius, and its corners can be thin, at 100 % too.
- An outline drawn after a gradient that lies inside it can still be a pixel wider in some places.
- The painter remembers 64 lines, 16 fills and 1024 painted rectangles. Above the last number it forgets them all, and lines can be wider again until the next update.
- A program that leaves out a neighbour because it lies outside the update rectangle can leave one pixel in an older colour.

### Checks

`scripts/test-r5-thin-lines.cpp` draws the calls of the three looks on the host, at every position and all seven steps. It checks the width, that no pixel is left over, that parts that touch still touch, that a line between two fills has one width, square and round, that a frame closes at its corners as well as at 100 % (or for about a half, as an arc between two pixels), that a part drawn again gives the same pixels, and that nothing changes at 100, 200 and 300 %. With the old way of drawing it fails at each of the four steps. It uses the class of app_server, but not Skia or the server around it.

![Before and after at 125 %](scale-lines-125.png)

![Before and after at 150 %](scale-lines-150.png)

The pictures come from that test, not from a screen.

## Phase 2 as built (24 Dec 2026)

### The choice

- app_server keeps it, in `config/settings/system/app_server/display_scale` of the signed-in person, beside the fonts and colours. There is one desktop for each person, so signing in and switching bring the right scale without help from Login. Sign in itself has no choice and is at 100 %.
- It is stored in percent for the main screen's monitor key (`r5_screen_key()`), or `screen-<id>` without monitor information. It holds for every screen. Another main screen has its own choice.
- A mode with too little room for the choice gets the largest step that fits. The choice stays stored and comes back with a larger mode.
- app_server answers `AS_R5_GET_SCREEN_SCALE` and `AS_R5_SET_SCREEN_SCALE`. The second needs no administrator. A step is only taken when it is one of the seven, fits, and the compositor can scale.

### Which steps

A step fits when the screen has at least 921 by 592 units at that step: the smallest Settings window with its border and tab (`kR5ScaleMinWidth`, `kR5ScaleMinHeight` in `R5Scale.h`).

| Screen | Largest step |
|---|---|
| 1024x768 and smaller, 1080x1920 (upright) | 100 % |
| 1280x800, 1366x768 | 125 % |
| 1600x900 | 150 % |
| 1920x1080 | 175 % |
| 1920x1200, 2560x1440 | 200 % |
| 2560x1600, 2880x1620 | 250 % |
| 3840x2160 | 300 % |

### The recommended step

`r5_scale_recommended()` takes the pixels and the centimeters of `GetMonitorInfo()`: the step nearest to 123 logical pixels per inch (`kR5ScaleRecommendedDensity`), and never one that does not fit. Without a size, or below 8 inch (some televisions give their shape as their size), it is 100 %.

Until 25 Dec 2026 this was 96, which gave 175 % on a 14 inch screen of 1920x1080. The owner tried that and found it far too large: "ja 125% is meer dan genoeg als recommended" (yes, 125 % is more than enough as the recommended step). It stays one rule for all screens. With 120.5 to 125.5, a 1920x1080 screen of 13.3, 14 or 15.6 inch gets 125 %; 123 is in the middle.

| Screen | Recommended |
|---|---|
| 24 inch 1920x1080 | 100 % |
| 27 inch 2560x1440 | 100 % |
| 27 inch 3840x2160 | 125 % |
| 31.5 inch 3840x2160 | 125 % |
| 55 inch television 3840x2160 | 100 % |
| 17.3 inch 1920x1080 | 100 % |
| 13.3, 14 and 15.6 inch 1920x1080 | 125 % |
| 14 inch 2560x1600 | 175 % |
| 13.3 inch 3840x2160 | 250 % |
| 10.1 inch 1280x800 | 125 % (150 % has no room) |

### A change while programs run

- It goes as a new screen mode does: the windows get `B_SCREEN_CHANGED`, now with `float "r5:scale"`.
- A window that was wholly on its screen is moved back onto it when the larger scale leaves less room, also in its places on other workspaces. It keeps its size, so a window larger than the screen still hangs over the right and the bottom edge.
- With more than one screen a window stays on its own. A smaller first screen moves the next one to the left, so a window at its right edge, as the Deskbar, would lie on the second. It goes back before the windows get their screen (`_R5KeepOnScreens()`), also for a smaller mode. The places on other workspaces follow when the scale changes (`_R5KeepPlaces()`), and not for another mode, because a workspace can have a mode of its own.
- Above 1920x1080 R5 picks a larger default font at 100 %. Scaled, it uses the normal one, and it switches with the scale. Fonts the person chose do not change.
- While a `BWindowScreen` has the screen the desktop stays at 100 %, and the choice follows when it gives the screen back.

### The page

- Scale is the row under Refresh rate, with one hint line. It works while the lock is closed (`SettingsPersonalPart`, `distro/settings/ModuleAPI.md`).
- Each tile shows the scale under its name (`BScreenArrangement::SetScreenCaption()`).
- The page has no scrollbar at 1030 by 610 and font 12. In the first image it was 25 pixels too high: the real page has a row the mockup does not have (Colors), and the hint takes two lines, in English, Dutch, German and French. The rows are now as close as in the mockup (5 instead of 8), which gives 18 pixels, and the arrangement is 132 units high instead of 150, which gives 16 (`kRowSpacing`, `kArrangementHeight`).
- Defaults forgets the choice. That is 100 % until the recommended step comes by itself.
- The places of the screens are stored in pixels, so they stay right at every scale.

### Not in phase 2

- The recommended step by itself, for a first start and a new monitor (V8): after phase 3 and a stick.
- A scale per screen: phase 4.
- Sharp icons: phase 3.

## Phase 3 as built (24 Dec 2026)

### A second picture beside the bitmap

The first text of phase 3 said that every call renders at `size * scale`. That would give the program a bitmap of another size than it asked for. A program that lays out by the bitmap's bounds, as many do, would then show a double icon at 200 %, and each call and each program would need a change. So the lead chose another way (24 Dec 2026, a technical decision under the owner's go for phase 3):

- **A bitmap keeps its size, and has a second, larger picture attached: the sharp picture.** app_server draws that one in the bitmap's place while the desktop is scaled. Layout and `DrawBitmap()` stay as they are.
- `BIconUtils::GetVectorIcon()` makes it, for every size it is asked for. So the icons of Haiku programs are sharp too, without a change in them. The calls of `libr5icons` and Haiku's `BIcon` (the icon on a button) carry it along where they copy or change a bitmap.
- libbe has no new public call and no change of ABI. The size of `BBitmap` is the same; libbe keeps a table of its own beside the bitmaps. The public calls are in `libr5icons.so` (`docs/ICONS.md`, "Sharp pictures").
- The pebble goes the same way: `r5_pebble_bitmap()` renders it at the real size, and it is drawn 1:1.

**The size** is `floorf(side * scale)`, with the largest scale of the screens in use. app_server puts that number in the read-only memory it shares with every program (`server_read_only_memory::largest_scale`), so asking is reading a float, not a message. It is there before the programs hear of the new scale. A program without app_server gets 1. The place on the screen is that size or one pixel larger; the picture is drawn 1:1 from its left top. With a scale per screen (phase 4) the screen with the smaller one filters the picture down.

### When the program changes the pixels

A program shares the memory of its bitmap and can write into it at any time, and app_server is not told. The sharp picture would then show something old. This is how that is seen:

1. libbe sends the sharp picture with a message that waits for the reply. While the program waits, app_server copies all pixels of the bitmap (`ServerBitmap::SetSharp()`).
2. At every drawing, when app_server handles the draw command, it compares every byte of the shared memory with that copy (`ServerBitmap::Sharp()`, `memcmp`). No hash, so two pictures are never taken for the same one. A difference: the bitmap itself is drawn, enlarged.

| Case | What happens |
|---|---|
| `SetBits()`, `ImportBits()` | They write in the shared memory. Seen at the next drawing. |
| `Bits()` kept, written later | The same memory. Seen at the next drawing. |
| Drawing through a child view | A bitmap with `B_BITMAP_ACCEPTS_VIEWS` gets no sharp picture; the call refuses it. |
| A write after `DrawBitmap()` but before app_server handles it | At 100 % the later pixels are shown. Here too: the comparison comes when the command is handled. |
| A write between the comparison and the drawing | That drawing can show the picture of just before the write. At 100 % the same moment can show half of it. The next drawing sees the write. |
| Another thread writes while `GetVectorIcon()` is still filling the bitmap | Not seen, if the write falls after the rendering and before the copy. Two threads then write one bitmap without a lock, which is a mistake in the program at 100 % as well. |

**The cost.** At 100 % nothing is made, sent or compared. Above it a drawing costs one comparison of the bitmap: 4 KB for an icon of 32. In return the sharp picture needs no hash of its pixels to find its texture, because nobody writes into it. The memory of an icon of 32 at 200 % is 24 KB instead of 4: 4 for the bitmap, 4 for the copy, 16 for the sharp picture.

**Its life.** The sharp picture goes with the bitmap, also when the program dies. A copy (`new BBitmap(bitmap)`) and an archive have none and are enlarged. So is every bitmap when app_server was started again, until its program makes it again. A sharp picture cannot have one itself.

### After a change of the scale

The pictures a program has are of the old size. Until it makes them again they are resized with a filter. R5's own programs make them again:

- What a program draws from a cache (Tracker's icons, the pebble in the Deskbar, the open lock in a list) also remembers the scale it was made for. Every window is drawn again after a change, so the cache notices by itself.
- What a view keeps is made again on `B_SCREEN_CHANGED`: the Deskbar and its tray, Settings and its pages, `BSettingsWindow` (it asks `PageIcon()` again), Sign in, the lock screen, the administrator question, the installer, Tracker's arrows.
- In both cases a bitmap other threads can be drawing stays where it is, and only gets a new sharp picture (`r5_bitmap_copy_sharp()`).

### Fonts after a change of the scale

On a screen above 1920x1080 the default font is 18 at 100 % and 12 on a scaled desktop. So a step between 100 % and a larger scale is also a change of the system fonts, with windows open. The first image showed that not everything followed (24 Dec 2026).

- `Desktop::_R5AdoptScale()` changes the fonts, for every reason the scale has to change: the setting, another first screen, the GPU mode that goes off. A moment later the programs get `B_MENU_INFO_UPDATED` and `B_FONTS_UPDATED`. The first of the two was missing, so menus kept 18.
- A mode change that stays at 100 % does not change the fonts of running programs, as before.
- libbe: the item margins of a menu, and the font of a menu that was given the plain font (the bar of a `BMenuField`), follow. A menu that was closed takes the fonts when it opens.
- Tracker makes its column titles, count line, rows, columns, icons, grid and file panel again.
- The folder icon at the right of Tracker's menu bar is made again (25 Dec 2026).
- The window of Settings sets the sizes of its bottom row, Search and the room between its parts again (`SettingsWindow::_ApplySizes()`), and the icons of the category pages that were opened. The Display page does the same for itself, and so does Fonts, where the font is chosen. Every other page with controls is made again (`SettingsWindow::_RemakePage()`, #5977): at once when it is shown, else the next time it is shown. The tab, "More", the chosen row and what Revert puts back stay. A page that is in use waits: text is being typed, a mouse button is down, a menu or another window of Settings is open, or the page itself is busy (`SettingsRemadePage` in `distro/settings/ModuleAPI.md`). The window looks again every two seconds.
- `BScreenArrangement` places its screens again when its size changed. The new font arrives before the new size, so it used the old one.
- The Deskbar makes its sizes, icons and buttons and the Twitcher again, and loads the tray items it loads itself once more, because an item is told its largest size only when it is made. An item a program added keeps its size until that program adds it again: the Deskbar has only a copy of it and cannot ask for another size. No program of R5 adds a tray item that way; Haiku's Pulse, `desklink` and `ppp_up` do.
- An open Info window of Tracker places its header, its first tab and its "Opens with" menu again, and makes Permissions and Attributes again, unless an owner or group is being typed. The window keeps its size. An open progress window gets the width and the row heights of the new font. The icon in an open Find window gets a sharp picture for the new scale. (25 Dec 2026, #5977.)

### Web pages in Aomi

Servo already counts in the pixels of the screen, with a number for how many of those one CSS pixel is. Aomi used that number for the size of the system font. It is now that size times the scale, and the view turns places and sizes into pixels on the way to Servo and back (the pointer, the wheel, the window's place, a menu in the page). The frame has as many pixels as its place on the screen and is drawn 1:1. libr5servo did not change.

### The last pictures (25 Dec 2026)

- **Patience** draws its whole table into one bitmap. That bitmap now has the pixels of the screen, the cards are cut at that size, and it is drawn 1:1. The table counts in units as before, through a transform on the bitmap's view.
- **Doubles, Memory and Sudoku** draw with Vulkan, in images with the pixels of the screen. The scenes, the layouts and the pointer count in units. `GlassBoardView` turns the finished quads into pixels in one place (`GlassQuad.h`), and the atlas makes its text, icons and pebble at that size. The scale comes from the size of the swapchain, so it always belongs to the images that are drawn. Without Vulkan the same quads go into a bitmap with the pixels of the screen, drawn 1:1.
- **WavePebble 3D** reads the pointer as a share of the view, and its counter grows in whole pixels.
- **Other Vulkan programs** (vkQuake2, SDL, Godot) take the window size in units: [#6014](https://github.com/r5-operating-system/r5os/issues/6014).
- **Settings pages in the search of the Deskbar menu.** The index holds the sharp picture of each icon beside the icon, and the scale it was made for. With another scale the index is out of date and is written again.
- **A game controller** is drawn a second time with more pixels (`BGameControllerView::PictureBitmap()`), as bold as the first.
- **The shutdown window** keeps the sharp picture of a program's icon. While the icon is waiting, both change row by row.

### The Settings window (25 Dec 2026)

It opened at 1030 by 610 also where a screen has fewer units, as 960 by 600 for 1920x1200 at 200 %. The right side and the row with the lock were then off the screen. It is now as large as the room beside the Deskbar, with 910 by 560 as the smallest (`SettingsWindow::_FitOnScreen()`). The smallest size may lie under the Deskbar. The same happens to an open window when the scale of its screen changes, or when it is dragged to a screen with fewer units; it gets its size back when there is room.

### Known limits

- Photos and other pictures from a file are drawn from the bitmap a program made of them, so at the size it has. Thumbnails in Tracker are sharp up to the size in the store.
- Enlarged and not sharp yet: web pages in WebPositive ([#5960](https://github.com/r5-operating-system/r5os/issues/5960)). The page is drawn inside the WebKit package, which R5 takes ready made.
- The cards of Patience are cut from pictures 240 pixels wide. A card with more pixels than that on the screen is enlarged.
- A program that is not named above makes its icons again when it is started again, or whenever it did so before.
- The same goes for sizes a program computed from the font once and kept (`docs/APPEARANCE-KIT.md`, "System fonts follow live"). R5's own windows named under "Fonts after a change of the scale" follow. On a page of Settings that was made again, a list that is filled later (networks, devices) or that has columns (Keyboard shortcuts, Repositories) starts without its chosen row.
- A second thread that writes into a bitmap while `GetVectorIcon()` is still filling it is not seen, and the older picture can stay (last row of the table above). That needs two threads writing one bitmap without a lock.

## Phase 4 as built (25 Dec 2026)

### Which scale a window has

- A window is drawn for its home: the screen with most of it. While a mouse button is down it keeps the home it had. On release it gets its new one, is drawn again at that scale and hears it with `B_SCREEN_CHANGED` (`float "r5:scale"`). A window that a program moves gets its new home at once.
- Its size in units stays the same, so on a screen with a larger scale it has more pixels.
- Tracker's desktop window lies on every screen. It is drawn for the main screen, where its icons are. The wallpaper of the other screens is drawn for each of them ("The wallpaper on the other screens").
- When a screen is unplugged, its windows go back onto the desktop as before and get their new home and scale there. A screen that is not on the desktop does not count for the largest scale.

### Where the screens are

- Every place is worked out in pixels first, as before, and the places in units follow from it: the main screen first, then each screen beside the placed one it shares the longest edge with (`r5_place_beside()`). Screens that touch in pixels touch in units, and tops that line up stay lined up. So do bottoms, except when the higher screen in pixels is the lower one in units; then only the tops do.
- `multi_screen_place` is stored in pixels, not in units as the first text said. The file belongs to the computer and the scale to the person: in units the screens would stand differently for each person who signs in. The Display page changes the units of its tiles to pixels with the same function.
- With three or more screens the places in units can overlap where those in pixels do not. The nearest free place is used then.

### The pointer

input_server moves the pointer in pixels. When it leaves a screen it goes to the next one through units (`r5_move_pointer()` in `R5PointerMove.h`): it comes in at the height where a window would. When there is no screen in units at that place, it stays at the edge. The speed in pixels is the same on every screen. Each screen has the pointer at its own size.

### A window over two scales

The program draws a window once, for its home. On another screen with another grid the compositor shows the part that hangs over as a layer of its own: it resamples that part of the window's picture into a buffer in the pixels of that screen (V7's filter), and gives it the same shadow, glass and corners at that screen's scale. Only the changed area is resampled again. When all screens have one scale there are no such parts.

### The page

- Scale, its steps and "(recommended)" are those of the selected screen. The hint is "Makes text, apps and the desktop larger on this screen. Changes right away." With one screen it is the line of phase 2. Each tile shows its own scale.
- A tile can be chosen while the lock is closed, so a standard account reaches the scale of every screen. Moving a tile still waits for the lock.
- Revert puts back every screen's scale from when the page was opened. It follows the monitor, not the screen number, because the numbers change when another screen becomes the main one. Defaults forgets the choice of every screen.

### The recommended scale by itself (V8)

Prepared, not switched on: `kR5ScaleUseRecommended` in `R5ScreenPlaces.h`. With `true`, app_server uses the recommended step for a monitor without a choice, and Revert and Defaults on Display follow. Someone who chose 100 % keeps it, because that is stored as a choice. Sign in, where nobody chose, then also gets the recommended step.

### Known limits

- A `BDirectWindow` uses its own memory on every screen as soon as one screen is scaled.
- The part of a window that hangs over is softer than the rest, until the window is on that screen.
- Pictures with a sharp version are made for the largest scale and made smaller on the others (phase 3).

## The wallpaper on the other screens (25 Dec 2026)

The owner decided on 25 Dec 2026 that the wallpaper has to be sharp on a second screen with another scale before a scale per screen goes in.

### How it was

1. Tracker has one desktop window over the rectangle around all screens. The icons, the replicants and the wallpaper of the main screen are in the pose view, which covers the main screen only. Every other screen has a plain view without children (`BackgroundImage::R5SetScreens()`).
2. Tracker draws nothing in those views. It gives each one a picture with `SetViewBitmap()` and a place from `r5_wallpaper_destination()`, in units. The Wallpaper page uses the same function.
3. app_server draws that picture and the colour (`View::Draw()`) into the window's picture. That has the pixels of the window's home, the main screen.
4. For a screen with another scale the compositor resampled this into the pixels of that screen (`_RecordParts()`). The wallpaper was resampled twice there, and the second time made it soft.

With one screen, or one scale for all, step 4 does not happen.

### The options

| | A. A desktop window for each screen | B. One window, its background drawn for each screen | C. One window at the largest scale, made smaller for the others |
|---|---|---|---|
| What it touches | Tracker, and app_server where it places, activates and stacks desktop windows | The background of one kind of view in app_server, one bit from Tracker | The home of the desktop window and all it draws |
| Icons and their places | Stay on the main screen, but Tracker has to know which window has them | No change | Drawn at another scale and made smaller: softer on the main screen |
| Drag and drop, rubber band | A drop and a click on another screen go to another window. The rubber band stops at the window's edge | No change | No change |
| Screens that come and go or change their scale | Windows are made and closed; with equal scales one window or several, so two ways to test | The picture is drawn again | Everything is drawn again |
| Other workspaces | Each window needs its own picture for each workspace | No change | No change |
| Replicants on the desktop | Stay in the main window | No change | Softer on the main screen |
| Programs that look for the one desktop window | Find several, and the first need not be the one with the icons | No change | No change |
| Memory for two screens | A buffer for each screen, none around both | As before: the window, and one buffer for the other screen. A second one for a moment while it is drawn | More: the window at the largest scale |
| 100 % and equal scales | Unchanged only if the windows are made at unequal scales only | Unchanged, the code does not run | The main screen changes |

B is the smallest and the only one that changes nothing but the sharpness, so it was built.

### As built

- Tracker sets `R5_VIEW_BITMAP_OWN_SCREEN` (`R5ServerProtocol.h`) with the picture of a view that covers another screen. It says that the colour and this picture are all there is in the view. A program without the bit gets what it got before.
- `Compositor::_AddParts()` asks the desktop window for such a view on that screen (`Window::R5ScreenView()`). `View::R5DrawForScreen()` draws it with the same `View::Draw()`, on the screen's own grid, from the original picture. The compositor shows that and does not resample it.
- It is drawn again when the picture, the colour, the place or the scale changes (`Compositor::DrawParts()`, from `View::Draw()`), not for each frame. Skia does it on the CPU on every computer, because all windows can be locked at that moment and nothing may wait for the GPU then. The log (`gpu_debug`) has the time.
- A screen with only a colour has no picture and goes the old way; one colour stays the same colour when it is resampled. The same is true for Sign in, which draws its background itself, on the main screen only.
- Without memory for the picture the screen is resampled as before.

### The place in pixels

The first version (`5d32a3a8c39`) was sharp only when the scale divides the size of the screen. The lead session found in QEMU that at 2560x1440 and 150 % no pixel was right. Tracker's place is in whole units: that screen is 1707 by 960 units, which is 2560.5 pixels wide, and Fill then made the picture 961 units high, one unit too high up. One screen, or the main one, at such a size had the same error.

- Tracker, and the installer's background, send the fit with the picture (`R5_VIEW_BITMAP_FIT_MASK`). For Fill, Fit, Stretch and Span, `View::R5PicturePlace()` works the place out again with the same `r5_wallpaper_destination()`, now in the pixels of the screen. It is one place in the code for the main screen and the others. At 100 % Tracker's own place is used as before.
- Span goes over all screens in pixels while they have one scale. With different scales the screens together are only one rectangle in units; its outer edges are those of the screens.
- Center and Tile did not change. There a pixel of the picture is a unit, so the picture gets larger with the scale, on every screen.
- The desktop window is drawn on the main screen's own grid (`Window::R5Anchor()`). With a scaled screen left of or above the main one it could be a pixel off.
- A second screen with the same scale has a picture of its own too, when its first pixel is not on the grid of the main screen (two screens of 2560x1440 at 150 % beside each other). That takes one buffer of that screen.

A picture with the pixels of the screen, with Fill, Fit or Stretch, is then shown pixel for pixel at every scale and size. `scripts/scaling-wallpaper-guest.sh` and `scripts/scaling-wallpaper-check.py` test that in QEMU with two screens.

## Phase 5: documents, and what is still to check (25 Dec 2026)

The rules for programs are in the R5Book: "Scaling" (`docs/r5book/appearance-effects.html`) with the list of what is in units and what in pixels, "Sharp pictures" (`icons-kit.html`), the size of a Vulkan surface (`vulkan.html`) and the rule for icons (`guidelines.html`). `docs/LOOK.md` says how a decorator and a control look count their lengths.

These checks need an image or a computer. A result goes into `CHANGELOG.md` when it is there.

| Check | Where | Scales |
|---|---|---|
| Tracker, Deskbar and its menu, Settings (all pages), Appsolutely, Aomi, Mail, Writan, Terminal, ShowImage, MediaPlayer, the games, the installer, Sign in, an alert | QEMU | 100, 125, 150, 200 and, on a mode of 3840x2160, 300 % |
| The same picture at 100 % as before phase 1 | QEMU, `r5-draw-compare` | 100 % |
| Two screens with different scales: drag a window over the edge and let go, snap, the Deskbar, the pointer at every height, unplug and plug in, another main screen, Revert and Defaults | A computer with two screens | 100 with 150, 200 with 100 |
| The wallpaper of the second screen, pixel for pixel (`scripts/scaling-wallpaper-guest.sh`) | QEMU, with 1920x1080 and 2560x1440 | 100 with 150 and 125 |
| Shadow, frosted glass and round corners over the edge of two scales | The same | 100 with 150 |
| Speed with Lavapipe | QEMU or the second AMD64 machine | 100 and 150 % |
| The recommended step on a real panel, before V8 is switched on | Both AMD64 machines | the step it says |
