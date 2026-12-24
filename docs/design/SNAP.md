<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# Window snapping (design, 24 Dec 2026)

Drag a window to an edge of the screen and it takes half of it; drag it to a corner and it takes a quarter. At the top edge a small bar shows the layouts to choose from. The feature was agreed with the owner in [#4878](https://github.com/r5-operating-system/r5os/issues/4878) on 4 Dec 2026. [#3741](https://github.com/r5-operating-system/r5os/issues/3741) (Haiku #19900) asks for the same thing with Ctrl+Alt.

The owner approved this design on 24 Dec 2026. Step 1 has code since that day (section 12); the other steps do not. Nothing is measured yet. File and line numbers are those of `main` at 7910debfea.

Mockup: `docs/design/snap-mockup/`. `index.html` shows every picture, and the PNG files are drawn from it.

| Picture | Shows |
|---|---|
| `left-r5-light.png`, `left-modern-light.png` | To the left edge, square with R5 and round with R5 Modern |
| `corner-modern-dark.png` | To a corner |
| `max-modern-light.png` | Straight up against the top edge |
| `bar-modern-light.png`, `bar-r5-dark.png` | The bar, with a quarter pointed at |
| `bar-below-deskbar.png` | The bar below a Deskbar at the top |
| `compare.png`, `bar-safe-mode.png` | Glass, no blur, and Safe mode |
| `areas.png` | Which part of the screen is divided, for each place of the Deskbar |
| `settings-r5-light.png`, `settings-modern-dark.png` | The Settings page |

## In short

1. **The pointer decides, not the window.** Pointer against an edge: half. Pointer in a corner: quarter. Pointer against the top: maximize, or a layout from the bar.
2. **You always see where the window lands** before you let go, and the program draws itself once, after you let go.
3. **app_server does it,** in the drag code it already has. Programs need no change.
4. **The Deskbar stays free.** One rule gives the area to divide, and Zoom uses the same rule.
5. **Stack & Tile keeps working.** Hold the Windows key while dragging and you get Stack & Tile, without snapping.

## The owner's choices

From #4878 (4 Dec 2026): halves and quarters only; the bar only at the top edge, after 0.3 s; a glass area with an accent border; corners from the theme, passed on by `set_theme()`; Windows key + arrows; two check boxes on Desktop and Deskbar, both on.

Asked with this design (24 Dec 2026):

| # | Question | Choice |
|---|---|---|
| S1 | Windows key + arrows is already used by Stack & Tile and by text fields | The arrows snap, as agreed. Stack & Tile keeps Windows key + Page Up, Page Down and Tab |
| S2 | The page has a box "Window", about the Deskbar, and now gets a box "Windows" | The box "Window" is renamed "Deskbar" |
| S3 | A Deskbar in a corner does not fill its edge | The whole strip stays free. Zoom follows the same rule |
| S4 | The size of a snapped window that is dragged away | It gets its old size back |

## 1. Dragging

All sizes are logical units at 100 %, and grow with the scale (section 9).

**Where.** Only the pointer counts, so a window can still be pushed partly off the screen by a part that is not near the pointer.

| Pointer | Target |
|---|---|
| Within 4 of the left or right edge | That half |
| Within 4 of any edge, and within 64 of a corner | That quarter |
| Within 4 of the top edge, away from the corners | Maximize; after 0.3 s the bar |
| Bottom edge, away from the corners | Nothing |

The edge is that of the screen, also where the Deskbar is. With a Deskbar at the left you push the pointer over the Deskbar to the edge.

**The preview** appears at once when there is a target, and disappears at once when there is none. With "animations" on in Window effects it fades with the times that windows already use (`kOpenAnimation` 150 ms, `kCloseAnimation` 120 ms, `WindowEffectLevels.h`). It shows the frame the window will really get, 6 inside it so the border is visible. It lies above the other windows and below the window you drag.

**The bar** slides in after the pointer has been against the top edge for 0.3 s, also when it stands still. It is 338 by 86, centred in the area, 8 below its top. It has three layouts of 96 by 60: two halves, four quarters, maximized.

- The part you point at has the accent colour, and the preview moves to that place.
- Between the parts, the last part you pointed at stays chosen. Before the first one, the window is maximized.
- The bar stays while the pointer is on it, within 24 of it, or between it and the top edge. Otherwise it goes away and nothing is chosen.
- It lies above everything except the pointer, so the dragged window does not cover it.

**Letting go** on a target moves and sizes the window in one step. Without a target the window stays where it is, as today.

**Escape** removes the preview and the bar. The window keeps following the pointer, and does not snap until the mouse button is released.

**Without snapping:** hold the Windows key (Stack & Tile), or turn the setting off.

**The magnetic edge** (`MagneticBorder.cpp`, a window that sticks for a moment when its border is within 8 of the edge) stays as it is. It moves a window by a few units and never sizes it.

## 2. After snapping

app_server remembers for each snapped window: the place (which half or quarter, or maximized), the screen, and the frame from before. This memory ends when the window closes. It is not stored on disk.

| What you do | What happens |
|---|---|
| Drag it away, more than 16 | It gets its old size back, once, and stays under the pointer. The pointer keeps its place on the tab, or the end of the tab when the old window is narrower |
| Drag it from one edge to another | It snaps to the new place. The frame from before the first snap is kept |
| Resize it by its border | It keeps the new size and is no longer a snapped window |
| The program moves or sizes it | The same |
| Double click on the tab | Minimizes, as today. It comes back in its place |
| Zoom button, maximized by snapping | It gets its old frame back |
| Zoom button, half or quarter | Zoom as today. A second click gives the half or quarter back |

Snapping does not use `B_ZOOM`. Zoom is a hook of the program: Tracker's version, for example, fits the window to its contents. `BWindow::Zoom()` also switches back and forth by comparing sizes with a frame that only the program knows (`fPreviousFrame`, `Window.cpp:1838`). So app_server sizes the window itself, and handles the zoom button of a window that it maximized itself.

## 3. Which windows snap

A window snaps when all of these hold:

- its feel is `B_NORMAL_WINDOW_FEEL`, the same condition as Stack & Tile (`SATWindow.cpp:200`);
- its look is titled or document, so it has a tab;
- it can be moved, and can be resized in both directions;
- its smallest size fits in the area of the screen.

So alerts, modal and floating windows, panels, menus, windows without a border, the Deskbar, the desktop and full-screen programs never snap. Dragging one shows no preview and no bar.

**A window that cannot become that small** still snaps. It takes its smallest size, against the edge or corner you chose. Settings, at least 910 wide, on a screen of 1280 becomes 910 wide at the left. A window with a largest size below the target does the same with that size. The preview shows this real size, so there is no surprise.

A program that asks for steps in its size (`SetWindowAlignment()`) can end a few units short of the edge. That is accepted.

## 4. The area, and the Deskbar

**The rule (S3).** The area is the screen minus the whole strip along the edge where the Deskbar is, with 2 units between, as Zoom has now. `areas.png` shows every case.

| Deskbar | Strip kept free |
|---|---|
| Vertical, in a corner | The full height at that side |
| Horizontal | The full width at the top or bottom |
| Compact, in a corner | The full width at the top or bottom |
| Auto-hide or auto-raise | None: the Deskbar moves out of the way |
| Always on top | As for the same Deskbar without it |

**One implementation, in app_server.** It already has the frames of the screens and of the Deskbar's window. The one thing it does not know is which edge the Deskbar keeps. Deskbar tells it, with one new message next to `set_window_shadow()`: its window, the edge (left, right, top, bottom or none), and the margin of a floating Deskbar. Deskbar sends it at start and when its place, layout, auto-hide or auto-raise changes. app_server accepts it only from a Deskbar window, checked by signature as `Desktop::_ScreenChanged()` does now. The strip follows from the size of the window and that margin, so it stays right when the Deskbar grows, and also just after a change of the resolution or the scale, when the Deskbar is not at its new place yet. All of it is in logical units.

**One call in libr5ui:** `status_t r5_screen_work_area(screen_id id, BRect* _area)`, added at the end of `R5UI.h` and described in `docs/LIBR5.md`. It asks app_server. Without a Deskbar on that screen it gives the screen's frame.

**Who uses it**

- Snapping, inside app_server.
- `BWindow::Zoom()`. libbe does not link libr5ui, so it sends the same question to app_server itself. This replaces its own rule with six Deskbar cases (`Window.cpp:1772`), and changes the result in five cases. Today a zoomed window goes under a compact Deskbar at the top right, and under a vertical Deskbar that is always on top; both strips are now kept free. For a horizontal or compact Deskbar with auto-raise, Zoom keeps the strip free today, and no longer does. A window that is not tall enough to fill the area, and fits below the Deskbar, took the full width; now the strip stays free there too. On a second screen the Deskbar of the first one was subtracted; now that screen is filled whole. Programs with a Zoom of their own that went to the edge of the screen (Tracker, Mail, ShowImage and others, listed in `CHANGELOG.md`) use the same area. Holding Shift still zooms over the Deskbar.
- Not Tracker's icon grid (#4877). That asks something else: is this one spot covered? `BPoseView::IsValidLocation()` (`PoseView.cpp:4378`) uses the exact Deskbar frame, so icons may stand next to a Deskbar in the strip. That stays.

**When something changes** while windows are snapped (another resolution, a Deskbar that moves, auto-hide on or off), app_server gives each snapped window its place in the new area. A window whose smallest size no longer fits keeps its frame, moved onto the screen as today, and is no longer snapped.

## 5. More screens and workspaces

- An edge counts only when there is no screen on the other side of it at the pointer. Between two screens the pointer moves on and nothing happens. Screens of different height have an outer edge where the other screen ends.
- Every screen has its own area. Only the screen with the Deskbar loses a strip. The bar opens on the screen with the pointer.
- When a screen is unplugged, its windows move as they do now (`Desktop::_R5RescueWindows()`) and are no longer snapped.
- A window has one size on all its workspaces, so a window that is on more than one is snapped on all of them. When a workspace has another resolution, its snapped windows are laid out for it when it is shown.
- Switching workspace during a drag works as today. A preview or bar that is open goes away, and the next movement decides again.

## 6. Keyboard (S1)

| Keys | Result |
|---|---|
| Windows key + Left, Right | That half |
| Windows key + Up | Maximize |
| Windows key + Down | The frame from before snapping |

The window with the focus is meant. Quarters have no key in this round. The Windows key is Haiku's Option key; app_server looks at `B_OPTION_KEY` without another modifier, so another keymap keeps working. The right Windows key is Command in the default keymap, but Stack & Tile accepts it by its key code (`kRightOptionKey`). Snapping accepts it in the same way, so that both keys do the same.

**What uses these keys now**

| Where | Keys | After |
|---|---|---|
| Stack & Tile (`StackAndTile.cpp`, `KeyPressed()`) | Up, Down: previous, next group. A single window counts as a group, so this switches between all windows | Page Up and Page Down do exactly the same, in the same `case` |
| Stack & Tile | Left, Right: previous, next tab of a group | Unchanged when the window is in a group of two or more. Tab also goes to the next one |
| Text fields (`TextView.cpp`, `_HandleArrowKey()`) | Left, Right: one word. Shift: select a word | Alt + Left or Right does the same, in the same condition. With Shift nothing changes |
| Switch workspace (`SwitchWorkspaceInputFilter.cpp`) | Ctrl+Alt+arrows | Unchanged. This is why the keys of #3741 are not used |
| Shortcuts (`R5DefaultShortcuts.h`) | None of these keys by default | A shortcut that a person made comes first, because it is handled in input_server |

A key that snapping does not use goes on as today: the window cannot snap, it has no frame to restore, or the setting is off. With "Snap windows to screen edges" off, the arrows are Stack & Tile's again.

From reading the code: `KeyPressed()` turns the Stack & Tile key off when Shift is added, so Windows key + Shift + Tab may not go to the previous tab. That is not tested, and not part of this design. Left and Right in a group stay, so nothing is lost.

## 7. Stack & Tile

It stays as it is. The code gets one read-only question, "is this window tiled to another?", and no other change.

- With the Windows key down during a drag, Stack & Tile works and snapping does not. Pressing the key during a drag removes the preview.
- **Windows tiled side by side** move together, as today, and do not snap. A half for one of them would pull at the others.
- **Windows stacked as tabs** share one frame, and snap together as one window.
- A snapped window that is then added to a group is no longer a snapped window.

## 8. Drawing

One picture, made once, for all ways of drawing: app_server draws the bar and the border with its own `DrawingEngine` into a bitmap, in the theme's colours. It draws again only when another part is pointed at, or the theme changes.

| | Area | Bar |
|---|---|---|
| With a GPU | Blur of what is below, a see-through panel colour, 2 wide border in the accent colour | Glass, with the full window shadow |
| Without a GPU (Lavapipe, Skia on the CPU) | The same | The same |
| Without a GPU, when the blur is too slow | No blur | Opaque panel colour, with the shadow |
| Safe mode (Painter) | Half see-through, the same border, square, no animation | Opaque, a line round it, square, no shadow |

The colours are `ui_color()` values: panel background, control highlight for the accent, control border for the parts. The blur and shadow follow the chosen strength (`window_glass_for()`, `window_shadow_for()`). With frosted glass off in Window effects, the "no blur" row applies.

**With the compositor.** `Compositor::ClippingChanged()` (`Compositor.cpp:1595`) makes the list of layers from the windows. Two layers without a window are added: the area right below the dragged window, and the bar on top. They use the glass, shadow and corner passes that exist (`_RecordGlass()`, `_RecordShadow()`, `_RecordCorners()`). A layer without an `Entry` of a window is new, and is the largest part of the work here.

- No window is resized during the drag, so no program is asked to draw. Moving a window is only composing (`Desktop::_MoveWindowComposed()`).
- The blur of the area is kept (`_EnsureGlassCache()`), and made again only when something below it changes. The dragged window is above it, so dragging does not change it.
- The bar lies over the dragged window, so its blur changes with each step. It is 338 by 86.

**With Painter.** There are no layers. Painter draws in a back buffer that is copied to the screen, and the software pointer is mixed in during that copy (`HWInterface::CopyBackToFront()`, `_DrawCursor()`, `HWInterface.cpp:378`, `:577`). The area and the bar are mixed in at the same point, before the pointer. The back buffer stays clean, so removing them is copying again, and no window draws. In this mode the area lies over the dragged window too, because the back buffer holds one finished picture.

**Lavapipe.** #4878 asks that dragging stays smooth. Step 4 measures the time per frame during a drag on the same computer, with and without the preview. The brief of that step sets the limit. If the blur does not meet it, Lavapipe gets the "no blur" row, decided once in the way `OutlineResize()` is.

**Corners.** libr5ui passes on two numbers, the panel (10) and the control (7) of `theme_corner_radius()`, or 0 for a square theme. app_server keeps them in its appearance file. Three things to get right:

- The value goes to app_server **at 12 points**, and app_server multiplies by its own font size / 12, as the decorators do. `theme_corner_radius()` gives the value at the current font size, which would be wrong after a change on the Fonts page.
- `set_theme()` is not the only place that changes the controls. The Appearance settings call `set_control_look()` themselves (`LookAndFeelSettingsView.cpp:434`). Both use one libr5ui function that sends the numbers.
- Someone who already uses R5 Modern has no stored numbers after an update. app_server then says "not set", and Deskbar calls that same function once at start.

Safe mode ignores the numbers.

## 9. Scaling and touch

**Scaling** (`SCALING.md`). Every size here is in logical units, and app_server multiplies. Halves are split on a whole unit: left gets the rounded-down half, right gets the rest. Neighbouring edges then round to the same real pixel, so there is no gap at 125 %. The drag code gets logical points already. The bitmap of the bar is made at the real size, and the blur, shadow and corners go through the same factor as those of windows. No file of the scaling work is changed by this design. Build step 4 after scaling phase 1 has landed, because both change the compositor's layers.

**Touch** (`TOUCH.md`), later: a finger on a tab drags at once, so snapping works, but 4 units is too narrow for a finger, and the finger covers the part it points at. That needs a distance in millimetres and larger layouts, with the Touch use sizes.

## 10. Settings

Page Desktop and Deskbar, a new box under Icons:

> **Windows**
> ☑ Snap windows to screen edges
> ☑ Show layouts at the top edge

- The first box turns everything off, keys included. Then the second one is gray. With only the second off, the top edge maximizes, without the bar.
- A change works at once. Revert puts back the values from when the page was opened, Defaults turns both on. The page is not locked.
- **The box "Window" is renamed "Deskbar" (S2).** This changes one word in `AGENTS.md` ("Settings window", the bold box titles) and in `docs/SETTINGS.md`, in the pull request that builds it. The page's description, the list and the order stay as they are.
- **It fits** 1030 by 610 at font 12 without a scroll bar, measured on a picture of the real page. The box Deskbar has an empty strip of 12 at its end, which goes (the extra glue and its spacing, `DeskbarModule.cpp:945`). The column then ends 7 above the end of the page.

**Where it is kept.** In app_server's `appearance` file of the signed-in person, next to the window effects (`DesktopSettings.cpp:738`). libr5ui gets `window_snapping()` and `set_window_snapping()`, in the shape of `window_effects()` and `set_window_effects()`: one number with a flag for each check box. Missing keys mean on. It is not part of a theme.

## 11. Inventory

| Piece | What exists | What is missing |
|---|---|---|
| Dragging a window | `DragState`, `DefaultWindowBehaviour.cpp:219` | The target from the pointer; letting go; old size back |
| 0.3 s with a pointer that stands still | `DelayedMessage`, `haiku/src/servers/app/DelayedMessage.h:68` | A message to the desktop, dropped when the drag changed |
| Escape during a drag | `KeyboardFilter::Filter()`, `Desktop.cpp:492`; `Desktop::KeyEvent()`, `:1419` passes modifiers to the window | Passing Escape to the drag |
| Arrow keys | `Desktop::KeyEvent()`, before the listeners | The four keys (section 6) |
| Move and size, with the limits | `Desktop::MoveWindowBy()`, `ResizeWindowBy()`, `Desktop.cpp:2379`, `:2501`; `Window::GetSizeLimits()` | Both in one step, for a frame with border and tab |
| Frame with tab and border | `Decorator::GetFootprint()` | – |
| Zoom button | `ServerWindow::NotifyZoom()`, `ServerWindow.cpp:564` | The case "maximized by snapping" |
| Stacked tabs | `Window::TopLayerStackWindow()`, `Window.h:394` | – |
| Tiled windows | `SATWindow::PositionManagedBySAT()` | One read-only question in `StackAndTile` |
| Screens | `VirtualScreen::ScreenFrameAt()`, `VirtualScreen.h:67` | "Is this an outer edge?" |
| Change of layout | `Desktop::_ScreenChanged()`, `Desktop.cpp:5049` | Laying out the snapped windows again |
| Screen minus the Deskbar | Three separate rules: `BWindow::Zoom()` (`Window.cpp:1754`), `IsValidLocation()` (`PoseView.cpp:4378`), and a TODO in `MagneticBorder.cpp` | One rule in app_server, `r5_screen_work_area()`, and the edge from Deskbar |
| Glass, shadow, corners | `CompositorEffects.cpp:1297`, `:1124`, `:1431` | Layers without a window |
| Kept blur | `_EnsureGlassCache()`, `CompositorEffects.cpp:472` | – |
| Picture of the bar | `BitmapDrawingEngine`, `haiku/src/servers/app/drawing/BitmapDrawingEngine.h:13` | The drawing of bar and border |
| Safe mode | `HWInterface::CopyBackToFront()`, `HWInterface.cpp:378` | Mixing in a picture before the pointer |
| Theme corners | `theme_corner_radius()`, `Themes.cpp:1263`; `set_theme()`, `:939` | Passing them to app_server |
| Setting | `set_window_effects()`, `WindowEffects.cpp`; `DesktopSettings.cpp:738` | The same pair for snapping |
| Settings box | `BBox` and `BCheckBox`, as the box Icons, `DeskbarModule.cpp:951` | The box Windows; the new name Deskbar |

No new control or view class is needed. Two other ways were left out:

- **A program that shows the area and the bar in real windows,** like the on-screen level. It would get glass and corners for free, but each step of a drag then waits for another program.
- **Resizing the window while you drag,** instead of a preview. Every program would have to draw during the drag.

## 12. Steps

Each step is a pull request of its own and useful by itself. Steps 1 and 2 are independent. Each brief starts with its own inventory check, since other work also changes app_server.

| Step | What | QEMU | A real computer |
|---|---|---|---|
| 1 | **The area** (code of 24 Dec 2026). The edge message from Deskbar, `r5_screen_work_area()`, Zoom uses it. `docs/LIBR5.md`, R5Book | Zoom with every case of `areas.png`; always on top, auto-hide, auto-raise; Shift + Zoom; a Deskbar that grows | – |
| 2 | **The setting.** `window_snapping()`, the box Windows, the name Deskbar, `AGENTS.md`, `docs/SETTINGS.md`. Merged together with step 3, so that no check box is shown that does nothing | Fits 1030 by 610; Revert, Defaults; kept after signing in again; another person has their own | – |
| 3 | **Snapping without a picture,** plus the keys. Halves, quarters, maximize; old size; zoom button; limits; Stack & Tile; changes of screen and Deskbar | The list below. Also in Safe mode | – |
| 4 | **The preview area,** with the compositor and with Painter; theme corners; Escape | R5, R5 Modern, Classic; light and dark; effects off; Safe mode; change of font size and theme; time per frame on Lavapipe | Smooth with a GPU; Lavapipe speed on a real processor |
| 5 | **The bar** at the top edge | Pointer that stands still; each part; leaving the bar; a Deskbar at the top; the second check box | How 0.3 s and the distances feel |

**Test list of step 3**

1. Each edge and corner, with a Deskbar at each place. The two halves touch and do not overlap.
2. Drag away: old size, and the pointer is still on the tab. Edge to edge, then away.
3. Resize by the border, minimize and back, zoom button twice, for a half and for maximized.
4. A window that cannot be resized, an alert, a floating window, a menu, a full-screen program: nothing happens.
5. Settings (at least 910 wide) to the left edge of a screen of 1280, and to a corner.
6. Two stacked tabs, two tiled windows, Windows key pressed before and during a drag.
7. Another resolution, Deskbar moved, auto-hide on, with four snapped windows.
8. The four keys; Page Up, Page Down and Tab with the Windows key; Alt + arrows in a text field; Ctrl+Alt+arrows for the workspace.
9. The setting off: everything as before, arrows of Stack & Tile too.
10. Two screens next to each other, of different height, and one unplugged. If QEMU cannot give two screens to the desktop, this goes on the stick.
11. Letting go outside every edge, 100 times by script: no window changes size.

ARM64 and RISC-V use the same code. Each needs its own boot before it is called working there.

## 13. Later

From #4878: snap assist (small pictures of your other windows to fill the rest), thirds and other layouts for wide screens, and the layouts from the zoom button. From this design: quarters by key, making both halves larger or smaller together, and sizes for a finger. None of these are part of the steps above.
