<!-- SPDX-License-Identifier: MIT -->
# Real HDR on an HDR screen

A design, written on 31 Dec 2026 and rewritten the same day after the owner's choices (section 8). Nothing of it is built. Showing an HDR film on an ordinary screen is separate work ([#6583](https://github.com/r5-operating-system/r5os/pull/6583)); this document uses its conversion.

## In plain words

An HDR screen can show brighter light, darker black and stronger colours. R5 sends every screen an ordinary picture, so such a screen never gets to show that.

**The plan:** a switch for each HDR screen, as in Windows. When it is on, the whole desktop is shown in HDR. Windows, text and websites look as they do now. A film or game in HDR gets its real light and colours, in a window and full screen. A slider sets how bright the ordinary things are. An ordinary screen beside it stays ordinary.

**How it can stay small:** no program and no window is rendered in another way. app_server keeps mixing the desktop with the same numbers as now. Only two things are new: HDR pictures are allowed to be brighter than white in that mix, and a last step turns the finished picture into what the HDR screen wants.

**One way for all cards.** R5's own shader does that last step, and the card only sends the picture with a note that says "this is HDR". Whether a card, a cable and a screen can do that is asked from the driver and the screen. R5 keeps no list of cards.

**What people will notice:** the screen goes black for a moment when the switch is used, not each time a film starts. The drivers of AMD and Intel both set the screen up again for it.

**Which computers:** only those where the driver of the card's maker runs the screens and the card renders the desktop (`docs/design/GPU-LINUX-CORE.md`). R5's own older drivers and software rendering get no HDR.

"Not known yet" means that there is no source or measurement for it here.

## Words

| Word | Meaning |
|---|---|
| PQ, HLG | The two HDR curves of BT.2100. Films mostly use PQ, television HLG |
| BT.2020 | The larger set of colours that HDR uses |
| cd/m2 | Brightness, also called nits. White paper on an ordinary screen is about 200 here (203, BT.2408) |
| Metadata | The note with the picture: which curve, how bright it was made |
| White level | How bright ordinary white is on an HDR screen. This is what the slider sets |
| Plane | A layer that the display part of a card lays over the picture by itself |

Linux is 7.3.11 and Mesa 26.3.2. `dm/` is `drivers/gpu/drm/amd/display/amdgpu_dm/`, `dc/` is `drivers/gpu/drm/amd/display/dc/` and `intel/` is `drivers/gpu/drm/i915/display/`. Every Linux file named here has an MIT header or the same terms in full. `drm_connector.c` has the older permission text of X11.

## 1. What R5 has now

- **8 bits all the way.** The screen buffer is `DRM_FORMAT_XRGB8888` (`distro/graphics/linux-layer/screen/r5_drm_screen.c:274`). The calls between accelerant and driver have no format, depth, colours or metadata (`r5_screen_calls.h`). The accelerant takes only `B_RGB32` and `B_RGBA32` (`accelerants/r5_screen/accelerant.cpp:341`).
- **One picture for the whole desktop.** app_server composes all screens in one 32-bit buffer, and each screen gets a copy of its part (`distro/app_server/R5OutputHWInterface.h`). There can be a buffer for each screen, off by default (`CompositorScanout.h`, `gpu_multi_scanout`).
- **Programs get ordinary colours only.** R5's Vulkan surface offers `B8G8R8A8` with sRGB and nothing else (`distro/mesa/wsi/wsi_common_haiku.cpp:601`).
- **Colours are mixed as they are stored.** The compositor blends windows, glass and shadows on the 8-bit sRGB numbers themselves (`distro/app_server/compositor/effects.comp`). Only the edge of a round corner is mixed as light (`blendLinear()`).
- **What helps:** the drivers of AMD and Intel are compiled with their HDR parts in. A 10-bit pixel takes 4 bytes, as now. And `r5_drm_screen_commit()` can already ask "would this work?" without doing it (`test`, `drm_atomic_check_only()`).

## 2. Newer and older cards

### AMD

