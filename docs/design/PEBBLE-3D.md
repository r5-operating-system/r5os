<!--
  SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
  SPDX-License-Identifier: MIT
-->

# WavePebble 3D (design)

Status: **built** (`distro/apps/pebble3d`; "As built (13 Dec 2026)" below). The rest is the design of the same day.

WavePebble 3D is a demo app in Demos, next to VulkanTeapot and GLTeapot. It shows the R5 wave pebble as a glass stone on Vulkan. The stones float as if in space: they drift, turn and bounce off the window edges, and never come to rest. You can grab one and throw it. A click adds another pebble, and the pebbles knock into each other.

Playable mockup: `docs/design/pebble3d-mockup/index.html`. To open it, serve the repository root, because the page reads the stone from `distro/artwork/` (see "The mockup"):

```
py -m http.server 8000
```

Then open `http://localhost:8000/docs/design/pebble3d-mockup/`.

## The owner's choices (13 Dec 2026)

1. **Its own demo app** in Demos. Not a screen saver, and not part of the system UI.
2. **A real pebble.** The outline comes from the one source (`distro/artwork/r5-symbol.hvif`, written by `scripts/generate-r5-artwork.py`). It is made thick and rounded like a smooth stone. The owner first said the wave is relief, then (13 Dec 2026, after the first mockup) that the drop must be open: a hole through the stone, as in the flat pebble.
3. **Glass and light.** Glossy, a little see-through, lit, with a soft shadow. This is an exception to "The pebble" in `AGENTS.md` (no gloss, no shadow, only a fade), and it holds for this demo only (see "The exception").
4. **All four behaviours:** bouncing off the window edges with some squash; grab with the mouse or a finger and throw, so the pebble flies off at the speed of the drag; spin and roll from how it is hit; click to add more pebbles, which collide with each other.
5. **In space, never at rest** (added while trying the mockup, 13 Dec 2026): "bigger", "they may keep moving after they fall", "not that they ever lie still", "as if they are in space". So there is no gravity, and the pebbles keep drifting. Gravity is not an option (the owner tried a Gravity button in the mockup and took it out).
6. **Decided while trying the mockup** (13 Dec 2026):
   - The glass has the colours of the flat pebble (the brand gradient). "Clear glass is not an option."
   - One background: dark. No light background, and no Light/Dark following.
   - No line in the background: the floor and the back wall are not drawn, and only the back wall takes shadows, so no shadow bends over a line.
   - The frame rate is always shown. It cannot be turned off.
   - No modes: a game mode with bars on the four edges ("Paddles") and a Gravity button were tried in the mockup and taken out again. There are no buttons in the window: R starts over, for whoever wants to.
   - The name is **WavePebble 3D**.
   - The look of the last mockup is the look ("yes, this"): the brand-coloured glass stones with the hole, drifting in a dark space, with a soft shadow on the back wall.

## What you see and do

- The window is a dark space seen from the front, with invisible walls at the four window edges, at the front and at the back. Only the shadows on the back wall show where the back is. When the window is resized, the walls move with the edges.
- At the start, three pebbles float in the room, each drifting in its own direction and turning slowly. Bounces lose a little energy, so a pebble that got slower than its cruising speed (2.2 m/s, turning at least 1.2 rad/s) is gently brought back up to it, in the direction it already goes. Nothing ever comes to rest.
- **Drag** a pebble to carry it. It hangs from the point you grabbed, so it swings and turns. **Let go** and it keeps the speed and spin of your hand.
- **Click** on empty space to add a new pebble there; it drifts off. **Click** a pebble to give it a push and a spin.
- **R** starts over. **Space** adds a pebble (not in the mockup).
- A hard hit squashes the pebble a little along the direction of the hit, and it wobbles back. Only the picture squashes; the physics shape stays rigid.
- An old-school pixel counter in the bottom-right corner shows two numbers: frames drawn per second (no cap) and frames shown on the screen per second. It is always there (see "Frame rate").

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

