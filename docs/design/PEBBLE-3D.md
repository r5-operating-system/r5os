<!--
  SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
  SPDX-License-Identifier: MIT
-->

# Pebble 3D (design)

Status: design, 13 Dec 2026. No R5 C++ yet. The owner's "bouw het" comes before any build.

Pebble 3D is a demo app in Demos, next to VulkanTeapot and GLTeapot. It shows the R5 wave pebble as a glass stone on Vulkan. The stones float as if in space: they drift, turn and bounce off the window edges, and never come to rest. You can grab one and throw it. A click adds another pebble, and the pebbles knock into each other.

Playable mockup: `docs/design/pebble3d-mockup/index.html`. To open it, serve the repository root, because the page reads the stone from `distro/artwork/` (see "The mockup"):

```
py -m http.server 8000
```

Then open `http://localhost:8000/docs/design/pebble3d-mockup/`.

## The owner's choices (13 Dec 2026)

1. **Its own demo app** in Demos. Not a screen saver, and not part of the system UI.
2. **A real pebble.** The outline comes from the one source (`distro/artwork/r5-symbol.hvif`, written by `scripts/generate-r5-artwork.py`). It is made thick and rounded like a smooth stone. The owner first said the wave is relief, then (13 Dec 2026, after the first mockup) that the drop must be open: a hole through the stone, as in the flat pebble.
3. **Glass and light.** Glossy, a little see-through, lit, with a soft shadow on the floor. This is an exception to "The pebble" in `AGENTS.md` (no gloss, no shadow, only a fade), and it holds for this demo only (see "The exception").
4. **All four behaviours:** bouncing off the window edges with some squash; grab with the mouse or a finger and throw, so the pebble flies off at the speed of the drag; spin and roll from how it is hit; click to add more pebbles, which collide with each other.
5. **In space, never at rest** (added while trying the mockup, 13 Dec 2026): "bigger", "they may keep moving after they fall", "not that they ever lie still", "as if they are in space". So there is no gravity by default, and the pebbles keep drifting. The first choice had gravity, so a Gravity button brings it back (question 12).

## What you see and do

- The window is a small room seen from the front: a floor, a back wall, and invisible side walls and ceiling at the window edges. When the window is resized, the walls move with the edges.
- At the start, three pebbles float in the room, each drifting in its own direction and turning slowly. Bounces lose a little energy, so a pebble that got slower than its cruising speed (2.2 m/s, turning at least 1.2 rad/s) is gently brought back up to it, in the direction it already goes. Nothing ever comes to rest.
- **Drag** a pebble to carry it. It hangs from the point you grabbed, so it swings and turns. **Let go** and it keeps the speed and spin of your hand.
- **Click** on empty space to add a new pebble there; it drifts off. **Click** a pebble to give it a push and a spin.
- **Gravity** (button; a key G in the app) turns gravity on and off. With gravity the pebbles fall, bounce and come to rest, as in the first design.
- **R** starts over. **Space** adds a pebble (not in the mockup).
- A hard hit squashes the pebble a little along the direction of the hit, and it wobbles back. Only the picture squashes; the physics shape stays rigid.
- A small overlay in the top-left corner shows the frame rate: frames shown on the screen per second and the time between them in ms. F turns it off (see "Frame rate").

## The stone from the one source

`scripts/generate-r5-artwork.py` now also writes `distro/artwork/r5-pebble-3d.json`, from the same `r5-full` path of `r5-symbol.svg` that the HVIF comes from. `--install` writes it, and `--check` regenerates it and compares the hash like the other artwork. The coordinates are not copied anywhere: the mockup reads this file, and the app gets a generated header (see "In the app").

How the generator makes the stone (`pebble_3d_json()`):

1. It samples the two rings of `r5-full`: the outline and the wave (the drop).
2. **The drop is a hole through the stone**, as in the flat pebble (owner, 13 Dec 2026). The stone is everything inside the outline and outside the drop.
3. On a square grid of 1.25 units it computes, for each point, the distance to the nearest edge: the outline or the edge of the hole. The height is a quarter ellipse of that distance: 0 on an edge, rising over 12 units to a half thickness of 8. So both the outer edge and the edge of the hole are rounded, like a worn stone with a hole in it.
4. The grid is cut along both edges (marching squares; each crossing is found by halving the grid edge 12 times on the real outline). The cut points are the rim: height 0, shared by the front and the back.
5. The back face is the front face mirrored.