| Display part | Metadata, BT.2020, 10 bits out | 10-bit picture from memory | Curves in the card | 3D table in the card |
|---|---|---|---|---|
| DCE 6 to 12 | The driver offers them on HDMI, DisplayPort and eDP | Yes | Not looked into | None listed |
| DCN 1.0 | Same | Yes | Free table, no fixed PQ | None |
| DCN 2.0, 2.1 | Same | Yes | Same | In the chip, not offered by Linux |
| DCN 3.0 to 3.1.6 | Same | Yes | Fixed PQ and HLG | Offered |
| DCN 3.2 to 4.2, and 6.0 | Same | Yes | Fixed PQ and HLG | Offered, in another part of the chip |

Sources: `dm/amdgpu_dm_connector.c:3298-3320` has no test for the generation, `dm/amdgpu_dm_plane.c:52-67` has the formats, and the `color` fields in each `dc/resource/*/*_resource.c` have the curves and tables. Linux offers the colour steps of a plane only from DCN 3.0 on (`dm/amdgpu_dm_plane.c:2129`, the table: `dm/amdgpu_dm_colorop.c:233`). For DCE the metadata goes out in `dc/dce/dce_stream_encoder.c:785-797`. Whether every old DCE card sends a correct picture is not known: "the driver offers it" is not a test.

### Intel

| Generation (`DISPLAY_VER`) | HDMI | DisplayPort | Built-in panel (port A) | Colour steps for a plane |
|---|---|---|---|---|
| Before Haswell | No metadata | No metadata | No metadata | None |
| Haswell, Broadwell (7, 8) | No metadata | Yes | No metadata packet | None |
| Skylake to Comet Lake (9) | **No metadata.** 8 or 12 bits, not 10. HDR only with a converter chip on the board (LSPCON) that says it can | Yes | No packet. Intel's own registers in the panel | None |
| Gemini Lake (10) | Yes; 8 or 12 bits | Yes | As 9 | None |
| Ice Lake and later (11 to 30) | Yes; 8, 10 or 12 bits | Yes | Yes | Curves and a matrix, on three planes of each screen |
| 35 and later | Yes | Yes | Yes | And a 3D table of 17 x 17 x 17, on the main plane |

Sources: `intel/intel_hdmi.c:862` and `:2733` (metadata from 10 on), `:1948` (10 bits from 11 on), `intel/intel_dp.c:6898` (which DisplayPort can send it), `:6538` (LSPCON), `intel/intel_dp_aux_backlight.c:55-100` (the registers in the panel), `intel/skl_universal_plane.c:260` and `intel/intel_color_pipeline.c`.

So the Intel card that R5 renders on now, `8086:9b41`, is of version 9: HDR over DisplayPort, not over HDMI without that chip.

### The connector

- **HDMI 2.0 is too slow for 4K at 60 Hz in 10-bit RGB.** It needs 594 x 10/8 = 742 MHz, and the limit is 600. 4K at 24 or 30 Hz fits (371 MHz).
- **AMD's driver then sends 8 bits and does not say so.** It tries RGB at every depth before it tries the smaller YCbCr forms, and takes the first that fits (`dm/amdgpu_dm_connector.c`, "Enumerate the supported (encoding, bpc) combinations"). HDR with 8 bits shows bands in a sky. R5 has to read back what the driver chose.
- **DisplayPort through a hub (MST)** has no colour setting on AMD (`dm/amdgpu_dm_connector.c:3311`), so no HDR there.

### The one way of working

1. **R5's shader makes the finished picture**: BT.2020, PQ, 10 bits (`A2B10G10R10`), with the brightness fitted to this screen. Section 3 has the steps. The film part is the shader and table of #6583 with another table.
2. **The driver gets four things with it:** the 10-bit format, the BT.2020 setting, the depth, and the metadata. All of them are standard in DRM, the same for both makers.
3. **R5 asks, it does not know.** Can this connector do it: does it have the metadata property? Can the screen: what does it say about itself (section 4)? Does it fit: a commit with `test`. What came out: read back the depth. A new card needs nothing from us.
4. **PQ only to the screen.** An HLG film is converted to PQ by the same table. A second curve would double the tests and give nothing that people see.