The app does not read the JSON at run time. The generator gets a second output, `distro/desktop/headers/private/interface/R5Pebble3D.h`, next to `R5Pebble.h` and written by the same function: the same vertices and triangles as `static const` arrays, plus an inline function that adds the back face as above. `--check` compares it. The header carries two sha256 lines, of the JSON it came from and of its own body; `scripts/check-pr-policy.py` (`pebble-one-source`) recomputes both, so a header edited by hand, or one left behind after the JSON changed, fails the pull request. (The `exact` list that holds `R5Pebble.h` compares with the HVIF and cannot be used here.) Like `R5Pebble.h`, it holds GPL-3.0-or-later artwork, and the app compiles it in. The app's own source stays MIT.

`pebble-one-source` keeps passing. The JSON lies in `distro/artwork/`, which the check skips. The header holds points sampled by the generator, not the SVG's control points (which the check looks for) or HVIF bytes. And the mockup is outside `distro/`.

## As built (13 Dec 2026)

The program is in `distro/apps/pebble3d`, MIT, and goes in Deskbar › Demos as "WavePebble 3D" (package `wavepebble3d`, program in `/boot/system/demos`). Where it fills in this design:

- `WavePebble3D.cpp`: the window, the view and a render thread. The window thread only queues input; the render thread runs the physics, draws, and lets the window close after it has let go of the surface (VulkanTeapot's handshake). Minimised, it waits.
- `World.cpp`: Jolt. The throw speed comes from the kinematic handle the pebble hangs on, not from the time stamps of the mouse messages. A click on a pebble (under 5 pixels, under 0.3 s) gives it a hop; a click on empty space (under 0.4 s) adds one there.
- `Renderer.cpp`: the Vulkan side. No descriptor sets: one push-constant block of 112 bytes, and per-instance vertex data for the pebbles, the shadows and the counter.
- `Counter.cpp`: the counter is drawn as squares, one instance per font pixel, not as a BBitmap texture. FPS shows the DRAWN number when the present mode is FIFO, where every present is shown; otherwise `--` until step 3b.
- `shaders/` and `make-shaders.sh`: GLSL, compiled with glslang into `pebble3d_spv.h`, which is committed; the package build does not need glslang.
- The icon is the pebble from the generator with a soft light at the bottom (owner, 13 Dec 2026; question 7). Since 20 Dec 2026 it is the pebble in perspective, leaning back with a rim, the black line and a shadow (owner; `docs/design/ICON-PERSPECTIVE.md`, section 16), still on the pebble's own style and paths. WavePebble 3D takes Haiku3d's place in Deskbar › Demos: the Haiku package leaves Haiku3d out (`FFilter` in `distro/desktop/build/jam/packages/Haiku`), its source stays.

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
- **Present mode:** MAILBOX, so the frame rate has no cap (owner, 13 Dec 2026); IMMEDIATE when MAILBOX is not offered, FIFO only as the last resort. R5's WSI offers MAILBOX and IMMEDIATE, but VulkanTeapot hardcodes FIFO (`VulkanWindow.cpp:217`; see the side note `TEAPOT-FPS.md` of 13 Dec). On R5, FIFO currently follows a 60 Hz timer, not the screen (radeon_hd has no retrace signal yet). MAILBOX shows the newest picture without waiting for that timer.
- **It always draws, as fast as it can.** The pebbles never rest and there is no cap, so the app keeps the GPU busy while its window is open. That is the point of the demo, and it costs power on a laptop. When the window is hidden or minimised (`BWindow::IsHidden()`, `Minimize()`), the render thread waits until it is shown again.
- **Device:** the teapot's `device_rank()` picks a GPU before a CPU device. Without a GPU the same code runs on Lavapipe.
- **Physics on frame time:** a fixed step of 1/120 s, fed by `system_time()` between frames, at most 0.1 s per frame. The picture is drawn at the state between the last two steps. A pebble flies at the same speed at 30 fps on Lavapipe and at 1000 fps on RADV.

### Frame rate

The owner asked for a frame-rate counter (13 Dec 2026), honest about what reaches the screen. VulkanTeapot's title counter counts frames drawn, many of which never reach the screen (side note `TEAPOT-FPS.md`, 13 Dec). The owner also wants **no cap on the frame rate**. A 60 Hz screen shows at most 60 pictures a second, so the counter shows two numbers (owner's choice of three, 13 Dec 2026):