The stone is about 84 units across and at most 16 thick, so it reads as a flat beach stone and not as a ring. The constants are at the top of that block in the generator (`PEBBLE_3D_*`). A different shape is a change there, then `--install` in WSL and `--check`, as for any pebble change.

### The mesh file

`r5-pebble-3d.json`, format 2, 168 KB. All lengths are in SVG units (0 to 100, y points down). Height is towards the viewer.

| Key | Meaning |
|---|---|
| `rim` | R, the number of rim vertices: they come first in `front_vertices` and have height 0 |
| `front_vertices` | `[x, y, h]` for each vertex of the front face (3010) |
| `front_triangles` | three vertex indices per triangle (5578 triangles). Seen from the front with y pointing up, each turns counter-clockwise |
| `outline`, `wave` | the two edges as points, for a flat picture, a check or the physics hull; the mesh does not need them |

A consumer builds the closed stone in three steps: (1) take the front vertices, with y negated for a y-up world; (2) add a back vertex `[x, y, −h]` for every vertex after the first R, so back vertex of `i` is `i` when `i < R`, otherwise `V + i − R` (V is the number of front vertices); (3) add every front triangle `(a, b, c)` once more as `(back(a), back(c), back(b))`. Normals are the smooth vertex normals. The only open edges of the front face are rim edges, so the result is closed. The mockup's `buildGeometry()` is the reference.

### In the app

The app does not read the JSON at run time. The generator gets a second output, `distro/desktop/headers/private/interface/R5Pebble3D.h`, next to `R5Pebble.h` and written by the same function: the same vertices and triangles as `static const` arrays, plus an inline function that adds the back face as above. `--check` compares it. `scripts/check-pr-policy.py` gets that path in its `exact` list, the way `R5Pebble.h` is there, so a header edited by hand fails the pull request. Like `R5Pebble.h`, it holds GPL-3.0-or-later artwork, and the app compiles it in. The app's own source stays MIT.

`pebble-one-source` keeps passing. The JSON lies in `distro/artwork/`, which the check skips. The header holds points sampled by the generator, not the SVG's control points (which the check looks for) or HVIF bytes. And the mockup is outside `distro/`.

## Rendering on Vulkan

### Where to start: VulkanTeapot or something outside?

The owner asked (13 Dec) whether there are better starting points than VulkanTeapot, preferably MIT. Licences checked through the GitHub API on 13 Dec 2026:

| Project | Licence | What we would take | Advice |
|---|---|---|---|
| VulkanTeapot `--window` (`distro/apps/vulkanteapot/VulkanWindow.cpp`) | MIT (R5) | the R5 window surface (`VK_USE_PLATFORM_VIEW_RFIVE`), swapchain, choice of device, render thread | **Start here** for the window path. It is the only code that already runs on R5's WSI, on RADV and Lavapipe. No outside project knows R5's surface. |
| Sascha Willems, `SaschaWillems/Vulkan` | MIT | the techniques and shaders of `pbribl` (image-based light: irradiance, prefiltered map, BRDF table), `shadowmapping`, `instancing`, `offscreen` | **Take the shaders and the IBL setup**, credited. Not its framework (no Haiku back end). Its assets are a separate set with other licences, so take none of them. |
| Sascha Willems, `Vulkan-glTF-PBR` | MIT | the glTF PBR shader with the Khronos reference lighting | A good second reference for the glass and clearcoat shader. |
| `vblanco20-1/vulkan-guide` (vkguide) | MIT | structure of a small renderer: frames in flight, buffers | Reading only. We do not need it as code. |
| `charles-lunarg/vk-bootstrap` | MIT | instance and device setup | Not needed: VulkanWindow.cpp already does this for R5, and vk-bootstrap does not know R5's surface. |
| `GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator` (VMA) | MIT | memory allocation | Not needed for a few dozen buffers. Keep the teapot's `memory_type()`. (Its licence is already in `LICENSES/` for another part of R5.) |
| `zeux/volk` | MIT | loader without linking | Not needed. |
| `KhronosGroup/Vulkan-Samples` | Apache-2.0 | | Reading only. Copied code would bring Apache-2.0 notice duties into an MIT app. |
| Google Filament | Apache-2.0 | how real-time glass is done (screen-space refraction) | Reading only, for the same reason. |
| three.js | MIT | its transmission shader idea; used in the mockup | The mockup already shows what it does. The idea carries over to GLSL. |