**What about the card's own curves and tables?** Not used. They differ in each generation, are missing on the first cards that R5 supports, and would need a list and a test for each. There is one real gain, later: a film on a plane of its own lets the 3D part of the card sleep, which saves battery. Then the card's own steps are worth another look, asked from the driver through Linux's colour pipeline, with our shader for every card that says no.

## 3. The desktop in HDR

### Where colours are mixed

**In the numbers of today, with room above white.** In the compositor's picture 0 is black and 1 is ordinary white, on the sRGB curve. That stays. An HDR film may go above 1, on the same curve carried on, and a colour that sRGB does not have gets a number below 0. Vulkan knows this as `VK_COLOR_SPACE_EXTENDED_SRGB_NONLINEAR_EXT`.

| Way | Good | Bad |
|---|---|---|
| **The numbers of today, with room above white (advice)** | Every ordinary pixel, shadow and glass keeps the number it has now. Nothing in the look has to be tuned again, and it can be checked: the picture before the last step must be equal to the one without HDR | See-through things over a film are mixed as they are now, which is not how light really mixes |
| Mix as light | Correct for light | Every shadow, glass and see-through edge changes its look on an HDR screen, and differs from the ordinary screen beside it |
| Mix in PQ | No last step | Shadows and glass come out wrong, and the white level is in every number |

### The steps of a frame

1. **Windows render as always**, in 8 bits, by Skia or by the software Painter.
2. **The compositor puts them together** as now. An HDR picture is converted by the table for the screen that this part of the desktop lies on.
3. **The last step, for each HDR screen:** the light of ordinary white from the slider, then BT.2020, then PQ, into the screen's own 10-bit buffer. For an ordinary screen this is the copy of today.

**The picture between 2 and 3 is only wide when it has to be.** With nothing in HDR on any HDR screen it keeps 8 bits a colour. With an HDR film or game it has 16-bit floating point numbers, so twice the size. Only the part of the HDR screen is wide; the part of an ordinary screen beside it stays as it is.

**Is 10-bit PQ fine enough for ordinary things?** Counted for the 256 greys: with white at 203, 300 and 400 cd/m2 each one keeps a number of its own. At 100 two of them become the same. So no new bands in a grey wall; colours were not counted.

### What each part does

| Part | In HDR | Work |
|---|---|---|
| Software Painter, Skia | Nothing changes: windows stay 8-bit sRGB | None |
| Shadows | The same formula. Over a film they darken its light too | The wide picture in `effects.comp` |
| Glass | It blurs what lies behind, **limited to ordinary white.** So glass never shines brighter than paper, and the small pictures of the blur stay 8 bits | A limit in the first blur step |
| Opening, closing, sliding workspaces | The same formula on the wide picture | The same shader |
| Film | `BVideoView` hands over 10-bit PQ when its window is on a screen in HDR, and the ordinary picture of #6583 when it is on none | A mark on shared pictures (section 5) |
| Subtitle, volume, notification, HDR label | Ordinary content, so at the white level of the slider | None |
| Pointer | The card lays it over the finished picture. Its pixels are therefore written in PQ, at the white level, and written again when the slider moves. This is the same for each maker. Its soft edge is mixed in PQ, which should hardly show; that needs a look | app_server, small |
| Screenshot, `BScreen::ReadBitmap()` | An ordinary picture. The part with a film is composed once more with the ordinary table | app_server |
| `BDirectWindow` | The program writes 32-bit pixels straight to the screen. In HDR it gets the ordinary picture of step 2 instead, and the last step runs over its part at each refresh | app_server, middle |
| `BWindowScreen` (old full-screen games) | It sets a screen mode of its own. That mode is ordinary, so HDR is off until it ends | None, by the rule of section 4 |
| Lavapipe and rendering without a card | No HDR: the last step on the processor is too slow for a desktop. When the card fails during a session, the screen goes back to ordinary first | One more way back |
| Kernel debugger | It has colours for 30-bit pixels already (`sPalette30` in `frame_buffer_console.cpp`), but the driver now always tells it 32 (`distro/graphics/gpu-driver/Screen.cpp`). In PQ those colours are far too bright | The right depth, and a darker set of colours |

### How bright ordinary things are