```
2400 DRAWN
  60 FPS
```

- **DRAWN:** frames the app drew and presented per second, each one finished on the GPU. No cap: the app draws as fast as the GPU allows.
- **FPS:** frames that reached the screen per second (the owner chose this label, 13 Dec 2026). On R5 today that is at most 60, because app_server composes on a 60 Hz clock (radeon_hd has no retrace signal yet). On a faster screen, and once R5 follows the real refresh, it goes higher by itself.
- Both are updated twice a second. No frame time in ms (owner, 13 Dec 2026).

How the app gets both numbers:
- The app presents with **MAILBOX** (no waiting, a newer picture replaces one not yet shown), or IMMEDIATE when MAILBOX is not offered. DRAWN counts the presents that returned `VK_SUCCESS` or `VK_SUBOPTIMAL_KHR`.
- FPS needs to know which presents were shown. R5's WSI sends each present to app_server (`AS_R5_SHARE_PRESENT`), and app_server takes the newest one when it composes; the ones in between are never seen. So the R5 WSI gets `VK_KHR_present_id` and `VK_KHR_present_wait`: app_server reports which present id each composition took, and `vkWaitForPresentKHR` returns once that id was shown or replaced. A small thread in the app waits on each id and counts the ones that were shown. This is an additive WSI change with its own brief (step 3b).
- Until the WSI offers `present_wait`, FPS reads `--`, never a guess.

How it looks (owner, 13 Dec 2026): old school and pixelated, in the **bottom-right corner**, 12 pixels from the edges, the two lines right-aligned. A 3 × 5 pixel font of our own (only the digits and the letters of DRAWN and FPS), each font pixel drawn as 3 × 3 screen pixels at 100 % (more on a scaled desktop, always whole pixels), in the yellow of the window tab (`#ffcb00`) with a black pixel shadow one font pixel down and right. No box behind it. The pebbles fly under it; it takes no clicks. The app writes the text into a small `BBitmap` twice a second (the glyphs are a table in the source, MIT) and draws it as a texture with nearest filtering, so the pixels stay square. The mockup's `GLYPHS` table is the reference.

It is always shown; there is no switch (owner, 13 Dec 2026).

The mockup does the same in the browser. Within each screen refresh it draws as many frames as fit in about 8 ms, each with its own physics step and finished on the GPU (`gl.finish()`), and only the last one reaches the screen, as with MAILBOX. DRAWN counts those frames. FPS counts the calls of `requestAnimationFrame`, which the browser makes once for each picture it shows. With the browser pane hidden it shows `1 FPS`, because a hidden page gets one picture a second. That is the honest number.

### Drawing

Per frame, everything on the GPU:

1. **Shadow.** The light comes from the front and the upper left. The pebbles are drawn from the light's side into a small texture (256²), which is blurred twice and laid on the back wall as a soft shadow, as three.js `ContactShadows` does on a floor. One flat plane, so there is no fold or line. This works on Lavapipe as well.
2. **The background.** One plane, the back wall, in a dark colour lit just enough that a shadow shows on it (`#0b0f17` lit by the sun), into a colour image (the transmission samples it). It fills the picture, so there is no line anywhere.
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
| Many contacts | Stable contacts between many pebbles at once, warm starting | Making pebbles lie still without jitter is the hard part of a solver |
| Size | Large (about 60k lines), C++17, CMake ≥ 3.20 | About 1000 to 1500 lines, but all of it ours to fix |
| R5 port | Not in HaikuPorts (box2d and ode are). `Jolt/Core/Core.h` has no Haiku branch and stops at `#error Unknown platform`. Expect a small patch: treat `__HAIKU__` like the BSD branch, and check `Semaphore.h`. x86_64, aarch64 and riscv64 are all supported CPUs | Nothing to port |

**Advice: Jolt.** Even in space, fast throws and many pebbles hitting each other need good contacts. That is exactly what a physics engine gets right after years of work, and they are where an integrator of our own would cost the most rounds. The licence fits an MIT app.