**Advice:** the window and swapchain path from VulkanTeapot, the lighting shaders from Sascha Willems (MIT, credited in the source and in `THIRD_PARTY_NOTICES.md` if code is copied), and Jolt for physics (below). The app's source stays MIT.

### The window and the frame loop

- The app opens a `BWindow` with one `BView` and creates the R5 surface for that view, like VulkanTeapot `--window`.
- **Present mode:** MAILBOX when the surface offers it and the WSI offers `VK_KHR_present_wait` (see "Frame rate"), otherwise FIFO. R5's WSI offers MAILBOX and IMMEDIATE, but VulkanTeapot hardcodes FIFO (`VulkanWindow.cpp:217`; see the side note `TEAPOT-FPS.md` of 13 Dec). On R5, FIFO currently follows a 60 Hz timer, not the screen (radeon_hd has no retrace signal yet). MAILBOX shows the newest picture without waiting for that timer.
- **In space, it always draws.** The pebbles never rest, so the app presents every frame. That is why FIFO is the default (see "Frame rate"): at 60 Hz the load stays low. With gravity on, when every body sleeps (Jolt puts resting bodies to sleep) and nobody drags, the render thread waits on a semaphore until input or a resize comes in, so pebbles lying on the floor cost no CPU or GPU.
- **Device:** the teapot's `device_rank()` picks a GPU before a CPU device. Without a GPU the same code runs on Lavapipe.
- **Physics on frame time:** a fixed step of 1/120 s, fed by `system_time()` between frames, at most 0.1 s per frame. The picture is drawn at the state between the last two steps. A pebble flies at the same speed at 30 fps on Lavapipe and at 1000 fps on RADV.

### Frame rate

The owner asked for a frame-rate counter (13 Dec 2026), measured honestly: frames that reached the screen, not frames drawn. VulkanTeapot's title counter counts frames drawn, many of which never reach the screen (side note `TEAPOT-FPS.md`, 13 Dec).

What it shows: `60 fps  16.7 ms`. The first number is the frames shown on the screen per second. The second is the average time between two shown frames, over the same half second. Both are updated twice a second.

How the app knows a frame was shown:
- **With FIFO, every present is shown**, once and in order: that is what FIFO means. So with FIFO the app counts the presents that returned `VK_SUCCESS` or `VK_SUBOPTIMAL_KHR`, and that count is the shown count.
- **With MAILBOX it is not.** A newer present replaces one that was not shown yet. R5's WSI sends each present to app_server (`AS_R5_SHARE_PRESENT`), and app_server composes on its own clock (60 Hz now, because radeon_hd has no retrace signal yet). Presents between two compositions are never seen.
- **So MAILBOX only together with an honest count.** The R5 WSI gets `VK_KHR_present_id` and `VK_KHR_present_wait`: app_server reports which present id each composition took, and `vkWaitForPresentKHR` returns once that id was shown (or replaced). The counter then counts the ids that were shown. This is an additive WSI change and needs its own brief. Until the WSI offers these two extensions, Pebble 3D uses FIFO. That changes "MAILBOX when offered" under "The window and the frame loop": MAILBOX when offered **and** `present_wait` is offered.
- **When everything rests** (only with gravity on), the app draws nothing (see above), and the overlay says `resting` instead of a number. A frame rate of 0 would look like a fault.
- Not shown: the time the CPU and GPU spend on one frame. Under FIFO that is much less than 16.7 ms and says little about what you see. It can be a second line later (GPU timestamps), if the owner wants it.