- **It starts at 203 cd/m2**, the value of BT.2408 for white paper.
- **A slider for each HDR screen** (owner), shown only while HDR is on. It goes from 100 to the brightest full picture that the screen says it can hold; on the built-in panel of the AMD test computer that is 400.
- **A film keeps its own light.** Its paper white is at 203 whatever the slider says, as the film was made. So with the slider high a film looks darker than the windows around it. That is how it should be, and the reason to start both at the same value.
- **The brightness keys** still set the light of a panel as a whole, if it allows that in HDR (section 4).

### More than one screen

| Situation | What each screen shows |
|---|---|
| An ordinary screen beside one in HDR | The ordinary one gets today's 8-bit copy. Nothing on it changes |
| A film in a window, half on each | On the HDR screen its real light, on the other the ordinary picture of #6583. The table is chosen for each part, so the window has no gap |
| The same picture on two screens (mirror) | The table of the weaker screen, so ordinary when one of them is |
| The HDR screen is unplugged | Its windows go to a screen that is left, and the film goes on there as an ordinary picture |
| An HDR screen is plugged in | It comes on as it was last time: the switch and the slider are remembered with the screen, as its place is |

Each screen in HDR needs a buffer of its own, because the format differs. This builds on `gpu_multi_scanout`, which is still off.

### What it costs

Memory traffic for each pixel that changes, counted from the formats, against a page flip of today. It is not measured.

| | Extra for a pixel | 1080p, everything changes 60 times a second | 4K, the same |
|---|---|---|---|
| HDR on, nothing in HDR shown | 8 bytes | 1.0 GB/s | 4.0 GB/s |
| HDR film or game in a window | 16 bytes | 2.0 GB/s | 8.0 GB/s |
| HDR film or game that fills the screen, with the short road of step H5 | 0 | 0 | 0 |

- **A desktop that stands still costs nothing extra.** Only what changes is composed, and the display part reads 4 bytes for a pixel as before.
- **To compare:** two channels of DDR4-3200 carry 51.2 GB/s at most, shared by everything in a computer without memory of its own on the card. So 1080p should be no problem. A 4K screen where everything moves has to be measured.
- **Memory:** the wide picture is 16 MB for 1080p and 63 MB for 4K, only while it is needed.
- **Battery: not known yet.** The light of the panel is probably the larger part, not the shader: HDR lets it shine brighter. H3 measures it, with the same ordinary desktop and the switch off and on.

## 4. Does the screen have HDR?

**It says so in its EDID,** the block with facts that every screen sends, on HDMI, DisplayPort and eDP alike. The HDR block (CTA-861, extended tag 6) has the curves, the brightest light, the brightest full picture and the darkest black. The colour block says whether it takes BT.2020. Linux reads both (`drm_edid.c:5490`), and R5 already gets the whole EDID in `struct r5_screen_connector`. R5 only decodes the first block now (`accelerants/common/decode_edid.c:258`).

**A built-in panel can need more.** On Intel before version 11 the panel is switched with Intel's own registers, over the AUX line. The driver does this itself when it gets the metadata, if the panel has them (`intel/intel_dp_aux_backlight.c`). For a panel of which the light is set over AUX, brightness and HDR also touch each other: AMD's driver sets it in cd/m2 (`dm/amdgpu_dm_backlight.c:564-615`). What the brightness keys do in HDR on such a panel has to be measured.

R5's two test screens, read again on 31 Dec 2026 from their EDIDs: the built-in panel of the AMD computer says 10 bits, BT.2020 and PQ, 617 cd/m2 at the brightest and 400 for a full picture. The external screen has no HDR.

**When the screen says wrong things:**

- Numbers that cannot be right are not used: a brightest light under 203 or over 10000 becomes 1000, the rule of #6583. A brightest full picture that is missing becomes 203, so the slider then ends there.
- Linux corrects known bad screens in `drm_edid.c`, and the driver inside R5 has that list.
- The switch is for one screen (owner), so a bad one can stay off.
- When the switch is turned on, the desktop itself is shown in HDR and R5 asks to keep it. Without an answer it goes back after 12 seconds, as with a new resolution in Settings, Display.