How we would build it:
- Built in the app's own recipe, `distro/apps/pebble3d/build-wavepebble3d.sh`: the release tarball by sha256, `jolt-haiku.patch`, every `Jolt/**/*.cpp` into a static library with the app's own flags, linked into the program. There is no `_devel` package and no shared library, so we promise no ABI; a second user of Jolt would be the moment to make it a package of its own.
- Offering the Haiku patch to Jolt is the owner's call. This is not a Haiku project, so the Haiku rule does not apply, but Jolt's own contribution rules need a check first.
- Line for `THIRD_PARTY_NOTICES.md` (proposal). The licence text with Jolt's copyright line goes in `LICENSES/JoltPhysics-MIT.txt`, the way `LICENSES/WordCraft-MIT.txt` holds WordCraft's:

  > ### Jolt Physics
  > WavePebble 3D (Demos) links Jolt Physics 5.7.0, a rigid body physics library. Copyright 2021 Jorrit Rouwe. MIT. Source: https://github.com/jrouwe/JoltPhysics. Built by the R5 recipe `joltphysics` with a small patch for R5 (platform detection).

  Settings › About R5 › License info then needs a Jolt entry in `distro/about/licenses.txt` (the `license-info` check).

Settings for the pebbles: about 1.8 m across, mass 1, restitution 0.9 against the walls and 0.88 between pebbles, friction 0.08, almost no damping, no gravity, no sleeping, and the cruising speed above. These match the mockup. Jolt keeps a body awake with `BodyInterface::ActivateBody`, and the cruise is a small velocity correction before each step.

## Input, the Haiku way

- The `BView` handles `MouseDown()`, `MouseMoved()` and `MouseUp()`. In `MouseDown()` it calls `SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY)`, so the drag keeps coming when the pointer leaves the window, and only the newest position counts.
- A touch screen on R5 reaches an app as an absolute pointer: `B_MOUSE_DOWN` and `B_MOUSE_MOVED` like a mouse (`docs/DISPLAY-CORE.md`, "Pointer at start and absolute devices"). So a finger works with the same code. Haiku has no multi-touch messages, so it is one pebble at a time. The mockup in a browser lets each finger grab its own pebble; the app will not do that.
- Grab: a ray from the camera through the pointer, tested against each pebble's hull (Jolt `NarrowPhaseQuery::CastRay`). Hit: a kinematic handle body at the hit point, joined to the pebble with a point constraint. The pointer moves the handle on the plane through the hit point that faces the camera. The handle's speed comes from the `when` of the mouse messages, not from the frame time, so the throw has the speed of the hand.
- Let go: remove the constraint. The pebble keeps the linear and angular speed it has. A click (under 5 pixels and 300 ms) on a pebble gives a push with a spin; on empty space it adds a pebble there.
- Keys in `KeyDown()`: R starts over, Space adds a pebble.
- Resize: `FrameResized()` moves the walls to the new edges and pushes pebbles that are now outside back in. Optional: `FrameMoved()` shakes the pebbles when the window moves (question 6).

## Where it lives

- Source `distro/apps/pebble3d/` (MIT, SPDX header, "R5 Operating System Contributors"), built with the `Application` rule like VulkanTeapot, installed in Demos.
- Name in Demos and in the window tab: **WavePebble 3D**. Signature `application/x-vnd.R5-WavePebble3D`. The source folder stays `pebble3d`.
- Shaders as GLSL next to the source, compiled to SPIR-V headers the way `teapot_spv.h` is, with the command written down.
- The app icon (question 7) must not copy the pebble's HVIF bytes into the `.rdef`: `pebble-one-source` would fail. If the icon is the pebble, the generator writes that resource, as it does for About R5.

## The exception

Decided by the owner on 13 Dec 2026. `AGENTS.md`, "The pebble", now says: "Exception (owner, 13 Dec 2026): the 3D demo WavePebble 3D draws the pebble as a glass stone with light, shadow and motion; the mesh comes from the same generator." `docs/ICONS.md` says the same. The first proposal was:

