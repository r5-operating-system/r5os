<!-- SPDX-License-Identifier: MIT -->
# Real HDR on an HDR screen

A design, written on 31 Dec 2026. Nothing of it is built. Showing an HDR film on an ordinary screen is separate work ([#6583](https://github.com/r5-operating-system/r5os/pull/6583)); this document uses its conversion.

## In plain words

An HDR screen can show brighter light, darker black and stronger colours. R5 sends every screen an ordinary picture, so such a screen never gets to show that.

**The plan:** a film or game that fills an HDR screen gets that screen in HDR. When it leaves full screen, closes or crashes, the screen goes back. Every other screen stays ordinary. The whole desktop in HDR is a later step.

**One way for all cards.** R5's own shader makes the picture, and the card only sends it with a note that says "this is HDR". Whether a card, a cable and a screen can do that is asked from the driver and the screen. R5 keeps no list of cards.

**What people will notice:** the screen goes black for a moment when HDR starts and stops. The drivers of AMD and Intel both set the screen up again for it.

**Which computers:** only those where the driver of the card's maker runs the screens (`docs/design/GPU-LINUX-CORE.md`). R5's own older drivers get no HDR.

"Not known yet" means that there is no source or measurement for it here.

## Words

| Word | Meaning |
|---|---|
| PQ, HLG | The two HDR curves of BT.2100. Films mostly use PQ, television HLG |
| BT.2020 | The larger set of colours that HDR uses |
| cd/m2 | Brightness, also called nits. White paper on an ordinary screen is about 200 here (203, BT.2408) |
| Metadata | The note with the picture: which curve, how bright it was made |
| Plane | A layer that the display part of a card lays over the picture by itself |

Linux is 7.3.11 and Mesa 26.3.2. `dm/` is `drivers/gpu/drm/amd/display/amdgpu_dm/`, `dc/` is `drivers/gpu/drm/amd/display/dc/` and `intel/` is `drivers/gpu/drm/i915/display/`. Every Linux file named here has an MIT header or the same terms in full. `drm_connector.c` has the older permission text of X11.

## 1. What R5 has now

- **8 bits all the way.** The screen buffer is `DRM_FORMAT_XRGB8888` (`distro/graphics/linux-layer/screen/r5_drm_screen.c:274`). The calls between accelerant and driver have no format, depth, colours or metadata (`r5_screen_calls.h`). The accelerant takes only `B_RGB32` and `B_RGBA32` (`accelerants/r5_screen/accelerant.cpp:341`).
- **One picture for the whole desktop.** app_server draws all screens into one 32-bit buffer, and each screen gets a copy of its part (`distro/app_server/R5OutputHWInterface.h`). There can be a buffer for each screen, off by default (`CompositorScanout.h`, `gpu_multi_scanout`).
- **Programs get ordinary colours only.** R5's Vulkan surface offers `B8G8R8A8` with sRGB and nothing else (`distro/mesa/wsi/wsi_common_haiku.cpp:601`).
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

1. **R5's shader makes the finished picture**: BT.2020, PQ, 10 bits (`A2B10G10R10`), with the brightness fitted to this screen. It is the shader and table of #6583, with another table: PQ out in place of an ordinary curve.
2. **The driver gets four things with it:** the 10-bit format, the BT.2020 setting, the depth, and the metadata. All of them are standard in DRM, the same for both makers.
3. **R5 asks, it does not know.** Can this connector do it: does it have the metadata property? Can the screen: what does it say about itself (section 4)? Does it fit: a commit with `test`. What came out: read back the depth. A new card needs nothing from us.
4. **PQ only to the screen.** An HLG film is converted to PQ by the same table. A second curve would double the tests and give nothing that people see.

**What about the card's own curves and tables?** Not used. They differ in each generation, are missing on the first cards that R5 supports, and would need a list and a test for each. The shader costs little: the film is already converted, scaled and laid over by one. There is one real gain, later: a film on a plane of its own lets the 3D part of the card sleep, which saves battery. Then the card's own steps are worth another look, asked from the driver through Linux's colour pipeline, with our shader for every card that says no.

## 3. More than one screen

HDR belongs to **one screen**, for as long as **one window fills it**.

| Situation | What each screen shows | Who converts |
|---|---|---|
| HDR film full screen on the HDR screen, an ordinary one beside it | HDR on the one, the desktop unchanged on the other | R5's shader, for the HDR screen |
| HDR film in a window | The ordinary picture of #6583, also on an HDR screen | The player's view |
| A window half on each | The same: ordinary on both | The player's view |
| A full-screen film moves to the other screen | The first goes back to ordinary, then the second changes, if it can do HDR | app_server |
| The same picture on two screens (mirror) | Ordinary on both. Two screens almost never have the same light | The player's view |
| The HDR screen is unplugged during a film | The window goes to a screen that is left; the film goes on there as an ordinary picture | app_server tells the view, the view changes its table |
| An HDR screen is plugged in during a film | Nothing changes by itself. HDR comes when the film is full screen there | app_server |
| Subtitle, volume panel or a notification over the film | At the brightness of white paper (203 cd/m2), not at the brightest that the screen can do | app_server's shader |
| Screenshot | An ordinary picture. The film in it is converted with the table of #6583 | app_server |

Three things to watch:

- **The HDR screen needs a buffer of its own.** The desktop's buffer stays ordinary, with 8 bits. This builds on `gpu_multi_scanout`, which is still off.
- **The pointer.** The card lays it over the picture itself and would send ordinary white as the brightest HDR light. So app_server draws the pointer into the picture while a screen is in HDR.
- **R5's kernel debugger** writes ordinary 32-bit pixels. On a 10-bit HDR screen its text has wrong, very bright colours. The shapes should stay readable; that needs a test.

## 4. Does the screen have HDR?

**It says so in its EDID,** the block with facts that every screen sends, on HDMI, DisplayPort and eDP alike. The HDR block (CTA-861, extended tag 6) has the curves, the brightest light, the brightest full picture and the darkest black. The colour block says whether it takes BT.2020. Linux reads both (`drm_edid.c:5490`), and R5 already gets the whole EDID in `struct r5_screen_connector`. R5 only decodes the first block now (`accelerants/common/decode_edid.c:258`).

**A built-in panel can need more.** On Intel before version 11 the panel is switched with Intel's own registers, over the AUX line. The driver does this itself when it gets the metadata, if the panel has them (`intel/intel_dp_aux_backlight.c`). For a panel of which the light is set over AUX, brightness and HDR also touch each other: AMD's driver sets it in cd/m2 (`dm/amdgpu_dm_backlight.c:564-615`). What the brightness keys do in HDR on such a panel has to be measured.

R5's two test screens, from the study before this design and not read again here: the built-in panel of the AMD computer says 10 bits, BT.2020 and PQ, about 617 cd/m2 at the brightest and 400 for a full picture. The external screen has no HDR.

**When the screen says wrong things:**

- Numbers that cannot be right are not used: a brightest light under 203 or over 10000 becomes 1000. That is the rule of #6583.
- Linux corrects known bad screens in `drm_edid.c`, and the driver inside R5 has that list.
- A person can turn HDR off for one screen. That is remembered with the screen, as its place and size are.
- The first time, the screen shows a test picture and asks "Do you see this well?". Without an answer it goes back after 12 seconds, as with a new resolution in Settings, Display.

**Back to an ordinary picture.** HDR is a state of the driver that stays until somebody clears it: Linux keeps the metadata with the connector, also when a screen goes off (`drm_atomic_state_helper.c:729`), and `r5_drm_screen_commit()` does not touch it. So the rule is: **every commit writes all four settings for every screen, and "nothing asked" means ordinary.** Then each way out ends well:

| What happens | What brings it back |
|---|---|
| The film stops, leaves full screen, or the program quits or crashes | The window is gone or smaller: app_server commits without HDR |
| The program hangs | The window still fills the screen. Any window over it, the Team Monitor for one, ends full screen, and with it HDR |
| Log out, another person, the lock screen | Same: Sign in lies over it |
| app_server crashes | The driver closes the screens (`r5_drm_screen_close()`). That has to clear the four settings too, which it does not do now |
| Sleep | `amd_gpu` refuses to sleep now. When it can: ordinary before, and again HDR only when the film asks |
| A crash of the whole computer | The next start sets the screen up from the beginning. Whether every screen then leaves HDR by itself is not known |

## 5. What programs get

**Vulkan** (games, and `BVideoView` itself). Mesa already has both extensions switched on for RADV, ANV and Lavapipe: `VK_EXT_swapchain_colorspace` and `VK_EXT_hdr_metadata` (`radv_instance.c:215`, `radv_physical_device.c:872`). R5's surface does nothing with them. It needs:

- `A2B10G10R10` with `VK_COLOR_SPACE_HDR10_ST2084_EXT` in its list, only when the window is on a screen where HDR works and is on;
- a `set_hdr_metadata` call that hands the numbers to app_server, as Mesa has for Wayland (`wsi_common_wayland.c:1474`);
- shared pictures that say which format and colours they have. `CompositorShare` takes 32-bit ones without that.

When a game with an HDR picture is not full screen, app_server converts it with the same table as a film. So a program never has to know when HDR starts and stops.

**app_server and the driver.** `r5_screen_calls.h` gets a format in `r5_screen_buffer`, the four settings in `r5_screen_output`, and in the answer the depth that was really set. These calls are private and change together with the driver, so nothing old breaks. The accelerant passes them on in new hooks beside those in `r5_display_outputs.h`.

**Where `color_space` stops.** Haiku has pixel layouts with 10 and 16 bits: `B_RGB30`, `B_RGB48`, `B_RGBA64` (`GraphicsDefs.h`). They only say how the bits lie. None says which curve or which colours, and there is no type with floating point numbers. `BBitmap`, `BView` and `rgb_color` are 8-bit sRGB in practice. Adding "B_RGB30_PQ" would mix two things and still not say how bright. So `color_space` stays as it is, and HDR goes through the Graphics Kit.

**A call for applications,** in `libr5graphics`, shaped as `BScreen::GetMonitorInfo(monitor_info*)`:

```cpp
struct screen_light {
	bool	hdr;			// this screen can show it, and it is on
	float	brightest;		// cd/m2, a small part of the screen
	float	brightest_full;	// cd/m2, the whole screen
	float	darkest;
};
status_t r5_get_screen_light(screen_id screen, screen_light* light);
```

`BVideoView` needs no new call: the player hands over its pictures and the view does the rest, as now. `BVulkanView` gets one, to ask for an HDR picture. Names are settled when it is built.

## 6. Steps

| Step | What | Risk |
|---|---|---|
| H0 | Record Linux on both test computers (below). No code | None, but it takes a start of Linux on each |
| H1 | Read HDR from the EDID, and show it in Settings, Display: "HDR: yes, up to 600 cd/m2". Host test with recorded EDIDs | Small |
| H2 | The driver calls: 10-bit buffer and the four settings, always written, and the depth read back. A test program shows a test picture for 10 seconds. AMD first | **The largest:** a black screen. It goes back by itself after a time, and it is behind a setting |
| H3 | app_server: a buffer of its own for a full-screen window, and every way back of section 4 | Large. It touches the path that every frame takes. Needs `gpu_multi_scanout` to be good first |
| H4 | Films: `BVideoView` with a PQ table for the screen | Small after H3. Needs the player's GPU road (`show`) on by default |
| H5 | Games: Mesa's surface, and `r5_get_screen_light()` | Middle. New Mesa packages |
| H6 | Intel: the same steps on an Intel computer whose screen has HDR | Its screen code is still off by default (#6493), and it is not known here whether R5 has a fitting screen |
| H7 | Later: the whole desktop in HDR | Very large: every part that mixes colours, among them Skia, shadows, glass and Lavapipe. Not before H1 to H6 are used daily |

**What must be recorded from Linux first (H0).** `AGENTS.md` asks for the reference before the first test on hardware. For each computer: the same film full screen in HDR and ordinary, on the built-in panel and on an external HDR screen.

- the properties before, during and after (`modetest -c -p`, or `drm_info`);
- the EDID as raw bytes, and the panel's registers over AUX: 0x340 to 0x359 on Intel;
- the depth and form on the wire, and the link speed;
- an mmiotrace of the change to HDR and back;
- how long the screen is black;
- the brightness keys during HDR.

**What R5 lacks for the tests:** an external HDR screen with HDMI, as far as the study before this design shows. Without one, only the built-in panel can be tested. The numbers of brightness can only be judged by eye without a light meter.

## 7. Choices for the owner

1. **When does HDR start?** Advice: **by itself when a film or game fills an HDR screen,** with a switch per screen in Settings, Display, on after the test question was answered with yes. The other way is a switch for the whole desktop, as Windows has; that waits for H7.
2. **An HDR film in a window on an HDR screen.** Advice: **the ordinary picture,** until H7. Otherwise the whole screen has to change for one window.
3. **Which computer first?** Advice: **AMD, on its built-in panel.** Its driver is on by default, its panel says that it has HDR, and no screen has to be bought for H0 to H4.
4. **An external HDR screen for the tests.** Advice: **wait until H4 works on the panel,** then one with both HDMI and DisplayPort.

Nothing here needs a decision today. H0 and H1 can start after choice 3.

## Not in this plan

- HDR10+ and Dolby Vision, which change the light for each scene. The first needs its own reader, the second a licence.
- Pictures (photos) in HDR.
- HDR through Chromecast or a recording of the screen.
- Lavapipe: a computer without a supported card has no HDR.