**Back to an ordinary picture.** HDR is a state of the driver that stays until somebody clears it: Linux keeps the metadata with the connector, also when a screen goes off (`drm_atomic_state_helper.c:729`), and before H2 `r5_drm_screen_commit()` did not touch it. So the rule is: **every commit writes all four settings for every screen, and "nothing asked" means ordinary.** Then each way out ends well:

| What happens | What the screen does |
|---|---|
| A film stops, or its program hangs or crashes | It stays in HDR. The window goes, or shows its last picture, as now |
| Log out, another person, the lock screen | It stays in HDR; the switch belongs to the computer. Before somebody signs in, white is at 203 |
| The card fails and app_server goes on without it | app_server commits an ordinary picture first |
| app_server crashes | The driver closes the screens (`r5_drm_screen_close()`). That clears the four settings too (H2) |
| Sleep | Ordinary before, HDR again after |
| Safe mode | Never HDR |
| A start that fails with HDR on | The start checks of the makers' drivers (`docs/design/GPU-LINUX-CORE.md`) count it, and the next try is without HDR |
| A crash of the whole computer | The next start sets the screen up from the beginning. Whether every screen then leaves HDR by itself is not known |

## 5. What programs get

**Vulkan** (games, and `BVideoView` itself). Mesa already has both extensions switched on for RADV, ANV and Lavapipe: `VK_EXT_swapchain_colorspace` and `VK_EXT_hdr_metadata` (`radv_instance.c:215`, `radv_physical_device.c:872`). R5's surface does nothing with them. It needs:

- `A2B10G10R10` with `VK_COLOR_SPACE_HDR10_ST2084_EXT` in its list, only when the window is on a screen where HDR is on;
- a `set_hdr_metadata` call that hands the numbers to app_server, as Mesa has for Wayland (`wsi_common_wayland.c:1474`);
- shared pictures that say which format and colours they have. `CompositorShare` takes only `B_RGBA32` and `B_RGB32` now.

app_server converts a game's picture as it does a film's, for each screen. So when a window moves to an ordinary screen, or the switch goes off, the program does not have to do anything.

**app_server and the driver.** `r5_screen_calls.h` gets a format in `r5_screen_buffer`, the four settings in `r5_screen_output`, and in the answer the depth that was really set. These calls are private and change together with the driver, so nothing old breaks. The accelerant passes them on in new hooks beside those in `r5_display_outputs.h`.

**Where `color_space` stops.** Haiku has pixel layouts with 10 and 16 bits: `B_RGB30`, `B_RGB48`, `B_RGBA64` (`GraphicsDefs.h`). They only say how the bits lie. None says which curve or which colours, and there is no type with floating point numbers. `BBitmap`, `BView` and `rgb_color` are 8-bit sRGB in practice. Adding "B_RGB30_PQ" would mix two things and still not say how bright. So `color_space` stays as it is, and HDR goes through the Graphics Kit.

**A call for applications,** in `libr5graphics`, shaped as `BScreen::GetMonitorInfo(monitor_info*)`:

```cpp
struct screen_light {
	bool	hdr;			// this screen can show it, and it is on
	float	white;			// cd/m2, ordinary white: the slider
	float	brightest;		// cd/m2, a small part of the screen
	float	brightest_full;	// cd/m2, the whole screen
	float	darkest;
};
status_t r5_get_screen_light(screen_id screen, screen_light* light);
```

`BVideoView` needs no new call: the player hands over its pictures and the view does the rest, as now. `BVulkanView` gets one, to ask for an HDR picture. Names are settled when it is built.

## 6. Steps

AMD first, on the built-in panel (owner).