> Exception (owner, 13 Dec 2026): the demo WavePebble 3D (`distro/apps/pebble3d`, `docs/design/PEBBLE-3D.md`) shows the pebble as a glass stone in 3D, with a hole for the drop, gloss, a soft shadow and movement (drifting, bouncing, throwing, spinning), and its mesh comes from the same generator (`r5-pebble-3d.json` and `R5Pebble3D.h`, checked by `--check`); this exception holds for that demo only, and everywhere else the pebble stays flat, without gloss or shadow, and only fades.

And the same exception in a line under "The pebble" in `docs/ICONS.md`.

## The mockup

`docs/design/pebble3d-mockup/index.html`, one page with no build step. It reads `distro/artwork/r5-pebble-3d.json` with `fetch()` and holds no pebble coordinates. That is also why it must be served from the repository root: a browser does not let a page opened as a file read another file.

Vendored next to it, not loaded from a CDN, each with its licence file:
- `vendor/three/`: three.js r187 (`three.module.js`, `three.core.js`, `RoomEnvironment.js`), MIT, © three.js authors;
- `vendor/cannon-es/`: cannon-es 0.20.0, MIT, © cannon.js authors.

These two are only for the mockup. They are not in any image, so they need no line in `THIRD_PARTY_NOTICES.md` (like the other files in `docs/design/`).

The mockup uses cannon-es, not Jolt. Its pebble is a flat cylinder with a ring of spheres around it (a disc with a round edge). It feels close to what Jolt with a rounded hull will do. There are no buttons. The hull in the mockup also fills the hole.

Tested on 13 Dec 2026 in the desktop app's own browser (Chromium, WebGL 2, 60 fps with the pane in view): the stone loads from the generator file, pebbles drift and turn without ever stopping and bounce off the edges, with a soft shadow on the back wall, dragging carries a pebble and letting go throws it, and clicking adds pebbles. The owner tried it and chose this look. Not tried: touch on a real touch screen, and a GPU at full speed.

## Steps after "bouw het"

1. Generator: `R5Pebble3D.h` next to the JSON, plus the `exact` entry in `check-pr-policy.py`. `--check` and the policy check pass.
2. Recipe `joltphysics` with the Haiku patch, built for x86_64. Notices and License info entries.
3. The app: window, swapchain (MAILBOX), mesh, plain lighting, Jolt, drag and throw, the frame counter (FPS reads `--` until 3b).
3b. Separate brief: `VK_KHR_present_id` and `VK_KHR_present_wait` in the R5 WSI, with app_server reporting the composed present id. Then FPS gets its number. The lead builds it and tries it in QEMU (Lavapipe).
4. The glass: IBL, clearcoat, transmission, the shadow on the back wall, squash.
5. The lead tries it on the reference machine (RADV) and records the frame rate on Lavapipe and RADV in `CHANGELOG.md`.

Not in this design: aarch64 and riscv64 builds of the app (Jolt supports both CPUs, but they were not tried), a screen saver, sound (question 2).

## Open questions for the owner (before the build; the choices are at the top)

Decided ones are under "The owner's choices", point 6.

1. **Window size.** *Recommendation: 800 × 600 at the start, freely resizable, with Zoom filling the screen. The walls follow the window.*
2. **Sound.** (a) None. (b) A soft "tock" on a hard hit, louder for a harder hit, through the Media Kit, off by default. *Recommendation: (a) for the first version. Sound brings the Media Kit and a sample file, and both are a separate step.*
3. **The hole.** (a) Rounded all the way, as in the mockup. (b) A slightly sharper inner edge, so the drop reads crisper from far away. *Recommendation: (a). It matches a stone worn by water, and the drop stays clear in the mockup.*
4. **Shadow.** Decided in principle: soft, on the back wall only. Open: (a) the same soft shadow everywhere, (b) a sharper sun shadow on RADV. *Recommendation: (a), the same with and without a GPU.*
5. **How many pebbles.** *Recommendation: at most 30 on a GPU and 12 on Lavapipe. The oldest disappears when you add one more.*
6. **Shake when the window moves.** Moving the window jolts the pebbles, as if you move a box. *Recommendation: yes, it costs little and it is what people try first.*
7. **App icon.** (a) The flat pebble, written by the generator. (b) A 3D-looking pebble with a shadow. *Recommendation: (a). The exception stays inside the app window.*