How it looks (question 11): a small dark pill in the **top-left corner** of the picture, 10 pixels from the edges. White monospace digits (the system's fixed font) on black at 45 % opacity, so the digits do not jump and the pill reads on both a light and a dark background. The pebbles fly under it; it takes no clicks. The app draws it as a small texture made with `BFont` into a `BBitmap` twice a second, so it uses the system font without a font atlas in the shader.

Turning it off: the key **F**, and an item "Show frame rate" in the context menu (right click), with a check mark. On by default, because it is a demo. The choice is kept in `~/config/settings/Pebble3D` (`B_USER_SETTINGS_DIRECTORY`).

The mockup does the same in the browser: it counts the calls of `requestAnimationFrame`, which the browser makes once for each picture it shows, and does not clamp the interval. With the browser pane hidden it shows `1 fps  1000 ms`, because a hidden page gets one picture a second. That is the honest number.

### Drawing

Per frame, everything on the GPU:

1. **Shadow.** The pebbles are drawn from above into a small texture (256²), which is blurred twice and laid on the floor as a soft contact shadow, as three.js `ContactShadows` does. This works on Lavapipe as well. A shadow map from the sun is an option on RADV only (question 7).
2. **The room.** Floor and back wall into a colour image.
3. **The pebbles**, instanced: one mesh, one model matrix per pebble (with the squash in it). Lighting:
   - GGX light with a clearcoat lobe (Sascha Willems `pbribl`, Khronos reference);
   - image-based light from a small studio environment that is prefiltered once at start, in a compute or render pass;
   - transmission: the colour image from step 2 is sampled behind the pebble, offset by the normal and the thickness (index 1.47), and tinted with the glass colour. That is the "a little see-through" look;
   - colour: the brand gradient of the SVG (blue, light blue, green, yellow along the diagonal), as vertex colours from the same outline coordinates.
4. **4× MSAA** when the device has it.

On Lavapipe: no MSAA, a smaller blur, and at most 12 pebbles. These are not separate code paths, only numbers chosen at start.

## Physics: Jolt or our own

| | Jolt Physics | A small integrator of our own |
|---|---|---|
| Licence | MIT. SPDX `MIT`, "Copyright 2021 Jorrit Rouwe" (`LICENSE` in `jrouwe/JoltPhysics`, checked 13 Dec 2026). Latest release v5.7.0 | MIT, ours |
| Shape | `ConvexHullShape` from the stone's vertices with a convex radius, so the edge is truly round. The hull fills the hole, which only matters if another pebble could pass through it; at this size none can | We have to write disc against disc (GJK and EPA, or a special case) and disc against plane |
| Fast throws | `EMotionQuality::LinearCast`: a thrown pebble does not pass through a wall or another pebble | We have to write sweeping or substeps ourselves |
| Stacking, rest, sleep | Stable stacking, warm starting, sleeping bodies (for the gravity mode) | Making pebbles lie still without jitter is the hard part of a solver |
| Size | Large (about 60k lines), C++17, CMake ≥ 3.20 | About 1000 to 1500 lines, but all of it ours to fix |
| R5 port | Not in HaikuPorts (box2d and ode are). `Jolt/Core/Core.h` has no Haiku branch and stops at `#error Unknown platform`. Expect a small patch: treat `__HAIKU__` like the BSD branch, and check `Semaphore.h`. x86_64, aarch64 and riscv64 are all supported CPUs | Nothing to port |

**Advice: Jolt.** Even in space, fast throws and many pebbles hitting each other need good contacts. With gravity, stacking and resting are needed too. These are exactly what a physics engine gets right after years of work, and they are where an integrator of our own would cost the most rounds. The licence fits an MIT app.

How we would build it:
- An R5 recipe in this repository, like Mesa's: `joltphysics-5.7.0`, built with CMake as a static library (`JPH_BUILD_SHARED_LIBS=OFF`), plus the Haiku platform patch. The app links it statically, so we promise no shared-library ABI. A `_devel` package installs the headers and the CMake config (`find_package(Jolt)`).
- Offering the Haiku patch to Jolt is the owner's call. This is not a Haiku project, so the Haiku rule does not apply, but Jolt's own contribution rules need a check first.
- Line for `THIRD_PARTY_NOTICES.md` (proposal). The licence text with Jolt's copyright line goes in `LICENSES/JoltPhysics-MIT.txt`, the way `LICENSES/WordCraft-MIT.txt` holds WordCraft's:

  > ### Jolt Physics
  > Pebble 3D (Demos) links Jolt Physics 5.7.0, a rigid body physics library. Copyright 2021 Jorrit Rouwe. MIT. Source: https://github.com/jrouwe/JoltPhysics. Built by the R5 recipe `joltphysics` with a small patch for R5 (platform detection).

  Settings › About R5 › License info then needs a Jolt entry in `distro/about/licenses.txt` (the `license-info` check).

Settings for the pebbles: about 1.8 m across, mass 1, restitution 0.9 against the walls and 0.88 between pebbles, friction 0.08, almost no damping, no sleeping in space, and the cruising speed above. With gravity on: 18 m/s², a bit stronger than real, because a pebble this size falling at 9.8 looks slow. These match the mockup. Jolt keeps a body awake with `BodyInterface::ActivateBody`, and the cruise is a small velocity correction before each step.

## Input, the Haiku way

- The `BView` handles `MouseDown()`, `MouseMoved()` and `MouseUp()`. In `MouseDown()` it calls `SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY)`, so the drag keeps coming when the pointer leaves the window, and only the newest position counts.
- A touch screen on R5 reaches an app as an absolute pointer: `B_MOUSE_DOWN` and `B_MOUSE_MOVED` like a mouse (`docs/DISPLAY-CORE.md`, "Pointer at start and absolute devices"). So a finger works with the same code. Haiku has no multi-touch messages, so it is one pebble at a time. The mockup in a browser lets each finger grab its own pebble; the app will not do that.
- Grab: a ray from the camera through the pointer, tested against each pebble's hull (Jolt `NarrowPhaseQuery::CastRay`). Hit: a kinematic handle body at the hit point, joined to the pebble with a point constraint. The pointer moves the handle on the plane through the hit point that faces the camera. The handle's speed comes from the `when` of the mouse messages, not from the frame time, so the throw has the speed of the hand.
- Let go: remove the constraint. The pebble keeps the linear and angular speed it has. A click (under 5 pixels and 300 ms) on a pebble gives a push with a spin; on empty space it adds a pebble there.
- Keys in `KeyDown()`: R starts over, Space adds a pebble.
- Resize: `FrameResized()` moves the walls to the new edges and pushes pebbles that are now outside back in. Optional: `FrameMoved()` shakes the pebbles when the window moves (question 9).

## Where it lives

- Source `distro/apps/pebble3d/` (MIT, SPDX header, "R5 Operating System Contributors"), built with the `Application` rule like VulkanTeapot, installed in Demos.
- Signature `application/x-vnd.R5-Pebble3D`.
- Shaders as GLSL next to the source, compiled to SPIR-V headers the way `teapot_spv.h` is, with the command written down.
- The app icon (question 10) must not copy the pebble's HVIF bytes into the `.rdef`: `pebble-one-source` would fail. If the icon is the pebble, the generator writes that resource, as it does for About R5.

## The exception (proposal for AGENTS.md)

The lead asks the owner. Proposed sentence, to add at the end of the "The pebble" section of `AGENTS.md`:

> Exception (owner, 13 Dec 2026): the demo Pebble 3D (`distro/apps/pebble3d`, `docs/design/PEBBLE-3D.md`) shows the pebble as a glass stone in 3D, with gloss, a floor shadow and movement (falling, bouncing, throwing, spinning), and its mesh comes from the same generator (`r5-pebble-3d.json` and `R5Pebble3D.h`, checked by `--check`); this exception holds for that demo only, and everywhere else the pebble stays flat, without gloss or shadow, and only fades.

And the same exception in a line under "The pebble" in `docs/ICONS.md`.

## The mockup

`docs/design/pebble3d-mockup/index.html`, one page with no build step. It reads `distro/artwork/r5-pebble-3d.json` with `fetch()` and holds no pebble coordinates. That is also why it must be served from the repository root: a browser does not let a page opened as a file read another file.

Vendored next to it, not loaded from a CDN, each with its licence file:
- `vendor/three/`: three.js r187 (`three.module.js`, `three.core.js`, `RoomEnvironment.js`), MIT, © three.js authors;
- `vendor/cannon-es/`: cannon-es 0.20.0, MIT, © cannon.js authors.

These two are only for the mockup. They are not in any image, so they need no line in `THIRD_PARTY_NOTICES.md` (like the other files in `docs/design/`).

The mockup uses cannon-es, not Jolt. Its pebble is a flat cylinder with a ring of spheres around it (a disc with a round edge). It feels close to what Jolt with a rounded hull will do. The buttons try out questions 1, 2 and 11 (F also hides the frame rate). The hull in the mockup also fills the hole.

Tested on 13 Dec 2026 in the desktop app's own browser (Chromium, WebGL 2, 60 fps with the pane in view): the stone loads from the generator file, pebbles drift and turn without ever stopping and bounce off the edges, with gravity on they fall and rest with a soft shadow, dragging carries a pebble and letting go throws it, clicking adds pebbles, and the buttons switch the glass and the background. Not tried: touch on a real touch screen, and a GPU at full speed.

## Steps after "bouw het"

1. Generator: `R5Pebble3D.h` next to the JSON, plus the `exact` entry in `check-pr-policy.py`. `--check` and the policy check pass.
2. Recipe `joltphysics` with the Haiku patch, built for x86_64. Notices and License info entries.
3. The app: window, swapchain (FIFO; MAILBOX after the WSI step below), mesh, plain lighting, Jolt, drag and throw, the frame-rate overlay.
3b. Separate brief: `VK_KHR_present_id` and `VK_KHR_present_wait` in the R5 WSI, with app_server reporting the composed present id. Only then MAILBOX in Pebble 3D. The lead builds it and tries it in QEMU (Lavapipe).
4. The glass: IBL, clearcoat, transmission, contact shadow, squash.
5. The lead tries it on the reference machine (RADV) and records the frame rate on Lavapipe and RADV in `CHANGELOG.md`.

Not in this design: aarch64 and riscv64 builds of the app (Jolt supports both CPUs, but they were not tried), a screen saver, sound (question 4).

## Open questions for the owner

1. **Colour of the glass.** (a) The brand gradient: blue to green to yellow, like the flat pebble. (b) Clear, lightly blue glass. (c) A choice in a menu. *Recommendation: (a), so you recognise the pebble at once; (b) as a menu item for whoever wants calm.* The mockup button "Clear glass" shows (b).
2. **Background.** (a) A dark studio. (b) A light studio. (c) Follow the system's Light/Dark mode. *Recommendation: (c), with dark as the look in screenshots. Glass shines more on dark.* The mockup button switches dark and light.
3. **Window size.** *Recommendation: 800 × 600 at the start, freely resizable, with Zoom filling the screen. The walls follow the window.*
4. **Sound.** (a) None. (b) A soft "tock" on a hard hit, louder for a harder hit, through the Media Kit, off by default. *Recommendation: (a) for the first version. Sound brings the Media Kit and a sample file, and both are a separate step.*
5. **Name.** (a) Pebble 3D. (b) Pebbles. (c) Wave Pebble. *Recommendation: (b) "Pebbles". Short, it says what you play with, and it sits fine next to "VulkanTeapot" in Demos. The source folder can stay `pebble3d`.*
6. **The hole.** (a) Rounded all the way, as in the mockup. (b) A slightly sharper inner edge, so the drop reads crisper from far away. *Recommendation: (a). It matches a stone worn by water, and the drop stays clear in the mockup.*
7. **Shadow.** (a) A soft contact shadow only (works the same on Lavapipe). (b) Plus a real sun shadow on RADV. *Recommendation: (a). It is the soft shadow you asked for, and it looks the same with and without a GPU.*
8. **How many pebbles.** *Recommendation: at most 30 on a GPU and 12 on Lavapipe. The oldest disappears when you add one more.*
9. **Shake when the window moves.** Moving the window jolts the pebbles, as if you move a box. *Recommendation: yes, it costs little and it is what people try first.*
10. **App icon.** (a) The flat pebble, written by the generator. (b) A 3D-looking pebble with a shadow. *Recommendation: (a). The exception stays inside the app window.*
11. **The frame-rate overlay.** Where: (a) top left, (b) top right, (c) bottom right. On or off at the start. *Recommendation: (a) top left, on at the start. The top right is busy once a menu or buttons come, and in the top left it sits where people look first in a demo. A small dark pill with white fixed-width digits, `60 fps  16.7 ms`, F or the context menu to hide it, and the choice is remembered.* The mockup shows this.
12. **Space or gravity at the start.** *Recommendation: space (no gravity), as you chose while trying the mockup, with G and a menu item to turn gravity on. The choice is remembered.* The mockup button "Gravity" shows the other mode.