| Step | What | Risk |
|---|---|---|
| H1 | Read HDR from the EDID, and show it in Settings, Display: the row "HDR: Supported" (section 8). Host test with recorded EDIDs | Small |
| H2 | The driver calls: 10-bit buffer and the four settings, always written, and the depth read back. The driver itself shows a test picture for 10 seconds. **Written, not tried on a screen yet**; below the table | **The largest:** a black screen. It goes back by itself after a time, and it is behind a setting |
| H3 | The ordinary desktop on an HDR screen: the last step, a buffer for that screen, the pointer, `BDirectWindow`, screenshots, the kernel debugger and every way back of section 4. With the switch and the slider | **Large.** Every frame goes through it. Needs `gpu_multi_scanout` to be good first. The test: the picture before the last step is equal to the one without HDR |
| H4 | HDR films, in a window and full screen: the mark on shared pictures, the wide picture, a table for each screen | Large. The shaders for shadows, glass and corners get a second form. Needs the player's GPU road (`show`) on by default |
| H5 | The short road: one HDR window that fills the screen goes straight to PQ, without the wide picture | Small after H4. It only saves work and battery |
| H6 | Games: Mesa's surface, and `r5_get_screen_light()` | Middle. New Mesa packages |
| H7 | Intel: the same steps on an Intel computer whose screen has HDR | Only the driver part can differ. Its screen code is still off by default (#6493), and it is not known here whether R5 has a fitting screen |

**H2 as it is written.** The calls are in `r5_screen_calls.h` (version 7), for every maker:

- `R5_SCREEN_DETECT` says `hdr` when the driver gave the connector the metadata, the depth and BT.2020, and the screen says PQ and 10 bits.
- A buffer has a `format`, and each output of a commit has `colors`: HDR or not, and how bright the picture is. All zero is an ordinary picture. A commit with a 10-bit buffer and no HDR, or the other way round, is refused. So is a flip to a buffer of the other kind.
- Every commit puts the three settings of each connector right, also of those that it turns off. `r5_drm_screen_close()` is such a commit. "Ordinary" for the depth is what the driver had by itself (16 at most with `amdgpu`).
- The answer has the `depth` on the cable. `amdgpu` gives it (`r5_amdgpu_depth()`); `i915` does not yet, and the answer is 0 there.

The accelerant asks for it since H3.

The test picture is in the driver (`gpu-driver/HDRTest.cpp`) and not in a program, so it also ends when app_server hangs. `gpu_hdr_test true` turns it on, in the settings `radeon_hd` for AMD and `intel_extreme` for Intel. It comes once for each time that the settings are written: a mark on the disk before the change keeps a dark picture from coming back at the next start, and the test waits until the start has passed its checks. The README of `gpu-driver` has what it shows and what the log says.

**The switch is there from H3 on** (owner, 2 Jan 2027; the plan was to wait for H4). HDR itself stays off until somebody turns it on. Until H4 the desktop looks the same as before, and HDR costs battery. `gpu_hdr_desktop false` in the settings of the graphics driver hides the switch.

**H3 as it is written.** It ran on a real computer on 1 January 2027: AMD graphics, the built-in HDR screen at 1920 x 1080 with 10 bits, and a second screen without HDR. HDR stayed on for 40 seconds and after the screens had been off for 5 seconds, came back by itself after a restart, and went off again with the ordinary picture back. The battery, the light and the colours were not measured.

- **The last step is apart from the compositor** (`HDRScreen.cpp` and `compositor/hdr.comp` in `distro/app_server`). app_server makes its ordinary picture as always, by the card or the processor. For each screen in HDR a thread reads what changed in it, converts that with a Vulkan device of its own into one of two 10-bit buffers, and shows that one at the next refresh. So it works the same for every way in which the ordinary picture is made, and for one screen or more.
- **Without a screen in HDR** app_server only looks at one number after each copy to the screen. A further screen with HDR uses a buffer as `gpu_multi_scanout` makes it, also while that setting is off.
- **With HDR on, the page flip of the ordinary picture rests** on the main screen, and the compositor waits for a frame before the thread reads it. A frame is therefore shown up to one refresh later. That is not measured.
- **Screenshots** read the ordinary picture, so they do not change.
- **The pointer** gets the colours of HDR in the accelerant, at the light of the slider. Its soft edge needs a look.
- **`BDirectWindow`** writes into the ordinary picture, and its part is converted at each refresh. **`BWindowScreen`:** the main screen is ordinary as long as a program has it.
- **The kernel debugger** knows a 10-bit picture and has darker colours for PQ.
- **Kept with the computer:** `screen_hdr <key>` in its `radeon_hd` settings, for each monitor, as its place is. It is written after Keep, so a dark picture does not come back at the next start. **Kept with the person:** the light of ordinary white, in the file of the scale (`display_scale`).
- **Ways back.** When the card, the driver or a flip fails, the thread shows the ordinary picture itself. The desktop tries once more, and after two failures in a row, or four in an hour, HDR stays off until somebody uses the switch. When the display does not take the ordinary picture either, it is asked three times; the driver then goes on without HDR on any screen, or with the main screen alone, and never back to HDR. Settings shows the error. A new mode starts ordinary, and HDR comes back after it. In Safe mode there is no HDR.
- **A start that does not get far:** the file `app_server-hdr-start` in the system's `var` is there from the first HDR picture until HDR has run for 30 seconds or was turned off. It is there again each time HDR starts by itself before it has worked that long, also after Sign in, and each screen counts for itself. When it is there at a start, HDR stays off, at every start after it too, until somebody turns it on in Settings and it works for 30 seconds. A computer that is switched off within those 30 seconds counts as well.
- **Who can switch:** a program on the shown desktop can switch HDR for as long as app_server runs without the lock of Settings, as it can change the mode of a screen; what is stored for the next start goes through Login and needs an administrator.

`scripts/test-hdr-shader.sh` runs the shader on a PC's Vulkan and compares it with the standards.

**Is HDR for a full-screen film alone still a useful step on the way?** No, not as a step that people get. The first form of this plan had it as its end point. What it shares with the whole desktop is H2, the buffer for the screen and the last step, and all of that is in this plan. What would be thrown away is the rule that starts and stops HDR with each film, with a black moment each time and its own ways back. So that is left out. A film that fills the screen comes back in H5, as a short road and not as a mode.

**No Linux recording first (31 Dec 2026).** The first form of this plan had one as step H0. R5 runs the driver of the card's maker, the same code that Linux runs, so a recording would mostly show what that code does. What has to be known is measured in R5 itself:

- in H2: whether the panel shows HDR, the depth that the driver chose, how long the screen is black, and the brightness keys during HDR;
- in H3: the power from the battery with the same ordinary desktop, HDR off and on, at the same white level.

A recording is still the way when R5 does something else than Linux with the same driver and the cause is not found.

**What R5 lacks for the tests:** an external HDR screen with HDMI, as far as the study before this design shows. Without one, only the built-in panel can be tested. The numbers of brightness can only be judged by eye without a light meter.

## 7. Still open for the owner

1. **An external HDR screen for the tests.** Advice: **wait until H4 works on the panel,** then one with both HDMI and DisplayPort.
2. **How the switch and the slider look** in Settings, Display: chosen on 31 Dec 2026, section 8.
3. **HDR on battery.** Stay on, or go off by itself? That needs the measurement of H3 first.

Nothing here needs a decision today.

## 8. Chosen by the owner (31 Dec 2026)

| Question | Choice |
|---|---|
| When does HDR start? | A switch for the whole desktop, as in Windows |
| An HDR film in a window on an HDR screen | Real HDR too |
| Which computer first? | AMD, the built-in screen |
| One switch, or one for each screen? | One for each screen |
| Can a person set how bright ordinary things are? | Yes, a slider for each HDR screen, shown when HDR is on |
| How does Settings, Display say that a screen has HDR? | A row of its own, the last one in the box: "HDR: Supported". Nothing on a screen without HDR |
| Where are they in Settings, Display? | One row: "HDR:" with a check box "On", and behind it "Brightness:" with the slider, only while HDR is on. The row takes the place of "HDR: Supported" where the switch is (there by default; `gpu_hdr_desktop false` hides it) |
| How does HDR go on? | The check box waits for the lock, and R5 asks to keep the picture, with 12 seconds. The slider is personal and works at once |

## Not in this plan

- HDR10+ and Dolby Vision, which change the light for each scene. The first needs its own reader, the second a licence.
- Pictures (photos) in HDR.
- HDR through Chromecast or a recording of the screen.
- Lavapipe: a computer without a supported card has no HDR.
