# Display on DCN 2.1 (second screen over HDMI)

<!-- SPDX-License-Identifier: MIT -->

Status 27 Nov 2026: steps 1, 2a (read only), 2 (opt-in test pattern on HDMI) and 4 (opt-in, app_server with more than one screen) are written. Step 3 is a plan. Nothing in this document is tested on the 5625U yet.

This is the display track that `GPU-ARCHITECTURE.md` keeps apart ("Display stays a separate track") and `GRAPHICS.md` calls the second problem: modes, more than one monitor, vsync, and putting a frame on a screen. The GFX9 ring, RADV and the compositor are the other problem and stay as they are. None of the GFX9 contracts in `GRAPHICS.md` change for this track.

## Where we start

- Machine: Ryzen 5 5625U, PCI `1002:15e7`, HP subsystem `103c:8a31`. Display engine DCN 2.1 (Renoir/Barcelo). `radeon_hd` row: `RHD_DISPLAY_DCN, 2, 1`.
- The UEFI GOP lights the internal 1920x1080 eDP panel and leaves its framebuffer in VRAM. `radeon_hd` maps that framebuffer and never programs DCN: every DCE mode, PLL, encoder and DPMS path returns early on DCN (`mode.cpp`, `pll.cpp`, `display.cpp`, `accelerant.cpp`).
- The VBIOS is atomfirmware (master data table format 2). The accelerant already reads its display object table 1.4. On the 5625U (boot 55 syslog) it lists 6 paths: eDP (path 0, I2C id `0x90`, HPD pin `0x1`), **HDMI A (path 1, I2C id `0x91`, HPD pin `0x2`)**, and two DisplayPort paths (USB-C).
- Found while writing step 1: `gpio_general_populate()` reads the atomfirmware `gpio_pin_lut` with the old 4-byte `ATOM_GPIO_PIN_ASSIGNMENT`. The v2.1 entry is 8 bytes (`atom_gpio_pin_assignment`), so every pin comes out as `hwPin 0x0` and no connector finds its I2C or HPD pin. Step 1 does not change that function (the DCE paths use it); it reads the table itself. Step 2 fixes it.

## The steps

Each step is one PR and one 5625U boot. Step 1 only reads and is on by default on DCN 2.1, with a setting to turn it off. Steps 2 and later write display registers and stay opt-in until their boot passes, like the GFX9 stages. The software path and the firmware picture on the panel stay the fallback at every step.

### Step 1: hotplug and EDID (written, read-only for the picture)

What it does, once at accelerant start, for each HDMI and DVI connector in the VBIOS:

1. Takes the I2C id and HPD pin id from the display path records.
2. Looks both up in `gpio_pin_lut` the way `bios_parser2.c` does (`get_gpio_i2c_info()`, `bios_parser_get_gpio_pin_info()`): match `gpio_id`, take `data_a_reg_index` and `gpio_bitshift`.
3. Maps the A register to a DDC pad and the bit to an HPD number the way `hw_translate_dcn21.c` `offset_to_id()` does. An address that is not one of the DCN 2.1 pads below is not used.
4. Reads the hotplug state: `DC_GPIO_HPD_Y` (the pin, readable in every mode, `hw_gpio.c`), and `HPDn_DC_HPD_CONTROL` and `HPDn_DC_HPD_INT_STATUS` (the sense bits count only when `DC_HPD_EN` is set). Pure reads.
5. Reads the EDID over that DDC pad with the existing Haiku DDC code (`ddc2_read_edid1`), bit-banged through `DC_GPIO_DDCn_MASK/A/EN/Y`. The three registers it writes are saved first and put back after. Deliberate difference: Linux reads the EDID with the DC_I2C hardware engine (`dce/dce_i2c_hw.c`); bit-banging the same pad is what Linux's own software engine (`dce/dce_i2c_sw.c`) does, and it leaves the DC_I2C arbitration alone, which the firmware or DMCUB may hold.
6. Logs connector, DDC pad, HPD number, raw HPD registers, connected yes or no, monitor name, vendor and product, and the preferred mode (first detailed timing).

It does not add a display to `gDisplay[]`, so app_server, the mode list and the Display page see exactly what they saw before. It is skipped on any GPU that is not DCN 2.1. `dcn_hdmi_probe false` in the radeon_hd settings turns it off. QEMU has no `radeon_hd` device, so the code never runs there.

Registers (absolute dword index = `DMU_BASE` segment 2 `0x34C0` + offset; byte address = index x 4):

| Register | Offset | Source |
|---|---|---|
| `DC_GPIO_DDC1_MASK/A/EN/Y` | `0x28d0`..`0x28d3` | `dcn_2_1_0_offset.h` |
| `DC_GPIO_DDC2`..`DDC5` | `0x28d4`, `0x28d8`, `0x28dc`, `0x28e0` (+0..+3) | same |
| `DC_GPIO_DDCVGA_*` | `0x28e8`..`0x28eb` | same |
| `DC_GPIO_HPD_A`, `DC_GPIO_HPD_Y` | `0x28f5`, `0x28f7` | same |
| `HPD0_DC_HPD_INT_STATUS`, `HPD0_DC_HPD_CONTROL` | `0x1f14`, `0x1f16`, stride 8 up to HPD4 | same |
| DDC CLK bit 0, DATA bit 8, `AUX_PADn_MODE` bit 16 | | `dcn_2_1_0_sh_mask.h` |
| `DC_HPD_SENSE` bit 1, `DC_HPD_SENSE_DELAYED` bit 4, `DC_HPD_EN` bit 28 | | same |
| HPD n uses block HPD(n-1) | | `hw_factory_dcn21.c` (`ONE_MORE_n`) |

Firmware: none. Risks: a wrong pad mapping would bit-bang another pad; the table check above refuses any address that is not a DDC pad, and the eDP connector is never probed. An empty port costs a few NACKed reads.

The 5625U boot must show (monitor on HDMI, from `/var/log/syslog`, at app_server start, after the `connector_probe_object_v14` lines):

```
radeon_hd: dcn hdmi: connector 1 HDMI A i2c 0x91 ddc DDCn (reg 0x....) hpd pin 0x02 HPDm (reg 0x5db5 bit b)
radeon_hd: dcn hdmi: connector 1 hpd control 0x........ status 0x........ gpio y 0x........ sense 0|1|off pin 0|1
radeon_hd: dcn hdmi: connector 1 connected yes (hpd high, edid yes)
radeon_hd: dcn hdmi: connector 1 monitor "<name>" vendor <PNP> product 0x.... edid 1.3|1.4
radeon_hd: dcn hdmi: connector 1 preferred mode 1920x1080 60.00 Hz pixel clock 148500 kHz
```

and the same boot without the monitor: `connected no (hpd low, edid no)`. The panel looks as before. Which DDC pad and HPD number HDMI uses comes from this VBIOS; the boot records them.

### Step 2a: what the firmware left (written, reads only)

Part of the step 1 probe (same switch). Logs, once: `DMCUB_CNTL` (is the DMCUB running for the panel), `DENTIST_DISPCLK_CNTL`; for OTG 0 to 3 the control word (on or off), total and active size, `OTGn_PIXEL_RATE_CNTL` and the frame counter; for HUBP 0 to 3 `DCHUBP_CNTL` and the primary surface address (the panel's must be the boot framebuffer); OPP and DPG control; `DIGn_DIG_FE_CNTL` and `DIG_BE_CNTL` for DIG 0 to 4; and which VBIOS display tables exist with their revision (`atom_parse_cmd_header`). Lines start with `radeon_hd: dcn head:`. Step 2 needs this boot's answers: which OTG the panel uses, which DIG drives eDP, and whether `setpixelclock` is v1.7, `digxencodercontrol` v1.5 and `dig1transmittercontrol` v1.6.

### Step 2: one HDMI head with a test pattern (written, opt-in)

Goal: colour squares on the HDMI monitor at its EDID mode, with the panel untouched. Opt-in: `dcn_hdmi_modeset true` (`dcn21_head.cpp`).

This is Linux DC's sequence for a stream **without a plane**: the stream is lit, and the OPP's display pattern generator (DPG) fills it. Linux does exactly this when a stream has no plane yet (`dcn20_blank_pixel_data()` keeps the DPG on). With `visual_confirm` on, Linux draws colour squares there instead of black; R5 uses that pattern so the owner can see the link works. No HUBP, DPP or MPC runs, so no watermark, DET or DISPCLK change reaches the panel's pipe.

The link runs in DVI (TMDS) mode: every HDMI monitor must accept DVI, it needs no infoframes, and single link carries up to 165 MHz (1920x1080 at 60 Hz is 148.5 MHz). A mode above 165 MHz is skipped and logged.

#### The sequence, side by side with Linux

Linux v6.12, `drivers/gpu/drm/amd/display/dc/`, for DCN 2.1 (`dcn21_init.c` names which `dcn20`/`dcn10` functions it uses). Left: what Linux calls, in order. Right: what R5 does.

| # | Linux (file, function) | R5 (`dcn21_head.cpp`) |
|---|---|---|
| 0 | `core/dc_resource.c` `resource_map_clock_resources()`: a TMDS stream gets the first free PLL; the panel (DP) uses the DP DTO | COMBO PHY PLL0 |
| 0 | `link/link_factory.c` `translate_encoder_to_transmitter()` | same mapping from the VBIOS encoder object |
| 1 | `hwss/dce110/dce110_hwseq.c` `dce110_apply_single_controller_ctx_to_hw()`: `disable_stream_gating` (`dcn20_disable_stream_gating`: DSC only) | nothing: no DSC |
| 2 | `opp/dcn10/dcn10_opp.c` `opp1_program_fmt()` with `resource_build_bit_depth_reduction_params()` (8 bpc, `DITHER_OPTION_SPATIAL8`) and clamping `CLAMPING_FULL_RANGE` | same fields and values |
| 3 | `opp1_set_dyn_expansion()` (DVI: reset only) | same |
| 4 | `hwss/dcn20/dcn20_hwseq.c` `dcn20_enable_stream_timing()`: `set_pixel_rate_div` | none in `dccg21_funcs` |
| 5 | `optc/dcn10/dcn10_optc.c` `optc1_enable_optc_clock(true)`, two `REG_WAIT` of 1 ms | same, same limit |
| 6 | `dce/dce_clock_source.c` `dcn20_program_pix_clk()` → `dce112_program_pix_clk()` → `bios/command_table2.c` `set_pixel_clock_v7()`; then `dce112_program_pixel_clk_resync()` | VBIOS `setpixelclock` v1.7 with the same parameters; `PHYPLLA_PIXCLK_RESYNC_CNTL` deep colour 0 |
| 7 | `optc1_program_timing()` (incl. `set_vtotal_min_max`, `program_global_sync`, `set_vtg_params`, data format, H timing) | same registers; global sync values differ, see below |
| 8 | `set_out_rate_control` | none in the DCN 2.0 MPC |
| 9 | `opp1_pipe_clock_control(true)`, `opp2_program_left_edge_extra_pixel()` (RGB: 0) | same |
| 10 | `dcn20_blank_pixel_data(true)` → `opp2_set_disp_pattern_generator()` | same, colour squares (Linux's `visual_confirm` value) |
| 11 | `optc/dcn20/dcn20_optc.c` `optc2_enable_crtc()` | same |
| 12 | `dcn20_wait_for_blank_complete()`: up to 1000 × 100 µs | same; a timeout is an error |
| 13 | `optc1_set_drr()` with zero → `optc2_setup_manual_trigger()`; `optc1_set_static_screen_control(0, 2)` | same |
| — | — | **added**: the frame counter must move within 100 ms, so a missing pixel clock stops here, before the PHY |
| 14 | `dcn20_setup_vupdate_interrupt()` with `dcn10_get_vupdate_offset_from_vsync()` | same position register; no interrupt handler |
| 15 | `set_drr`, `set_static_screen_control` again | same |
| 16 | `dio/dcn10/dcn10_stream_encoder.c` `enc1_dig_connect_to_otg()` | same |
| 17 | `link/link_dpms.c` `link_set_dpms_on()`: `dcn10_link_encoder_setup(DVI)` | same |
| 18 | `link/hwss/link_hwss_dio.c` `setup_dio_stream_attribute()`: `enc1_setup_stereo_sync()`, `enc1_stream_encoder_dvi_set_stream_attribute()` → `encoder_control_digx_v1_5()` | same; VBIOS `digxencodercontrol` v1.5 |
| 19 | `update_info_frame` | none for DVI |
| 20 | `enable_link_hdmi()`: `setup_dio_stream_encoder()` (`dcn10_link_encoder_connect_dig_be_to_fe`), `dcn10_link_encoder_enable_tmds_output()` → `transmitter_control_v1_6()` | same; VBIOS `dig1transmittercontrol` v1.6 |
| 21 | `dcn20_enable_stream()`: `setup_stream_encoder` again, info frame, `set_early_control` (empty on DCN 2.x) | the bit is already set |
| 22 | `unblank_stream` | DP only, not called for DVI |

#### Deliberate differences

- **DVI, not HDMI signalling.** Linux picks HDMI when the EDID has an HDMI block. DVI needs no AVI infoframe, no audio, no scrambling. Safe: every HDMI sink must accept DVI. HDMI signalling (infoframes, audio, above 165 MHz) is a later step.
- **No DISPCLK, DCFCLK or watermark update** (`clk_mgr/dcn21/rn_clk_mgr.c` `rn_update_clocks()`, `hubbub` watermarks). Linux runs these through DML for the planes. With no plane on this pipe nothing fetches memory, so watermarks have no effect; DISPCLK stays what the firmware set for the panel. Step 2a logs it. If the OTG's DIO FIFO reports errors (`OTGn_PIXEL_RATE_CNTL`, logged at the end), step 3 adds the clock update.
- **Global sync without DML.** VSTARTUP is the last blank line before active, VUPDATE offset 0 width 1, VREADY 1. These only time the HUBP fetch, which this pipe does not have. Step 3 takes them from DML.
- **No DMCUB.** On Renoir Linux sends the VBIOS tables through DMCUB (`dmub_command_table = true` in `resource/dcn21/dcn21_resource.c`); `bios/command_table2.c` runs the same tables through the interpreter when there is no DMCUB service, and R5 does that. R5 does not reset or load the DMCUB the GOP may run for the panel. Because the interpreter and a running DMCUB could meet on the same PHY, DCCG and SMU registers, step 2 does not start while `DMCUB_CNTL` shows the DMCUB enabled (review, 28 Nov 2026).
- **No `init_hw`.** Linux's `dcn10_init_hw()` re-initialises the display at driver load unless it keeps the firmware state (seamless boot). R5 keeps the firmware state for everything it does not start.
- **No PSR, no FreeSync (DRR), no DSC, no audio.** None of them is needed to show a picture; each is a later step.
- **EDID by bit-bang, not the DC_I2C engine** (step 1): see step 1.

Values that come from hardware: the PHY, DIG, HPD and DDC pad from the VBIOS records and `gpio_pin_lut`; the mode from the EDID; the free OTG and DIG from the registers; the table revisions from the VBIOS.

Test: one boot with `dcn_hdmi_modeset true` (`boot-next hdmi`, boot 2) and the monitor attached. Expect colour squares on HDMI, the panel unchanged, and:

```
radeon_hd: dcn head: connector 1 start (dcn_hdmi_modeset true)
radeon_hd: dcn head: connector 1 otgN digT phy T pll combophy0 hpdM mode 1920x1080 total 2200x1125 148500 kHz dvi
radeon_hd: dcn head: otgN clocks optc on otg on
radeon_hd: dcn head: setpixelclock: No error, pixel rate 0x........
radeon_hd: dcn head: otgN control 0x........ frames A -> B in 100 ms      (B > A, about 6 frames)
radeon_hd: dcn head: digxencodercontrol stream setup: No error
radeon_hd: dcn head: dig1transmittercontrol enable: No error
radeon_hd: dcn head: head on: otgN control ... digT fe ... be ... dpg ...
```

### Step 3: the HDMI pipe reads a buffer (not written yet)

Goal: the HDMI pipe from step 2 shows a buffer in VRAM instead of the pattern, while the panel keeps running; both stable for minutes. Opt-in: `dcn_hdmi_scanout true`.

- Power the HUBP/DPP pair of that pipe up (`DOMAINn_PG_CONFIG`, `hwss/dcn21/dcn21_hwseq.c`), program the HUBP for a linear ARGB8888 surface in the VRAM pool (`hubp/dcn21/dcn21_hubp.c`), DPP in bypass (`dpp/dcn20`), one MPCC from that DPP to the OPP (`mpc/dcn20`), and turn the DPG off.
- Watermarks, DET and DISPCLK/DPPCLK for two active pipes, computed from `dcn2_1_soc` and `dcn2_1_ip` (`resource/dcn21/dcn21_resource.c`) and the DML formulas for two linear surfaces, not guessed. DISPCLK goes up through the SMU mailbox `rn_clk_mgr_vbios_smu.c` uses (R5 already talks to SMU 12, `r5_smu12.cpp`) and is never lowered while the panel runs. VSTARTUP, VUPDATE and VREADY come from the same formulas.
- The panel's pipe stays the GOP's. Taking it over is a later step, not part of this track.
- Hotplug: the HPD interrupt (`DC_HPD_INT_CONTROL`) moves into the kernel, so unplug and replug turn the head off and on.

Why it is not written yet: it changes resources the panel shares (HUBBUB arbitration, DISPCLK). Its values depend on what step 2a and step 2 report on the 5625U (which pipe is free, the DISPCLK the GOP set, whether the VBIOS tables run under the Haiku interpreter). Writing it before that boot would mean guessing.

Risks: an underflow from wrong watermarks also hits the panel; raising DISPCLK can blank the panel for a frame; a bad surface address shows garbage (VMID 0 physical addressing, not a hang). Test: one boot, 10 minutes of desktop use on the panel with a moving picture on HDMI, one unplug and replug; the underflow bits stay 0.

### Step 4: app_server with more than one screen (written, opt-in)

Goal: an extended desktop. Switch: `multi_screen true` in `~/config/settings/kernel/drivers/radeon_hd` (off by default; with it off, or with one screen, nothing changes). `multi_screen_test_output <w>x<h>` adds a **test screen in memory** to the right of the main screen, so step 4 can be tested without a second monitor or step 3.

#### How it works

Haiku has the pieces for more than one screen and leaves TODOs where the second screen would go. Step 4 fills those, in Haiku's own classes:

| Haiku class | Haiku today | Step 4 (R5) |
|---|---|---|
| `ScreenManager::_ScanDrivers()` | one `AccelerantHWInterface` ("Eventually we will loop ... to support multiple monitors") | with `multi_screen true`, every further output is a `Screen` too: `R5OutputHWInterface` (`distro/app_server/R5OutputHWInterface.cpp`), a `HWInterface` with its own id, mode, mode list and monitor info |
| `VirtualScreen::AddScreen()` | "this works only for single screen configurations": the last screen's engine and interface | the first screen is the main screen and owns the drawing engine; each further screen sits right of the one before, top aligned |
| `VirtualScreen::UpdateFrame()` | "compute virtual size depending on the actual screen position!" | the desktop is the union of the screens at their places; the main interface gets the others (`HWInterface::R5SetOutputs()`) |
| `VirtualScreen::ScreenByID()` | for `B_MAIN_SCREEN_ID` the *last* screen | the exact id; `B_MAIN_SCREEN_ID` is the first |
| `Desktop::_DetermineScreenFor()` | "choose the screen depending on where most of the area is" | that, so `BScreen(window)` is the screen the window is on |
| `Desktop::GetScreenFrame()` | `Screen::Frame()` (always at 0, 0) | the screen's place on the desktop |
| `Desktop::_ScreenChanged()` | the drawable region and the input bounds are that one screen | with more than one screen, all of them |
| `ServerApp` `AS_VALID_SCREEN_ID`, `AS_GET_NEXT_SCREEN_ID`, `AS_GET_MONITOR_INFO` | only the main id; "for now, just say we're the last one"; the id is not used | every screen; the next one; that screen's monitor |
| input_server `fFrame` | the main screen | the desktop for relative pointers; a device with absolute coordinates (touch screen, tablet) maps onto the main screen |
| Display page (`DisplayScreens.cpp`) | the main screen | every screen through `BScreen::SetToNext()`; the screen picture shows them at their places with the monitor's name |

**One drawing buffer for the whole desktop.** app_server draws (Painter, Skia, the compositor) into the main interface's back buffer, which with more than one screen covers the whole desktop. Every write to a front buffer goes through one place, `HWInterface::_CopyToFront()`, in desktop coordinates: the copy after drawing, the software cursor, and the cursor-area restore. With outputs, it splits each rectangle between the main front buffer at (0, 0) and every output's front buffer at its place. With no outputs it is Haiku's transfer, unchanged. The compositor needs no change for this: it sizes its frame from the back buffer and composes the whole desktop.

#### Compared with Haiku and with Linux

- **Haiku** intends one `Screen` per output in one `VirtualScreen` (`ScreenManager`, `BScreen` ids, `screen_configuration` with a frame per screen). Step 4 uses exactly those; nothing new is added to the public API. Where Haiku has a TODO, the table above says what R5 does.
- **Linux** (DRM/KMS) gives each CRTC a framebuffer and an offset: the compositor (X, Wayland) draws one large desktop and each head scans out its part. R5 draws one large desktop too, but each screen gets a **copy** of its part, because the main screen today is the firmware framebuffer, which cannot scan out a part of another buffer. When step 3 gives a head a buffer of its own, that head can scan out its part directly instead of being copied (a later change in `R5OutputHWInterface`).

#### Deliberate differences and limits

- Screens sit side by side, top aligned, in `ScreenManager` order. Moving them on the Display page is not wired to app_server yet; the tiles do not move.
- The mode menus on the Display page set the main screen. The test screen has one mode.
- With more than one screen the compositor's direct GPU scanout and the GPU back-to-front copy are off (they cover one screen); the damaged rectangles are copied by the CPU. The hardware cursor is off (it lives on one head); the cursor is drawn in software on every screen.
- The R5 wallpaper and the Tracker desktop window cover the main screen; other screens show the desktop colour. The Deskbar stays on the main screen (`BScreen(B_MAIN_SCREEN_ID)`).
- With screens of different heights, the area below the shorter screen is not part of the desktop region, but the relative pointer can still enter the bounding rectangle there.
- A real second head is step 3: then `ScreenManager` adds an `R5OutputHWInterface` whose front buffer is that head's scanout buffer.

#### Test without the laptop

`multi_screen_test_output 1280x720` makes a 1280x720 screen in memory. Every 20 s for the first minute, then every minute, it writes `/tmp/r5-screen-<id>.ppm`. In QEMU the main screen is QEMU's own display (screendump); the test screen's file is read out of the image afterwards with `bfs_shell`. QEMU's virtio-gpu with two outputs was not chosen: Haiku's `virtio_gpu` driver drives one scanout, and teaching it a second would test a QEMU driver rather than app_server.

Result, QEMU/KVM 27 Nov 2026 (1280x800 main screen, 1280x720 test screen): `app_server: multi_screen: 1 more screen(s), desktop 2560x800, back buffer 2560x800: No error`; the main screen unchanged; the test screen's picture showed the desktop colour and the pointer cut at the seam, half on each screen. Not covered: a window on the second screen, the Display page with two screens, RADV.

On the 5625U: boot 3 of `boot-next hdmi` runs the same test on RADV with the real compositor.

## Code layout (owner's decision, 27 Nov 2026)

The display code lives inside `radeon_hd`, not in a separate add-on.

- **Mode setting is in the accelerant**, as Haiku does it for DCE: it has the VBIOS parse and the atom interpreter, and app_server talks to it through the accelerant hooks. The kernel side stays small (later: the hotplug notification and vblank, through the R5 interface below).
- **One set of files per DCN version**, in `distro/graphics/src/add-ons/accelerants/radeon_hd/`:
  - `dcn_display.cpp`, `dcn_display.h`: version-neutral. The version table, the crash marker, the DCN lock, the switch-off, the VBIOS `gpio_pin_lut` lookup, EDID helpers, the connector loop.
  - `dcn21_hotplug.cpp` (steps 1 and 2a), `dcn21_head.cpp` (step 2), `dcn21_regs.h`: DCN 2.1 only, behind one `dcn_ops` table (`gDcn21Ops`).
  - DisplayPort: `dcn21_aux.cpp`, `dcn21_dp.cpp`, `dcn21_dp.h`, `dcn21_dp_regs.h`; `dcn21_head.h` shares the pipe part of the head (section "DisplayPort over USB-C").
- **One table picks the version.** The radeon_hd device table (`driver.cpp`) already gives every PCI ID its display version (`RHD_DISPLAY_DCN, 2, 1` for `15e7`, `1636`, `1638`, `164c`). `kDcnVersions[]` in `dcn_display.cpp` maps that version to its `dcn_ops`. No PCI ID appears in the DCN code.
- **A later AMD generation** (for example DCN 3.x) is a new `dcnNN_*` set and one row in `kDcnVersions[]`. Nothing else changes.

## Failure isolation (owner's requirement, 27 Nov 2026)

When DCN fails, it must not take the rest of the driver with it: the GFX ring, RADV, the compositor and the panel on the firmware framebuffer go on.

1. **No unbounded wait, no panic.** Every register wait has Linux's limit (`REG_WAIT` 1 ms for the clocks, 1000 × 100 µs for the DPG). The DDC read uses Haiku's DDC code, which retries a fixed number of times with its own I2C timeouts. A VBIOS table that loops is stopped by the interpreter after `ATOM_OP_JMP_TIMEOUT` (5 s, `atom.cpp`). Every step returns a `status_t`; none calls `panic()` or `debugger()`. Step 1 and 2 run only in the accelerant; there is no kernel DCN code yet, so there is no kernel input to check. When the kernel calls of the R5 interface below come (step 3), each one checks the head number, the buffer handle and every size from the accelerant before it uses them.
2. **A failed step switches DCN off for this boot.** `dcn_switch_off()` logs why (`radeon_hd: dcn: off for this boot: ...`), step 2 first turns its own OTG and PHY off again, and no later DCN step runs. The panel's pipe was never touched, so it stays on the firmware picture. The GPU side does not know DCN exists.
3. **Crash marker.** Before each step that touches DCN registers (`pipes`, `hotplug`, `head`), `dcn_marker_arm()` writes `armed <step> <generation>` to `/boot/system/settings/radeon_hd_dcn_marker` (the user settings directory if that is not writable) and `fsync`s it; the step's return clears it. If app_server restarts in the same boot, or the next boot starts, and finds the marker armed, the last start died inside that step: the marker becomes `failed <step> <generation>`, DCN stays off, and the syslog says `radeon_hd: dcn: the last start did not finish step <step> (crash or hang)`. The generation is taken from the radeon_hd settings files (time and size): when the settings change, as `boot-next hdmi` does for every boot of the stick, DCN gets one new try. So a stick never ends in a crash loop: at most one failed start per settings change.
4. **Apart from the GPU code.** The DCN files share no state with the GFX9 ring, the GART or RADV. The DCN lock (`sDcnLock` in `dcn_display.cpp`) is taken only there, never while a GPU lock is held, and no DCN path calls into GPU code. The only shared things are the MMIO mapping and the VBIOS image, both read-only to the GPU code's view of DCN.
5. **What cannot be isolated.** The accelerant runs inside app_server: a crash in the DCN code ends app_server (launch_daemon starts it again; the marker then keeps DCN off). A DCN register write that hangs the GPU or the bus, or a VBIOS table that faults the machine, takes the whole system down; no software layer can stop that. The marker covers it on the next boot: that boot skips DCN and logs why. A kernel fault caused by DCN would be the same; the only DCN code in the kernel is the read-only probe below.
6. **No write before the registers answer** (added 28 Nov 2026, after stick 1). Before any step that writes, `check_access` (`dcn21_check_access()`) reads, and only reads:
   - `DC_PINSTRAPS`, the first DCN register Linux reads (`read_dce_straps()` in `resource/dcn21/dcn21_resource.c`); all ones is not a strap value;
   - every OTG: the firmware drives the panel, so one OTG must be on with a horizontal total a real mode has.

   If either fails, DCN is off for the boot (`radeon_hd: dcn: registers do not answer: ...`) and nothing is written. Every value that is logged or used is checked for `0xffffffff` too: the HPD sense and pin, the DMCUB state, and the DDC pad registers right before the bit-bang.

## Register access: stick 1 (28 Nov 2026)

The first 5625U stick of this PR (commit `2b017df33a`, syslog in `R5OS-hdmi/generated/boot-5625u-54`) failed:

- **What it showed.** With the HDMI monitor attached, every DCN register the accelerant read returned `0xffffffff`: DMCUB, DISPCLK, all four OTGs, HUBPs, DIGs, HPD and GPIO. Step 2a logged that and treated it as data (`dmcub ... (running)`, `sense 1 pin 1`). Step 1 then bit-banged the DDC pad, which **writes** DCN GPIO registers, and the machine froze.
- **The crash marker worked.** The next two boots logged `the last start did not finish step hotplug` and came up without DCN. After `boot-next hdmi` changed the settings, DCN tried again and froze again, as designed (one try per settings change).
- **What is not the cause.** The addresses are the ones Linux uses: `DMU_BASE` segment 2 is `0x34C0` (`renoir_ip_offset.h`, the same table whose `GC_BASE` the working GFX9 code uses), the offsets are `dcn_2_1_0_offset.h`, and the byte address is (base + offset) × 4, as in `amdgpu_device_rreg()`. The accelerant reads through a clone of the kernel's own register area (`registers_area`, BAR5 `0xd0500000`, 512 KiB, the area the GFX9 ring and the SMU mailbox use), and every DCN offset lies inside it. Linux reads these offsets directly too (below `rmmio_size`, no indirect access). The SMU mode-2 reset the GPU start sends on `15e7` is what Linux does at init on Renoir too (`soc15_need_reset_on_init()` in `amdgpu/soc15.c`: "CP hangs in IGT reloading test on RN, reset to WA").
- **What is open.** Why the DCN block answers all ones at the moment the accelerant reads it. Candidates are a display block left without a register path after the GPU start (Linux re-initialises the display after its reset: `amdgpu_dm` then `dc_hardware_init()`), or a display power state the firmware left. The next boot decides it: the kernel now logs `radeon_hd: dcn early: before gpu start: ...` and `... after gpu start: ...` (`dcn21_early.cpp`, reads only: `DC_PINSTRAPS`, `DMCUB_CNTL`, OTG 0 to 3, OTG 0's horizontal total). The accelerant's gate also logs the SMU mailbox response it reads through the same mapping, so a dead mapping and a silent DCN block can be told apart.
- **Stick 2 (`fb2ccad8dc`, 28 Nov, `boot-5625u-55`).** No hang on any boot; the gate said `registers do not answer: DC_PINSTRAPS 0xffffffff (smu response 0x00000001)` and kept DCN off. The kernel read all ones **already before the GPU start** (`[7.474] dcn early: before gpu start: pinstraps 0xffffffff ...`), and the same after. So the mode-2 reset is not the cause, and the SMU mailbox answers through the same mapping.
- **What Linux does differently, checked in v6.12.** Linux takes Renoir's register bases (and so `15e7`'s) from the IP discovery table: `amdgpu_discovery_set_ip_blocks()` sends `CHIP_RENOIR` to the default case, `amdgpu_discovery_reg_base_init()`. The display code itself still uses the static `DMU_BASE` of `renoir_ip_offset.h` (`dcn21_resource.c`, `BASE_INNER`). Registers go direct when `reg * 4 < rmmio_size` (BAR5, 512 KiB), otherwise through `pcie_rreg` (`amdgpu_device_rreg()`). The DCN offsets are below 512 KiB, so Linux reads them directly from BAR5, as R5 does. The memory size Linux uses for the discovery table is `mmRCC_CONFIG_MEMSIZE` at dword `0xde3`, not the old `CONFIG_MEMSIZE` byte offset `0x5428` R5's `radeon_hd_init` reads (all ones on this chip).
- **Stick 3 probe** (`dcn21_early.cpp`, before the GPU start). It reads `DC_PINSTRAPS` through every path and logs which one answers:
  - direct BAR5 with each DMU segment (`0x12`, `0xC0`, `0x34C0`);
  - the DMU base from the IP discovery table, read the way `amdgpu_discovery_read_binary_from_mem()` does: `RCC_CONFIG_MEMSIZE << 20 - 64 KiB`, through `MM_INDEX`/`MM_INDEX_HI`/`MM_DATA` (`amdgpu_device_mm_access()`);
  - indirect through `MM_INDEX`/`MM_DATA` (register space);
  - indirect through `PCIE_INDEX2`/`PCIE_DATA2` (`amdgpu_device_indirect_rreg()`, `nbio_v7_0`);
  - `MM_INDEX`/`MM_DATA` through the I/O BAR 4.

  It also logs `RCC_CONFIG_MEMSIZE` and `IP_DISCOVERY_VERSION`. The only writes are to the bus interface's index registers, as Linux does for each indirect read; each is put back. Nothing in DCN is written, and the probe logs the time it takes.
- **Stick 3 (`9ea2d26517`, 28 Nov) froze hard during boot and left no syslog.** Stick 2, with the direct segment-2 reads only, booted fine, so the new kernel paths are the cause. The kernel has no crash marker, so nothing kept the next boot from repeating it. Most likely culprit, in the order the probe ran:
  1. **"Direct, DMU segment 0x12 / 0xC0 + DC_PINSTRAPS".** These were never display registers. Those dwords (`0x2892`, `0x2940`) lie in GFX register space (`GC_BASE` segment 0 is `0x2000`). Before R5's GPU start, GFX may be power-gated (GFXOFF), and touching GC registers then can hang the machine; Linux sends `DisableGfxOff` before it touches GC (`smu_hw_init`). This mistake is mine: a segment base only means something with the registers of that segment.
  2. **`PCIE_INDEX2` with `0x17500`.** That is an MMIO offset used as an SMN address, and need not be a valid SMN target.
  3. **`MM_INDEX` into VRAM for the discovery table.** Lowest risk: Linux reads the table this way at init on Renoir (`amdgpu_discovery_read_binary_from_mem`, `amdgpu_device_mm_access`). `RCC_CONFIG_MEMSIZE` gives the carve-out size on an APU, and Linux reads the table at its end; if it read 0, Linux would read the table from system memory instead (ACPI TMR).
- **Made safe by design (28 Nov):**
  - The kernel probe is back to the direct segment-2 reads only (stick 2's version, known safe), plus a timing line.
  - The other paths are in the accelerant (`dcn21_paths.cpp`): `discovery`, `mm_index` and `pcie_index2`, each behind `dcn_probe_path <name>`, off by default, at most one per boot (`boot-next dcnpath`).
  - Before the access the accelerant logs the path and arms the crash marker with its name (`fsync`), so a path that hangs is named by the next start and not run again with the same settings.
  - The segment-0/1 reads are gone. The DCCG registers in segment 1 are read only once segment 2 answers.
- **A mistake found in review (28 Nov).** The DCCG registers `DENTIST_DISPCLK_CNTL`, `OTGn_PIXEL_RATE_CNTL` and `PHYPLLA_PIXCLK_RESYNC_CNTL` have `BASE_IDX 1` (segment `0xC0`), not 2. Sticks 1 and 2 read them at the wrong address; nothing wrote them, because the gate kept step 2 off. They now use segment 1 (`DCN21_SEG1_BYTES`). This does not explain the all-ones reads: `DC_PINSTRAPS`, `DMCUB_CNTL` and the OTGs really are segment 2.
- **Stick 4 (`b77736dd0e`, 28 Nov, `generated/hdmi-logs/stick-boot-57.syslog`).** All four boots booted cleanly with no hang:
  - `discovery` (1.8 ms): `RCC_CONFIG_MEMSIZE = 0x00000200` (512 MiB), IP discovery v2 reports `DMU 2.1.0, 5 bases`: `0x00000012`, `0x000000c0`, `0x000034c0`, `0x00009000`, `0x02403c00` — identical to `renoir_ip_offset.h`.
  - `mm_index` (139 ms) and `pcie_index2` (139 ms): both returned `DC_PINSTRAPS 0xffffffff`, the same as direct BAR5.
  - **Boot slowdown observed:** every non-answering DCN read hits a ~139 ms hardware bus timeout. `dcn early` read 7 registers unconditionally (973 ms before GPU start + 973 ms after = 1.95 s), and the accelerant ran `log_pipes()` (60 reads) before `check_access()` (9 reads), taking **9.60 s** — **11.55 s** added to every boot.
- **Boot slowdown fix (Round 1, 28 Nov):**
  - `dcn21_early.cpp`: reads `DC_PINSTRAPS` first and stops immediately on `0xffffffff` (1 read instead of 7 per stage: expected ~139 ms × 2 = ~278 ms on the 5625U, saving ~1.67 s).
  - `dcn_display.cpp` & `dcn21_hotplug.cpp`: `check_access()` now runs **before** `log_pipes()`, and returns immediately on `DC_PINSTRAPS == 0xffffffff` without reading the four OTGs. `log_pipes()` also stops on `0xffffffff` and only runs once `check_access()` passes (1 DCN read instead of 69: expected ~145–160 ms on the 5625U, saving ~9.44 s). Combined expected saving on the 5625U: **~11.1 s per boot** (from ~11.55 s down to ~0.42 s).
- **Linux v6.12 bring-up trace before the first DCN read (Round 1, 28 Nov):**
  Checked against Linux `v6.12` (`amdgpu/soc15.c`, `amdgpu/nbio_v7_0.c`, `amdgpu/amdgpu_cgs.c`, `pm/swsmu/amdgpu_smu.c`, `pm/swsmu/smu12/smu_v12_0.c`, `pm/swsmu/smu12/renoir_ppt.c`, `display/amdgpu_dm/amdgpu_dm.c`, `display/dc/core/dc.c`, `display/dc/resource/dcn21/dcn21_resource.c`, `display/dc/clk_mgr/dcn21/rn_clk_mgr.c`, `rn_clk_mgr_vbios_smu.c`, `display/dmub/src/dmub_dcn21.c`):
  1. **Register path:** `amdgpu_cgs_read_register()` calls `RREG32()` → `amdgpu_device_rreg()`, which performs a direct 32-bit BAR5 read whenever `reg * 4 < rmmio_size` (512 KiB). All segment-1 (`0x0490`) and segment-2 (`0x14004..0x19d80`) offsets are inside BAR5, and the 5625U's IP discovery table confirms `DMU` bases `0x00c0` and `0x34c0`. A wrong offset or access method is ruled out.
  2. **DMCUB:** `dm_dmub_hw_init()` runs **after** `dc_create()` (`amdgpu_dm.c:1950, 1995`). Both `read_pipe_fuses()` (`mmCC_DC_PIPE_DIS`, `dcn21_resource.c:1348, 1392`) and `read_dce_straps()` (`mmDC_PINSTRAPS`, `dcn21_resource.c:1084`) execute before DMCUB is initialized by the driver.
  3. **NBIO (`nbio_v7_0.c`):** `nbio_v7_0_init_registers()` is empty; `soc15_common_hw_init()` only remaps HDP flush and enables the doorbell aperture (which R5's GFX9 start already does).
  4. **SMU (`smu_v12_0.c`, `renoir_ppt.c`, `rn_clk_mgr_vbios_smu.c`):** Renoir has **two** MP1 mailboxes at `MP1_BASE` seg 0 (`0x16000`): the driver mailbox (`C2PMSG_66/82/90`, bytes `0x58a08/48/68`, which R5 uses for mode-2 reset) and the VBIOS/display mailbox (`C2PMSG_67/83/91`, bytes `0x58a0c/4c/6c`, which `rn_clk_mgr_vbios_smu.c` uses for `SetDisplayCount`, `SetDispclkFreq`, `SetDppclkFreq`, `SetHardMinDcfclkByFreq`, `EnableTmdp48MHzRefclkPwrDown`). Before `dc_create()`, `smu_hw_init()` checks SMU firmware status/version, powers up VCN/JPEG, sets `SetGfxCGPG`, sets the driver DRAM table, and reads `DPMCLOCKS`. Unlike R5 (which only sends `GfxDeviceDriverReset`), Linux also controls GFXOFF (`PPSMC_MSG_DisableGfxOff`, polling `SMUIO_GFX_MISC_CNTL` `PWR_GFXOFF_STATUS == 2`) and display power state (`VBIOSSMC_MSG_SetDisplayCount`, `1` for mission mode / `0` for low power).
  5. **Conclusion & next read-only diagnostics (`boot-next dcndiag`, Round 1):** Because the internal eDP panel is lit and updating while every segment-2 DCN read hits a 139 ms bus timeout on all paths, the most likely causes are either (a) the SMU/display clock or power state (`SMUIO` GFXOFF / `CLK1` display clocks / `DCFCLK` deep sleep / `SetDisplayCount` low-power state) gating host MMIO access to DCN segment 2, or (b) a segment-specific decode/access difference between DMU segment 1 and segment 2. Before sending any SMU wake message, three strictly read-only paths (zero writes, off by default, one per boot behind `dcn_probe_path` and the crash marker) read the exact status registers Linux reads outside DCN segment 2:
     - `smu_status`: driver mailbox `C2PMSG_66/82/90`, VBIOS/display mailbox `C2PMSG_67/83/91`, `SMUIO_GFX_MISC_CNTL` (`0x5a320`, `PWR_GFXOFF_STATUS`), and `PWR_MISC_CNTL_STATUS` (`0x5ae0c`).
     - `clk_status`: `CLK_BASE` seg 1 (`0x16e00`, `clk_10_0_2_offset.h`): `CLK1_CLK_PLL_REQ`, `CLK1_CLK0..3_CURRENT_CNT` (DISPCLK, DPPCLK, DPREFCLK, DCFCLK), `BYPASS_CNTL`, `CLK1_CLK3_DS_CNTL`, `CLK1_CLK3_ALLOW_DS` (stops on first `0xffffffff`).
     - `dccg_seg1`: one real DMU segment-1 register, `mmDENTIST_DISPCLK_CNTL` (`(0x00c0 + 0x0064) * 4 = 0x490`).
- **Round 1 result (`bdcdabb138`, 28 Nov, `generated/hdmi-logs/round-1-boots-0-3.syslog`).** All four boots booted cleanly with no hang:
  - **Slowdown fixed:** `dcn early: before gpu start` = 139,266 µs, `after gpu start` = 139,265 µs (was ~973 ms each); `dcn: probe` = 144,865 µs (was ~9.60 s) — ~11.1 s saved per boot.
  - **`smu_status` (1.15 ms):** driver mailbox `msg66 = 0x1e` (`PPSMC_MSG_GfxDeviceDriverReset`, `smu_v12_0_ppsmc.h:63`), `param82 = 0x2` (`SMU_RESET_MODE_2`), `resp90 = 0x1` (`OK`); VBIOS/display mailbox `msg67 = 0x7` (`VBIOSSMC_MSG_SetDppclkFreq`, `rn_clk_mgr_vbios_smu.c:58`), `param83 = 0x2d0` (`720` MHz), `resp91 = 0x1` (`OK`); `SMUIO_GFX_MISC_CNTL = 0x5` (`PWR_GFXOFF_STATUS = 2` = `ON`, not in GFXOFF), `PWR_MISC_CNTL_STATUS = 0x0`.
  - **`clk_status` (0.89 ms):** `PLL_REQ = 0x4b` (3600 MHz VCO), `DISPCLK = 720 MHz` (`cnt 0x1c20 bypass 0x0`), `DPPCLK = 720 MHz`, `DPREFCLK = 598 MHz`, `DCFCLK = 399 MHz` (`cnt 0xf97 bypass 0x3` 400 FCH, `ds_cntl 0x4`, `allow_ds 0x1`).
  - **`dccg_seg1` (139.38 ms):** `DENTIST_DISPCLK_CNTL` (DMU seg 1 byte `0x490`) = `0xffffffff`.
- **Round 2 analysis & diagnostic plan (`boot-next dcndiag2`, 28 Nov):**
  - Round 1 rules out GFXOFF being currently active (`gfxoff = 2`), display clocks being off (`DISPCLK/DPPCLK = 720 MHz`, `DCFCLK = 399 MHz`), and a segment-2-only decode issue (both DMU seg 1 `0x490` and seg 2 `0x17500` time out in ~139.3 ms, while NBIO, GC, MP0, MP1, SMUIO, and CLK1 all answer in microseconds on the same BAR5).
  - Checked Linux `v6.12` (`amdgpu_device.c:4154-4356`, `gmc_v9_0.c:2314-2383`, `mmhub_v1_0.c:301-339`, `psp_v12_0.c`, `amdgpu_dm.c:958-962, 5260-5275`): `dm_set_clockgating_state()` is a no-op; `gmc_v9_0_hw_init()` already accesses `DCE` (`mmVGA_HDP_CONTROL`, DMU seg 1 `0x00c0 + 0x000a`) before PSP, SMU, or DM `hw_init`.
  - Three targeted Round 2 paths (`dcn21_paths.cpp`, `boot-next dcndiag2`, one per boot behind the crash marker):
    1. `bus_probe` (read-only): reads `NBIF0` (`mmRCC_DEV0_EPF0_STRAP0` `0x0d2f`, `mmBIF_FB_EN` `0x0e1f`; `nbio_7_0_offset.h`) and `MMHUB` (`mmMC_VM_FB_LOCATION_BASE/TOP` `0x1a82c/0x1a82d`; `mmhub_1_0_offset.h`) to check whether `MMHUB` (the fabric behind which DMU sits) answers on BAR5.
    2. `vbios_smu_wake`: sends `VBIOSSMC_MSG_GetSmuVersion` (`0x2`) and `VBIOSSMC_MSG_SetDisplayCount` (`0xc`, param `1` = `DCN_PWR_STATE_MISSION_MODE`, `rn_clk_mgr_vbios_smu.c:134, 233-246`) on the already-proven VBIOS/display mailbox (`C2PMSG_67/83/91`), then re-reads `DC_PINSTRAPS`.
    3. `smu_disable_gfxoff`: sends `PPSMC_MSG_GetSmuVersion` (`0x2`) and `PPSMC_MSG_DisableGfxOff` (`0x8`, `smu_v12_0.c:158-180`) on the already-proven driver mailbox (`C2PMSG_66/82/90`), polls `SMUIO_GFX_MISC_CNTL` for `PWR_GFXOFF_STATUS == 2`, then re-reads `DC_PINSTRAPS`.
- **Round 2 result (`43ecd0a501`, 28 Nov, `generated/hdmi-logs/round-2-boots-0-3.syslog`).** All four boots booted cleanly with no hang:
  - `bus_probe` (559 µs): `NBIF0 EPF0_STRAP0 0x00000000 BIF_FB_EN 0x00000003`, `MMHUB FB_LOCATION_BASE 0x0000f400 TOP 0x0000f41f`. **MMHUB answers on BAR5.**
  - `vbios_smu_wake`: `GetSmuVersion resp 0x1 ver 0x00404800` (SMU 64.72.0 — Barcelo/Green Sardine `0x40xxxx`, vs Renoir `0x37xxxx`), `SetDisplayCount(1) resp 0x1 out 0x1`, `DC_PINSTRAPS` still `0xffffffff` (~139 ms).
  - `smu_disable_gfxoff`: `DisableGfxOff resp 0x1`, `SMUIO_GFX_MISC_CNTL 0x00000005` (`(0x5 & 0x6) >> 1 = 2` = Not in GFXOFF, verified against `smuio_12_0_0_sh_mask.h` and `smu_v12_0.c:140-156`), `DC_PINSTRAPS` still `0xffffffff` (~139 ms).
- **Round 3 ranked remaining explanations (28 Nov):**
  With BAR5 mapping, DMU bases (`0xc0`, `0x34c0`), direct/indirect paths, `MMHUB`, `NBIF0`, `CLK1` (DISPCLK/DPPCLK 720 MHz, DCFCLK 399 MHz), `GFXOFF`, and `SetDisplayCount(1)` all ruled out, the remaining hypotheses ranked by likelihood are:
  1. **PSP display firmware (`green_sardine_dmcub.bin` / `GFX_FW_TYPE_DMUB`) or PSP-managed display register gate:** in Linux `v6.12`, `dm_sw_init()` registers `amdgpu/green_sardine_dmcub.bin` (`AMDGPU_UCODE_ID_DMCUB`, `amdgpu_dm.c:122, 2412-2421`) and `psp_hw_init()` (`amdgpu_psp.c:2531-2532, 2961-2982`) loads `GFX_FW_TYPE_DMUB` via PSP **before** `dm_hw_init()` → `dc_create()` → `read_pipe_fuses()` / `read_dce_straps()`. R5's `radeon_psp_load_engines()` does not load `green_sardine_dmcub.bin`.
  2. **Barcelo (`1002:15e7`, rev `c2`, SMU `0x00404800`) IP discovery variant differences:** Stick 4 only printed `DMU_HWID` (`271`), not `DCI`/`DCO`/`DIO`/`DCEAZ`/`ATHUB`/`HDP`/`NBIO` or DMU segment 3 (`0x9000`, `mmDCHVM_CTRL0` at `0x916b`, `dcn_2_1_0_offset.h`).
  3. **NBIO / SMN / HDP host-access or clock-gating state before `dm_hw_init()`:** Linux runs `nbio_v7_0_remap_hdp_registers()` (`nbio_v7_0.c:36-42`), `smu_v12_0_check_fw_status()` (`MP1_Public | smnMP1_FIRMWARE_FLAGS = 0x03b10024` via `PCIE_INDEX2`, `smu_v12_0.c:63`, `smu_v12_0.h`), and manages `smnNBIF_MGCG_CTRL_LCLK` (`0x1013a05c`, `nbio_v7_0.c:34`).
  4. **OEM/firmware register firewall on HP `103c:8a31`:** testable directly with a one-boot Linux live USB comparison reading `/sys/kernel/debug/dri/0/amdgpu_regs` (`amdgpu_debugfs.c:192-245`, byte offsets `0x58a68`, `0x0490`, `0x17500`, `0x14004`, `0x19d80`) plus `dmesg` and `amdgpu_firmware_info` (see `generated/hdmi-handover/round-3.md`).
- **Round 3 read-only R5 stick (`boot-next dcndiag3`, 3 boots, behind the crash marker):**
  1. `discovery_all`: dumps every IP entry (HWID, version, bases) in the 5625U IP discovery table.
  2. `smn_probe`: reads `MP1_FIRMWARE_FLAGS` (`0x03b10024`) and `NBIF_MGCG_CTRL_LCLK` (`0x1013a05c`) via `PCIE_INDEX2` SMN, plus direct BAR5 `NBIF0` `RCC_DOORBELL_APER_EN` and `REMAP_HDP_MEM_FLUSH_CNTL`.
  3. `dmu_seg3`: reads `mmDCHVM_CTRL0` (DMU seg 3 byte `0x245ac`).
- **Round 3 Option B result — Arch Linux 2026.11.01 live USB on the 5625U (28 Nov, `generated/hdmi-handover/round-3.md`):**
  - On the same 5625U (`1002:15e7`, HP `103c:8a31`), Linux `amdgpu` initialized the GPU and read `DC_PINSTRAPS` (BAR5 byte `0x17500`) = **`0x00008000`** in **39.5 µs** (no timeout). `MP1 C2PMSG_90` (byte `0x58a68`) = `0x00000001`.
  - `dmesg` showed:
    - `Loading DMUB firmware via PSP: version=0x0101002B`
    - `DMUB hardware initialized: version=0x0101002B`
  - DRM exposed connectors `DP-1`, `DP-2` (the two USB-C ports), and `HDMI-A-1`.
  - This rules out an HP firmware register firewall: the DMU answers at the exact same BAR5 address (`0x17500`) once Linux's initialization runs.
- **Round 4 Linux `v6.12` probe-to-`read_dce_straps()` trace & comparison with R5 (28 Nov):**
  1. **IP registration order** (`amdgpu_discovery.c:2888-2958` for `CHIP_RENOIR` / `1002:15e7`): `common` (`soc15_common`/`nbio_v7_0`) → `gmc` (`gmc_v9_0`) → `ih` (`vega10_ih`) → `psp` (`psp_v12_0`) → `smu` (`smu_v12_0`/`renoir_ppt`) → `display` (`amdgpu_dm`) → `gc` (`gfx_v9_0`) → `sdma` (`sdma_v4_0`) → `mm` (`vcn_v2_0`, `jpeg_v2_0`).
  2. **`amdgpu_device_init()`** (`amdgpu_device.c:4265-4351`): `soc15_need_reset_on_init()` (`soc15.c:824-830`) returns `true` for `CHIP_RENOIR`, running SMU mode-2 reset before `amdgpu_device_ip_init()` (R5 already runs mode-2 reset; stick 2 also saw `0xffffffff` before GPU start).
  3. **`amdgpu_device_ip_init()`** (`amdgpu_device.c:2787-2850`):
     - Runs `sw_init()` on every IP (with early `hw_init()` for `COMMON` and `GMC`).
     - **`dm_sw_init()`** (`amdgpu_dm.c:2512`) → **`dm_dmub_sw_init()`** (`amdgpu_dm.c:2338-2455`): loads `amdgpu/green_sardine_dmcub.bin` (`amdgpu_dm.c:122`), reads `struct dmcub_firmware_header_v1_0` (`ucode_version = 0x0101002B`, `ucode_array_offset_bytes = 256`, `inst_const_bytes = 121352`), registers `adev->firmware.ucode[AMDGPU_UCODE_ID_DMCUB]` (`amdgpu_dm.c:2412-2421`, logging `"Loading DMUB firmware via PSP: version=0x0101002B"`), and allocates DMUB VRAM regions.
     - **Phase 1** (`amdgpu_device_ip_hw_init_phase1`, `amdgpu_device.c:2627-2650`): `vega10_ih` `hw_init()`.
     - **Firmware load** (`amdgpu_device_fw_loading`, `amdgpu_device.c:2673-2715`) → **`psp_hw_init()`** (`amdgpu_psp.c:2961-2982`): copies registered ucodes into VRAM (`amdgpu_ucode_init_bo()`) and runs `psp_load_fw()` (`amdgpu_psp.c:2870-2947`): `psp_ring_init()` → `psp_hw_start()` (`SETUP_TMR`, 4 MiB; TOC only if present) → **`psp_load_non_psp_fw()`** (`amdgpu_psp.c:2805-2868`), which submits `GFX_CMD_ID_LOAD_IP_FW` (cmd `6`) for every registered ucode, **including `AMDGPU_UCODE_ID_DMCUB` → `GFX_FW_TYPE_DMUB = 51` (`amdgpu_psp.c:2531-2532`, `psp_gfx_if.h`)**, followed by `psp_asd_initialize()` and `psp_rl_load()`.
     - **Phase 2** (`amdgpu_device_ip_hw_init_phase2`, `amdgpu_device.c:2652-2671`): `smu_hw_init()`, then **`dm_hw_init()`** (`amdgpu_dm.c:2811`) → **`amdgpu_dm_init()`** (`amdgpu_dm.c:1817`) → **`dc_create()`** (`amdgpu_dm.c:1950`) → `dc_construct()` (`dc.c:1065`) → `dcn21_resource_construct()` (`dcn21_resource.c:1392`) → `read_pipe_fuses()` (`mmCC_DC_PIPE_DIS`) and **`read_dce_straps()`** (`dcn21_resource.c:1084`, reads `mmDC_PINSTRAPS` = `0x00008000`). Only **after** `dc_create()` does `amdgpu_dm_init()` call `dm_dmub_hw_init()` (`amdgpu_dm.c:1995`, defined at `1149-1310`) → `dmub_srv_hw_init()` (`1283`, `"DMUB hardware initialized"` at `1307`).
  4. **First step after which DMU answers & gap vs R5:** The only display-specific hardware step Linux runs before `dc_create()` / `read_dce_straps()` is **`psp_hw_init()` loading `GFX_FW_TYPE_DMUB` (type `51`, `green_sardine_dmcub.bin`) via the PSP GPCOM ring**. R5's `radeon_psp_load_engines()` (`distro/graphics/src/add-ons/accelerants/radeon_hd/common/gfx9_start.cpp:866-1160`) already initializes the PSP v12 GPCOM ring, runs `SETUP_TMR` (4 MiB), loads CE (`3`), PFP (`2`), ME (`1`), MEC body (`4`), MEC JT (`5`), RLC lists (`22`, `20`, `21`), and RLC_G (`8`), lands scratch `0xDEADBEEF` (`gfx9_start.cpp:4067-4102`), and leaves the PSP GPCOM ring live (`sPspRingLive = true`) — it does **not** load `GFX_FW_TYPE_DMUB` (`51`).
  5. **Proposed opt-in PSP DMUB load (awaiting owner OK — not implemented yet):** Per `AGENTS.md` ("GFX9 ring on GC 9.3"), `radeon_psp_load_engines()` and the GFX9 ring sequence stay untouched. Once the owner approves, a separate opt-in step gated on `dcn_psp_dmub true` (off by default) will run *after* the unchanged GFX9 sequence lands `0xDEADBEEF` (`gfx9_start.cpp:4082-4101`), staging `green_sardine_dmcub.bin` (payload at offset `256`, `inst_const_bytes = 121352`), submitting one `GFX_CMD_ID_LOAD_IP_FW` (cmd `6`, type `51`) on the live PSP GPCOM ring, logging PSP status/fence, and re-reading `DC_PINSTRAPS`.
  6. **Firmware check (`green_sardine_dmcub.bin`, from `linux-firmware`):**
     - Size: `121,608` bytes (`common_firmware_header` + `dmcub_firmware_header_v1_0`: `hdr_ver 1.0`, `ip_ver 3.0`, **`ucode_version 0x0101002B`**, `ucode_array_offset_bytes = 256`, `inst_const_bytes = 121352`, `bss_data_bytes = 0`).
     - SHA-256: `1c9d74c58dd14dacd6d4a330dcf9820b2263d6a7d39fa54c826636a797b4b6a8`.
     - Licence: `LICENSE.amdgpu` (same unmodified AMD microcode redistribution licence already in `distro/firmware/amdgpu/LICENSE.amdgpu`, `THIRD_PARTY_NOTICES.md`, and `docs/LICENSING.md`). Not added to `distro/firmware/amdgpu/` yet pending owner approval.
- **Round 5 opt-in PSP DMUB load (`dcn_psp_dmub true`, `boot-next dcndmub`, 28 Nov):**
  - After owner approval, added unmodified `green_sardine_dmcub.bin` (`0x0101002B`, 121,608 bytes, SHA-256 `1c9d74c58dd14dacd6d4a330dcf9820b2263d6a7d39fa54c826636a797b4b6a8`, `LICENSE.amdgpu`) to `distro/firmware/amdgpu/`, `scripts/apply-amdgpu-fw.py`, `r5_gfx9_firmware.h`, `THIRD_PARTY_NOTICES.md`, and `docs/LICENSING.md`.
  - **No kernel crash loop:** the DMUB load is never run from `radeon_hd_init()`. Instead, an additive kernel ioctl `RADEON_R5_LOAD_DMUB` (`radeon_hd.h`, `device.cpp`, `gfx9_k12.cpp` `r5_gfx9_kernel_load_dmub()`, `gfx9_start.cpp` `r5_gfx9_psp_load_dmub()`) runs at most once per boot, only when the unchanged GFX9 start has landed `0xDEADBEEF` (`sK0Ok`) and the PSP GPCOM ring and TMR are live (`sPspRingLive && sPspTmrSet`), verifying the blob's SHA-256 and `dmcub_firmware_header_v1_0` before staging `inst_const_bytes` (`121,352` bytes at offset `256`) into VRAM and submitting `GFX_CMD_ID_LOAD_IP_FW` (`GFX_FW_TYPE_DMUB = 51`, `amdgpu_psp.c:2531-2532, 2663-2697`).
  - The accelerant (`dcn_display.cpp`) calls `RADEON_R5_LOAD_DMUB` only when `dcn_psp_dmub true` is set, **after** arming its fsynced crash marker (`path-psp-dmub`), then clears the marker and immediately runs `check_access()` (`DC_PINSTRAPS`). Only if `DC_PINSTRAPS` answers do read-only steps 1 and 2a run (`log_pipes()`, HDMI HPD/DDC/EDID probe, and DP-1/DP-2 `"not implemented yet"` logging). `dmub_srv_hw_init()` is deliberately deferred until `DC_PINSTRAPS` is confirmed to answer, matching Linux's order where `dc_create()` → `read_dce_straps()` precedes `dm_dmub_hw_init()` (`amdgpu_dm.c:1950, 1995`).
  - Added `boot-next dcndmub` (2 boots: boot 1 `dcn_psp_dmub false` verifying unchanged GFX9 `0xDEADBEEF`; boot 2 `dcn_psp_dmub true`; then settings file removed).
- **Round 5 result (`b1d2991cf4`, 28 Nov, `generated/hdmi-logs/round-5-boots-0-2.syslog`):**
  - GFX9 start unchanged and fine (`0xdeadbeef`, PSP fences `0x1..0xa`).
  - Post-GFX9 `RADEON_R5_LOAD_DMUB` at 8.37 s (`gpu 0xf401096000`, `bytes 121352`, `type 51`) got no fence and `status 0x0`, then timed out (`sent -2147483639`, `B_TIMED_OUT`). `DC_PINSTRAPS` stayed `0xffffffff`. No hang; crash marker worked.
- **Round 6 analysis & implementation (28 Nov):**
  - **Why PSP timed out at 8.37 s:** Comparing `r5_gfx9_psp_load_dmub()` field by field with Linux `v6.12` (`amdgpu_psp.c:661-744, 2805-2868, 3191-3241`, `nbio_v7_0.c`): (1) Linux loads `AMDGPU_UCODE_ID_DMCUB` in the **same first pass** (`psp_load_non_psp_fw`) right after `RLC_G`, before RLC/CP/MEC start, `L2_CNTL` enable, and K2 GART (`VM_CONTEXT0_CNTL = 0x3ffffffc`); (2) Linux flushes HDP (`mmHDP_MEM_COHERENCY_FLUSH_CNTL`, NBIF0 seg 2 `0x0d20 + 0x00f7`) before updating `C2PMSG_67` (`wptr`) and waits up to 2 s; (3) Round 5 did not log `C2PMSG_64/66/67/35/81` on timeout.
  - **Three PSP DMUB variants** (one per boot):
    - **Variant (b) — default ON on this branch (`dcn_psp_dmub_first`, default `true`):** one clearly marked removable block (`R5-DMUB-FIRST-PASS`) at the end of `radeon_psp_load_engines()` loads `green_sardine_dmcub.bin` (`GFX_FW_TYPE_DMUB = 51`) right after `RLC_G` in the first pass, after SHA-256 verification in `gfx9_k12.cpp`. Setting `dcn_psp_dmub_first false` skips it and runs the exact original GFX9 sequence. (Pending PSP contract change recorded in `docs/GRAPHICS.md` and `CHANGELOG.md`.)
    - **Variant (a) (`dcn_psp_dmub_first false` + `dcn_psp_dmub true`):** post-GFX9 crash-marked ioctl with HDP coherency flush, 2 s timeout, and full pre/post MP0 diagnostics (`C2PMSG_64/66/67/35/81`).
    - **Variant (c) (`dcn_psp_dmub_first false` + `dcn_psp_dmub true` + `dcn_psp_dmub_strip true`):** tests stripping the 256-byte PSP header + 256-byte footer (`inst_const_bytes - 512`).
  - **DMUB hw_init (`dcn21_dmub_hw_init()`):** runs automatically once `check_access()` passes (`DC_PINSTRAPS` answers), always logging read-only `DMCUB_CNTL`/`MEM_CNTL`/`SCRATCH0`/`INBOX1`, and optionally running soft-reset release + `DMCUB_ENABLE` behind `dcn_dmub_hw_init true` (crash marker `dmub-hw-init`).
  - **Real HDMI signalling (`dcn21_head.cpp`):** added opt-in `dcn_hdmi_signal true` (HDMI DIG/VBIOS mode, `HDMI_CONTROL`/`VBI_PACKET_CONTROL`/`GC`), `dcn_hdmi_avi` (CEA-861 AVI InfoFrame v2 in `AFMT_GENERIC_HDR`/`0..3`, RGB full or limited via `dcn_hdmi_limited_range`), and `dcn_hdmi_scrambling` (HDMI 2.0 scrambling for >340 MHz modes, raising EDID cap to 600 MHz). Default `dcn_hdmi_modeset true` alone still starts with DVI + DPG colour squares.
  - **Step 3 real buffer (`dcn_hdmi_plane true`):** allocates a linear `XRGB8888` buffer in visible VRAM (`radeon_vram_alloc`), paints an R5 test frame, raises DISPCLK/DPPCLK/DCFCLK and DisplayCount(2) via the VBIOS SMU mailbox (`C2PMSG_67/83/91`), programs HUBP (`0x05e5..0x060b`, stride `0xdc`), DPP bypass (`0x0cec`/`0x0d1a`, stride `0x16b`), and MPC (`0x1271..0x1274`, stride `0x1b`; `MPC_OUT_MUX`, stride `4`), and disables OPP DPG.
  - **`boot-next dcndmub6`:** Boot 0 runs defaults (Variant b); `boot-next dcndmub6` steps through Variant (a) → Variant (c) → Step 2 DVI DPG → Step 2+3 real HDMI AVI + VRAM plane, then removes the settings file.
- **Step 4 comparison with air/OS (`github.com/airos-works/haiku`, checked 28 Nov):**
  - Inspected commit `3bb2bbbffd` (`src/servers/app/DisplayLayout.{h,cpp}`) and `src/preferences/screen/{DisplayArrangementView,DisplayLayoutState}.{h,cpp}` on `master`.
  - **Licence check:** all inspected files carry `Copyright 2026, Haiku, Inc. All rights reserved. / Distributed under the terms of the MIT License` (MIT, compatible with R5; if/when code is taken, keep the original header, mark R5 changes with SPDX snippets, and record `airos-works/haiku` in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`).
  - **Comparison:** air/OS keeps one `Screen` and stores all monitors in `DisplayLayout` (backed by `B_DISPLAY_OUTPUT_*` accelerant hooks), whereas PR #4712 uses Haiku's native multi-`Screen` `VirtualScreen` model (`BScreen::SetToNext()`). Once Step 3 lands a real HDMI scanout, the pieces worth adopting from air/OS into R5's `VirtualScreen` / Display settings page (preserving R5's `BScreenArrangement` / `r5_screen_draw()` contract) are: (1) overlap separation and origin normalization (`DisplayLayout::_Separate()` / `_Normalize()`), (2) per-monitor persistence keyed by EDID (`DisplayLayout::MakeKey()`), (3) clamping the cursor to the union of monitor rectangles (`DisplayLayout::Region()` in `InputServer`, solving the dead-corner limit noted above), (4) moving/rescuing windows on layout change, and (5) drag-to-arrange tiles in the Display page. Not ported in Round 2 while DMU register bring-up is in progress.
- **Isolation.** Until the registers answer, the gate keeps every DCN write away. Step 4 writes no DCN register (its second screen is memory), so the same cause cannot reach it.

## Round 7: where the DMU closes (29 Nov 2026)

### The Linux proof

Arch Linux 7.2.11 with `modprobe.blacklist=amdgpu` read BAR5 through sysfs before amdgpu loaded (`generated/hdmi-logs/round-7-linux/before.txt`): `DC_PINSTRAPS 0x00008000`, `OTG0_CONTROL 0x80011301`, `DMCUB_CNTL 0x00020000`, `DENTIST_DISPCLK_CNTL 0x141f1414`. The firmware hands over a DMU that answers. The mmiotrace of amdgpu's init (`generated/linux-live/out/trace.txt`, 146 818 BAR5 accesses) shows no step that opens it: amdgpu's first DMU accesses are reads that answer at once, `D1VGA_CONTROL` and `HUBP0_DCSURF_PRI_VIEWPORT_DIMENSION` at 64.54 s (`gmc_v9_0_get_vbios_fb_size()`), then `CC_DC_PIPE_DIS` and `DC_PINSTRAPS` at 70.89 s after 16 PSP commands.

### The cause in the source

R5's first access to the DMU range was not a DCN read. In `radeon_hd_init()` (`distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd.cpp`) every chip from Tahiti on reads `CONFIG_MEMSIZE_TAHITI`, defined in `radeon_hd.h` as `0x03de`. `read32()` takes a byte offset, so this is a 32-bit read at byte `0x3de`:

- it is misaligned; the CPU splits it into two bus reads, at `0x3dc` and `0x3e0`;
- `0x3dc` is a hole in DMU segment 1 (no register in Linux v6.12 `dcn_2_1_0_offset.h`), and `0x3e0` is `D3VGA_CONTROL` (`mmD3VGA_CONTROL 0x0038`, `BASE_IDX 1`, DMU base `0xc0`);
- it took 278 ms on every 5625U boot (`radeon_hd_init: called` at 6.236 s, the `CONFIG_MEMSIZE 4294967295 MB ignored` line at 6.514 s), two of the 139 ms completion timeouts seen on every later DMU read;
- the value was always `0xffffffff` and ignored; the W46 note that it read `0x3fffff` was `0xffffffff >> 10`.

Linux never touches `0x3dc` or `0x3e0` before DC; it reads `RCC_CONFIG_MEMSIZE` in NBIO (`nbio_v7_0_get_memsize()`, byte `0x378c`, `0x200` in the trace).

**Most likely cause:** this misaligned read into a hole of the DMU window leaves the DMU register interface not answering, and every later DMU read times out. It is the first DMU-range access R5 makes, it is the only one Linux does not make, and its timing matches. Not yet proven on hardware: boot 1 of the round 7 stick (below) proves or rules it out.

**Fix (radeon_hd only, no shared code):** on DCN parts (`!radeon_hd_uses_dce()`) the read is skipped; DCE parts keep it. Nothing else changes, because the value was ignored. Round 7 boot 1 proved it on the 5625U (`after mmio map` read `0x00008000`, `after memsize and fb map` read `0xffffffff`); `memsize_read` stays off by default and no boot-next plan sets it any more (the lines stay as in round 7, so this branch merges cleanly with `radeon-no-legacy-regs`, which carries the same fix). A real `RCC_CONFIG_MEMSIZE` read is not added: it would set `graphics_memory_size` to 512 MiB and change the VRAM hole setup of the GFX9 path.

### The bisect probe (read only)

If the fix does not open the DMU, one boot names the step that closes it. `distro/kernel/headers/private/kernel/r5_dcn_bisect.h` reads `MP1_C2PMSG_90` (control, always answers) and `DC_PINSTRAPS`, and stops reading `DC_PINSTRAPS` after its first all-ones value (one timeout per module, not per point). It only probes the DCN 2.1 rows of the radeon_hd table (`0x15e7`, `0x1636`, `0x1638`, `0x164c`). Lines start with `R5 dcn bisect:`.

| Point | Where | Gate |
|---|---|---|
| `loader start`, `after text console`, `before main` | `efi/start.cpp efi_main()` | always (DCN 2.1 only) |
| `before gop setmode`, `after gop setmode` | `efi/video.cpp platform_switch_to_logo()` | always |
| `before kernel` | `efi/start.cpp platform_start_kernel()`, before `debug_cleanup()`; all loader samples are printed here | always |
| `kernel before acpi` | `cpu.cpp cpu_init_post_vm()` | `dcn_bisect true` |
| `pci before scan`, `pci after scan`, `pci after bars` | `pci.cpp PCI::InitBus()` | `dcn_bisect true` |
| `kernel before cpu modules`, `kernel after cpu modules` | `cpu.cpp cpu_init_post_modules()` | `dcn_bisect true` |
| `poll` every 100 ms until the first all-ones or 30 s | kernel daemon from `cpu_init_post_modules()` | `dcn_bisect true` |
| `radeon init_hardware`, `radeon init before/after pci command`, `after mmio map`, `after memsize and fb map`, `after atombios`, `after thermal`, `after doorbell and holes` | `driver.cpp`, `radeon_hd.cpp` | `dcn_bisect true` |

The loader and the early kernel find the GPU through PCI configuration mechanism 1 (ports `0xcf8`/`0xcfc`, segment 0), because the PCI bus manager is not up yet. The loader reads only while the GPU's memory decode is on. The poll's first all-ones time, set against the syslog, names the driver that was starting. The loader points have no setting because they run before the settings are loaded; they cost one 139 ms read per boot when the DMU is closed, nothing when it answers. The whole probe is marked `R5-DCN-BISECT` and is removed once the cause is confirmed.

### DMUB start, Linux and R5

The trace gives amdgpu's `dmub_srv_hw_init()` for firmware the PSP loaded (Linux v6.12 `dmub_srv.c`, `dmub_dcn20.c`), all `BASE_IDX 2`; full list in `generated/hdmi-logs/round-7-linux/amdgpu-dmub-start.txt`.

| Step | Linux (trace values) | R5 before round 7 | R5 round 7 (`dcn21_dmub_hw_init()`, `dcn_dmub_hw_init true`) |
|---|---|---|---|
| `dmub_dcn20_reset()` | `DMCUB_CNTL` SOFT_RESET 1, ENABLE 0; `MMHUBBUB_SOFT_RESET 0x100`; inbox/outbox pointers and `SCRATCH0` 0 | pointers 0 only | same as Linux |
| CW2 data | all 0 (empty) | not set | same |
| CW3 VBIOS | offset `0x8_2febd900`, base `0x63000000`, top `0x8300d800` (55 296 bytes) | not set | VBIOS copied into VRAM, offset `fb_offset + vram offset`, same base and top rule |
| REGION4 mailbox | offset, top `0x80003fff` (16 KiB, firmware 1.1 has no cached inbox) | not set | same |
| CW5 / REGION5 trace buffer | base `0x65000000`, top `0x85000440`; REGION5 top `0x8000043f` | not set | same |
| CW6 firmware state | base `0x66000000`, top `0x86001200` | not set | same |
| OUTBOX0 | base `0xa0000010`, size `0x430` | not set | same |
| INBOX1 / OUTBOX1 | `0x80000000`/`0x2000`, `0x80002000`/`0x2000` | not set | same |
| boot options | `SCRATCH14 0` | not set | same |
| `dmub_dcn20_reset_release()` | `MMHUBBUB_SOFT_RESET 0`, `SCRATCH15 0`, `DMCUB_CNTL 0x20000 -> 0xb0000 -> 0x90000` | cleared bit 31 as "soft reset" | `DCN21_DMCUB_SOFT_RESET` is bit 17 (`dcn_2_1_0_sh_mask.h`); ENABLE + TRACEPORT_EN, then SOFT_RESET 0 |
| wait | `SCRATCH0` reads `0x3` at once | bit 0, 100 ms | bit 0, 100 ms |

Deliberate differences: R5 does not send the `GPINT` stop (the firmware is in reset when this runs, `in_reset` is 1 in the trace too), and the four buffers sit in one 4 KiB-aligned VRAM block instead of Linux's layout. The trace buffer and firmware state sizes are the trace's, not computed from the firmware header (`dmub_srv_calc_region_info()`).

### HDMI enable, Linux reference

amdgpu drives `HDMI-A-1` on OTG1 and DIG1 at 1080p60 (`OTG1_OTG_H_TOTAL 0x897`, `V_TOTAL 0x464`), after the eDP panel on OTG0/DIG0. The order of the DIG writes (`generated/hdmi-logs/round-7-linux/amdgpu-hdmi-writes.txt`): audio (`AFMT_CNTL 0x1`, ACR), OTG1 clock and timing, `ODM1_OPTC_DATA_SOURCE_SELECT 0xf100`, `OTG1_OTG_CONTROL 0x80000301`, `DIG1_DIG_FE_CNTL 0x1`, `DIG1_DIG_BE_CNTL 0x30000` (mode 3, HDMI), `DIG_FE_CNTL 0x11 -> 0x111`, `DIG1_HDMI_CONTROL 0x10019`, the info frames (AVI header `0xd0282`), `HDMI_GENERIC_PACKET_CONTROL0 0x3`, `DIG_BE_CNTL 0x30200 -> 0x10030000 -> 0x10030200`, `AFMT_CNTL 0x101`. R5's step 2 uses the same mode value (`DCN21_DIG_MODE_HDMI 3`) and front-end select (`1 << dig`, `0x200` for DIG1). The transmitter itself is a VBIOS table in both. A value-by-value check of steps 2 and 3 against this list needs registers that answer, so it waits for the stick.

## Round 8: step 2 blacked out the panel (29 Nov 2026)

Round 7 on the 5625U: the DMU answered from the loader to the desktop, the PSP accepted DMUB in the first pass (`fence 0xb status 0`), and step 1 found the monitor (`L22i-30`, 1920x1080@60). Boot 2 (step 2, `dcn_hdmi_modeset true`) blacked out the **internal panel** and froze the machine. No syslog reached the disk and no crash marker was left, so the freeze came after `head_start()` had returned and cleared its marker.

### The cause in the source

Boot 0 shows the panel on OTG0, DIG0 (back end `0x100`), PHY A, with `OTG0_PIXEL_RATE_CNTL 0x10`: the eDP runs on the DP DTO. Step 2 (`dcn21_head.cpp`) started HDMI-A-1 on OTG1 with:

- `SetPixelClock` with `pll_id ATOM_COMBOPHY_PLL0` (fixed), in `dcn21_enable_stream_timing()` and again in `dcn21_head_off()`;
- `PHYPLLA_PIXCLK_RESYNC_CNTL` for the resync (fixed).

PLL0 is PHY A's PLL, the panel's PHY (`atomfirmware.h`: `ATOM_COMBOPHY_PLL0` 20 to `PLL5` 25; `command_table_helper2_dce112.c clock_source_id_to_atom()`, which DCN 2.1 uses, maps `CLOCK_SOURCE_COMBO_PHY_PLLn` to `ATOM_COMBOPHY_PLLn`). Linux v6.12 `dcn21_resource.c` builds five PLL clock sources on `clk_src_regs[0..4]` = PHYPLL A to E, and the DP DTO the panel runs on is created on `clk_src_regs[0]` too ("todo: not reuse phy_pll registers"). So both writes hit the panel's clock path. The mmiotrace shows what Linux does for the same monitor: `PHYPLLB_PIXCLK_RESYNC_CNTL` (read `0x101`, written `0x101`), PLL B, the HDMI PHY's own PLL. Linux writes nothing to OTG0, DIG0 or PHYPLLA during the HDMI enable (72.540 to 72.595 s in the trace).

**Fix:** `dcn21_head.pll` is the PHY of the stream (`transmitter`, `link_factory.c translate_encoder_to_transmitter()`); `SetPixelClock` (on and off) uses `ATOM_COMBOPHY_PLL0 + pll`, and the resync uses `PHYPLL<n>_PIXCLK_RESYNC_CNTL` (`0x0040 + n`, E at `0x004c`, `BASE_IDX 1`). A new check refuses a PLL whose DIG has a front end, which is the lit panel's. The start logs `encoder ... -> transmitter n, pll combophyn`. In Linux the first free PLL is taken (`dc_resource_find_first_free_pll()`); the trace shows it is B for this setup, the same as the PHY rule.

### What else differs from Linux (not changed)

- Linux runs `SetPixelClock`, `DIGxEncoderControl` and `DIG1TransmitterControl` in the DMCUB (`command_table2.c`, `dmub_command_table` is true for DCN 2.1 in `dcn21_resource.c`). The trace has `DMCUB_INBOX1_WPTR` writes exactly where those tables run. R5 runs them in the AtomBIOS interpreter on the CPU, the path Linux takes without DMUB. They are the same tables.
- DPG: Linux blanks with black (`DPG_CONTROL 0x41`); R5 shows colour squares on purpose.
- `OTG1_OTG_VSTARTUP_PARAM` `0xd`, `VUPDATE_PARAM 0x11b0226`, `VREADY_PARAM 0x16e` come from DML in Linux; R5 computes them without a plane (deliberate difference in step 2).
- For HDMI Linux sets `FMT_DYNAMIC_EXP_CNTL 0x11`; R5's DVI path resets it (the HDMI path of step 3 is checked on the stick).

### A freeze is named

- `dcn_step()` (`dcn_display.cpp`): every step of the head start rewrites the marker as `armed head-<nn>-<step>` and appends the step to `radeon_hd_dcn_steps` next to the marker, both fsynced before the step runs. The steps are `fmt`, `otg-clocks`, `setpixelclock`, `otg-timing`, `dpg`, `otg-enable`, `dig-connect`, `encoder-setup`, `hdmi-signal`, `transmitter-on`, `plane`.
- The next start prints the old step log as `dcn: last start step: <time> head-<nn>-<step>`, and an armed marker as `the last start did not finish step ...`.
- After a head start that returned, the marker stays armed as `settle-head` for 10 s (a thread clears it), so a black screen or a freeze shortly after the start is named too.

### Bisect probes

The round 7 probes stay, all behind `dcn_bisect true`. The loader now reads the setting too: the points before the loader read the settings (start, after the text console, before `main`) are gone, and the GOP and before-kernel points only run with the setting. `memsize_read` stays off (no plan sets it).

The legacy reads of `generated/GPU-TRACE-AUDIT-GEMINI.md` F1, F2, F4, F5 (`bios.cpp` scratch write and `isposted` CRTC reads, `sensors.cpp`, the VGA ROM fallback) run at every start, also in round 7 boot 0, which worked, so they are not what blacked out the panel in step 2. They are fixed on the separate branch `radeon-no-legacy-regs`; this branch does not touch those files.

## Round 9: HDMI got no picture (29 Nov 2026)

Round 8 on the 5625U (`generated/hdmi-logs/round-8-boots-0-3.syslog`, stick = `68dc8928c7` + PR #4714): no crash, the panel stayed on, and every table returned "No error". OTG1 ran at 60 Hz, but the monitor got no signal in step 2 (DVI test pattern) or in steps 2+3 (HDMI + plane).

### Linux and R5 side by side for HDMI-A-1

| | Linux (mmiotrace) | R5 round 8 |
|---|---|---|
| OTG, DIG, PHY, PLL | OTG1, DIG1, PHY B, PHYPLL B | OTG1, DIG1, transmitter 1 (encoder `0x1e` enum 2), PLL combophy1 |
| FE | `DIG1_DIG_FE_CNTL 0x1 -> 0x11 -> 0x111` | `0x111` |
| BE before the transmitter | `0x30000 -> 0x30200` (HDMI mode, FE1) | mode set, FE1 set |
| Transmitter | DMCUB (`DMCUB_INBOX1_WPTR 0xec0`) | AtomBIOS on the CPU, "No error" |
| **BE after the transmitter** | **`0x10030000 -> 0x10030200`** (HPD select 1, FE1 again) | **`0x10020000` / `0x10030000`: FE_SOURCE_SELECT 0** |
| `HDMI_CONTROL` | `0x10019` | `0x11` |
| AVI | generic packet 0, `HDMI_GENERIC_PACKET_CONTROL0 0x3`, line 2 | `HDMI_INFOFRAME_CONTROL0` AVI bits (the audio frame register on DCN) |
| `HDMI_GC`, `HDMI_DB_CONTROL` | `0x4`, DB_DISABLE | `0`, `0` |
| `OTG1_PIXEL_RATE_CNTL` | never written from the host (the DMCUB table does it) | `0x0000c000`, the same value as before the start (boot 0); `0xc000` is `OTG1_DIO_FIFO_ERROR`, source 0. Not checked against Linux, which cannot be seen in a host trace |
| SYMCLK/PHYSYMCLK, `PHY*_CLK_EN` | no host write in the trace (`dccg21` has no `enable_symclk_se`) | none |
| HPD | `DIG_HPD_SELECT 1` (set by the transmitter table) | the same (`0x1xxxxxxx`) |

### The causes in the source (all of them)

Two independent reviews (this session's `generated/hdmi-handover/round-9-diff.md`, write by write, and the lead's `round-9-lead-review.md`, D1 to D16) agree. The monitor stayed in standby: no valid TMDS signal. The two causes that each keep it there:

1. **The VBIOS tables ran in the wrong place (D2).** On DCN 2.1 Linux sends SetPixelClock, DIGxEncoderControl and DIG1TransmitterControl to the DMCUB (`command_table2.c` `*_dmcub()`, `dcn21_resource.c dmub_command_table = true`). The host trace has no write to a PHY, UNIPHY, SYMCLK or `OTG_PIXEL_RATE` register at all: the PLL, the PHY power and lanes and the pixel clock source are set inside the DMCUB. R5 ran the tables in the CPU interpreter; they returned "No error", `OTG1_PIXEL_RATE_CNTL` never changed and kept the DIO FIFO error (D4).
2. **The back end lost its front end after the transmitter (D1).** Linux repairs it in `link_set_dpms_on()` ("This second call is needed to reconfigure the DIG as a workaround for the incorrect value being applied from transmitter control"): `link_enc->funcs->setup()`, then `dcn20_enable_stream()` → `setup_dio_stream_encoder()` → `connect_dig_be_to_fe()`. The trace ends with `0x10030000 -> 0x10030200`; R5 ended at `0x10020000`/`0x10030000`.

### What changed (one commit, every difference)

| Item | Change |
|---|---|
| D1 | `dig-reconnect` after the transmitter: DIG_MODE again, FE select again |
| D2 | `dcn21_dmub_vbios()`: the three tables as DMUB commands (header type 128, sub type 0/1/2, payload 12/60/16, 64-byte ring slots, WPTR, wait for RPTR up to 100 ms as `dmub_srv_wait_for_idle()`); never on the CPU; step 2 refuses to start without DMUB |
| D3 | `PHYPLL<n>_PIXCLK_ENABLE` required after SetPixelClock |
| D4 | DIO FIFO error read, written back (write-one-to-clear attempt), read again two frames later, in the final check |
| D5 | step 3 for the trace mode: the 802 trace writes replayed in order (pipe split HUBP1+HUBP2 onto OPP1, pipe power-up with the PG_STATUS waits, DML request/TTU/prefetch values, hubbub watermarks, DPPCLK, MPC/OCSC), only the surface address replaced; other modes: one pipe, powered up first |
| D6 | transmitter `connobj_id 0`, as the trace |
| D7 | HDMI signalling by default; `dcn_hdmi_signal false` is the DVI fallback |
| D8 | `TMDS_CTL0 = 1` on our DIG |
| D9 | our PLL powered down first (SET_PIXEL_CLOCK `pixclk 0`, `mode 0x0f`, `misc 0x01`, `crtc 0xff`), as Linux does for all five at init |
| D10 | `OPTC_SEG1_SRC_SEL = 0xf` |
| D11 | `HDMI_CONTROL 0x10019` (the SCRAMBLE/CLOCK_RATE masks were wrong), GC `AVMUTE_CONT`, DB_DISABLE, `AFMT_AUDIO_CLOCK_EN`, AVI as generic packet 0 with Linux's payload (PB1 `0x1e`, PB3 `0x80`, VIC 16, bars), generic slots 2–4 off |
| D12 | `FMT_DYNAMIC_EXP 0x11` for HDMI |
| D13 | `VSTARTUP 0xd`, `VUPDATE 0x11b0226`, `VREADY 0x16e` for the trace mode; `VTG1 0x4610000` and `VERTICAL_INTERRUPT2 0x1d` follow |
| D14 | SCDC TMDS_CONFIG `0x00` over DDC after the transmitter (write + one-byte read; Haiku's i2c layer has no write-only transfer) |
| D15 | DMUB waits for SCRATCH0 bits 0 and 1, then up to 100 ms for `PWAIT_MODE_STATUS` (logged, not required) |
| D16 | `chain <stage>:` lines after init, SetPixelClock, the encoder, the transmitter, the reconnect, the plane and at head on: PHYPLL resync, `OTG_PIXEL_RATE_CNTL`, OTG status and frame, FE, BE, `DIG_BE_EN_CNTL`, `DIG_FIFO_STATUS`, `DIG_CLOCK_PATTERN`, `TMDS_CNTL`, `TMDS_CTL_BITS`, `UNIPHY<n>_LINK_CNTL`/`CHANNEL_XBAR`, DMUB RPTR/WPTR; then `chain ok` or `chain broken: <first link>` |

Found by this session beyond D1 to D16:
- `DIG_BE_EN_CNTL` (`DIG_ENABLE`, `DIG_SYMCLK_BE_ON`): the panel's DIG0 reads `0x101`, DIG1 `0x100` before the start; the host never writes it, so the DMCUB transmitter table must set `DIG_ENABLE`. It is part of the final check.
- Linux sends **no** transmitter INIT for PHY 1 (the decoded commands show INIT/power commands only for the eDP's PHY 0); R5 sends none either.
- `HDMI_GENERIC_PACKET_CONTROL0` is written whole (`0x3`), not read-modify-written, so a slot the firmware left on goes off.
- The eDP-pipe writes, the DPPCLK fields of pipes 0/3, the interrupt enables and the debug index are left out of the plane replay on purpose (table above and `round-9-diff.md` section C).

### Deliberate differences that stay

- DPG colour squares instead of black (`DPG_CONTROL 0x41`) in step 2, as a visible test.
- No HDMI audio (ACR, audio info frame, `AFMT_AUDIO_PACKET_CONTROL`); only the audio clock enable that Linux sets with the stream attributes.
- `DIO_MEM_PWR_CTRL`, `DCCG_GATE_DISABLE_CNTL/2` (global, written 0 at Linux's init) are left as the firmware set them; not read back yet.
- The plane values come from amdgpu's DML for this one mode; R5 has no DML, so other modes get the one-pipe path without DML values.
- The DMUB command result field is not read; Linux waits only for idle too (`DM_DMUB_WAIT_TYPE_WAIT`).

## Round 10: the plane showed nothing (29 Nov 2026)

Round 9 on the 5625U (`generated/hdmi-logs/round-9-boots-0-3.syslog`): **HDMI shows a picture.** Step 2 gave the colour squares with HDMI and with DVI signalling, `chain ok`, no crash. Step 3 replayed all 802 writes, the pipes powered up, the DPG went off, but the monitor showed no R5 test frame.

### The plane path against the trace, including what Linux set before the HDMI window

| Part | Linux | R5 round 9 | Round 10 |
|---|---|---|---|
| HUBBUB system context (`hubbub21_init_dchub()`, dc init 71.1113) | `DCN_VM_FB_LOCATION_BASE 0xf400`, `TOP 0xf41f`, `FB_OFFSET 0x810`, AGP `0xffffff/0/0`, VMID 0 from the GART | **never written**: the firmware's values. `TOP` is in 16 MiB units; a top that covers only the firmware framebuffer puts R5's buffer (FB offset `0x10c9000`, 16.8 MiB) outside the frame buffer | written from R5's own GC MC registers (`MC_VM_FB_LOCATION_*`, `MC_VM_FB_OFFSET`, `MC_VM_AGP_*`, `VM_CONTEXT0_PAGE_TABLE_*`), the way Linux takes them from `adev->gmc`; before and after logged |
| DCHVM (`dcn21_dchvm_init()`) | `DCHVM_CTRL0 0x1`, `RIOMMU_CTRL0 0x2`, `0x3`, `DCHVM_CLK_CTRL 0xa00` | **never done**, while the replay writes `DCHUBBUB_ARB_HOSTVM_CNTL 0xf0802038` | done: INIT_REQ, poll RIOMMU_ACTIVE, POWERSTATUS, PREFETCH_REQ, clock gating, poll PREFETCH_DONE |
| System aperture | `HUBPREQn_DCN_VM_SYSTEM_APERTURE 0x3d0000-0x3d0800` (`<< 18` = `0xf400000000`-`0xf420000000`) | the same (replay); R5's MMHUB aperture is the same | = |
| Display clocks (VBIOS SMU, `rn_clk_mgr_vbios_smu.c`) | count 1, DCFCLK 400 (`0x08`), deep sleep 11 (`0x09`), DISPCLK 151, DPPCLK 100 | **`0x05` sent as "DCFCLK"**: that is `SetDprefclkFreq`, the DP reference clock the panel's DTO runs from; DISPCLK/DPPCLK 720 | DCFCLK `0x08` 400, deep sleep 11, count 2; DISPCLK/DPPCLK stay at least 720 (deliberate: Linux splits the eDP over pipes 0 and 3; under R5 the panel runs on pipe 0 alone at 138.8 MHz and needs more than 100 MHz) |
| DCHUBBUB arbiter and watermarks | `ARB_*` A–D, SAT_LEVEL, DF_REQ, HOSTVM, DRAM_STATE | replayed | = |
| DPP/CM/CNVC | `CNVC SURFACE_PIXEL_FORMAT 8`, `FORMAT_CONTROL 0x100101`, CM bypass/ICSC 0 | replayed | = |
| MPC/OPP/ODM | MPCC1 top 1 bot → MPCC2 top 2, both OPP 1, `MPC_OUT1_MUX 1`, `MPCC_CONTROL 0xffff0423/0422` (global alpha 0xff), OPP_PIPE1 `0x3`, ODM single segment | replayed | =; test frame now opaque (alpha 0xff) although global alpha ignores it |
| Surface | linear (`TILING_CONFIG 0x80`), pitch `0x77f`, ARGB8888, `0xf41f000000`, viewports 0 and `0x3c0`, 960 wide | same, R5's address `0xf4010c9000` | = |
| Locks | `OTG1_OTG_MASTER_UPDATE_LOCK` 1/0 around each commit, `DCSURF_FLIP_CONTROL` update lock 0 | replayed, ends unlocked | = |
| CPU writes to the buffer | (n/a) | painted through the write-combined BAR, no fence | read back and fenced before the plane |

The two causes that fit "everything on, picture black": the HUBBUB system context (the HUBP fetch misses the frame buffer, or stalls in host VM without the rIOMMU handshake). Both are fixed. The wrong SMU message is fixed too; it set the DP reference clock instead of DCFCLK.

### Read-back after the plane

After the replay and two frames: `plane after replay: hubpN cntl ... flip ... inuse ... earliest ... readline ... mpccN status ...` for both pipes, `otg1 pipe update`, `opp1 pipe`, the `DCN_VM` FB range; then the HUBP underflow is cleared and checked again (`no hubp underflow`, or `underflow ... AGAIN`). `dchub before:` / `dchub after:` show the system context and the DCHVM state. The `inuse`/`earliest` address shows whether HUBP took R5's surface.

### Not changed

The GFX9 contracts. Without `multi_screen true` nothing of step 4 below runs, and with one screen app_server behaves as on `main`.

## Round 10: the desktop on the HDMI screen, hot plug, the Display page (29 Nov 2026)

Step 4 so far put a second screen in memory (`multi_screen_test_output`). Round 10 drives the real HDMI head from app_server. All of it is opt-in: `multi_screen true` in the radeon_hd settings. Without it the accelerant starts no head on its own unless `dcn_hdmi_modeset` asks (the boot test of rounds 2 to 9), and app_server has one screen.

### The path

| Layer | What it does |
|---|---|
| Accelerant (`hooks.cpp`, `dcn_display.cpp`) | Private hooks behind `get_accelerant_hook()` (`r5_display_outputs.h`, feature codes `0x52356f01` to `0x52356f05`): the number of outputs, an output's state (connector name, connected, EDID, modes), set a mode (starts the head with a buffer for app_server), off (stops the head), a generation that goes up on every change. An output exists for every HDMI/DVI connector, also while nothing is plugged in. |
| Head (`dcn21_head.cpp`) | `head_start(state, edid, buffer)` starts steps 2+3 and hands back the plane's buffer (CPU address, pitch, size, `B_RGB32`); the buffer is kept and reused after a stop, so a copy that is still under way never writes to freed memory. `head_stop()` blanks both HUBPs and switches the head off. |
| Hot plug (`dcn_display.cpp`, `dcn21_hotplug.cpp`) | A thread reads the HPD pin of every output every 500 ms. A rising edge reads the EDID again; a falling edge marks the output disconnected; both bump the generation. |
| app_server (`ScreenManager.cpp`, `R5OutputHWInterface.*`) | With `multi_screen true` one `R5OutputHWInterface` per output, after the main screen. It polls the generation and the settings file every 500 ms and then calls `_NotifyScreenChanged()`, Haiku's own path to `Desktop::ScreenChanged()`, which sets the preferred mode again: that starts the head (plugged in) or calls the off hook (unplugged). Its front buffer is the head's plane. |
| Desktop (`VirtualScreen.cpp`, `Desktop.cpp`) | A screen whose monitor is unplugged has no frame and is not part of the desktop, the pointer bounds or `BScreen::SetToNext()`. A further screen goes to the place stored for that monitor, else right of the desktop. Windows that are on no screen any more go to the nearest screen that is left (`Desktop::_R5RescueWindows()`). |
| Settings, Display page (`DisplayModule.cpp`, `DisplayScreens.cpp`) | Lists the connected screens with the monitor's name. Clicking a screen gives its own resolution, colours and refresh (Apply and the 12 second check as before, on that screen). Dragging a further screen stores its place (`multi_screen_place <key> <x> <y>` in the radeon_hd settings, every other line kept); app_server picks it up within half a second. The page checks every second for a monitor plugged in or out. Revert puts back the mode of every screen and every place from when the page was opened. |

The monitor key is vendor, product and serial from the EDID (`r5_monitor_key.h`, the same function in app_server and Settings), so a monitor keeps its place when it is plugged into another port.

### Placement

The main screen's frame buffer starts the desktop at (0, 0), so a further screen goes right of or below it (x and y at least 0). A stored place is used when it overlaps no other screen and touches one; otherwise the screen goes right of the desktop, top aligned. A drag that puts a screen left of or above the main screen is not stored; the tiles go back and the page says why.

### Hot plug: polling, not the interrupt

Linux uses the HPD interrupt and polls only where a connector has none. R5 polls every 500 ms. The HPD interrupt would come through the interrupt handler ring that the GFX9 interrupt contract fixes (`docs/GRAPHICS.md`); adding display sources there is a change of that contract and was not asked for. The poll reads one register per output and is the fallback Linux itself has.

### air/OS

Read again: `src/servers/app/DisplayLayout.{h,cpp}` and `src/preferences/screen/DisplayLayoutState.{h,cpp}`, all `Copyright 2026, Haiku, Inc.`, MIT. Taken as ideas, written fresh in R5's classes, no code copied: a key per monitor from the EDID (`MakeKey()`), a remembered place per monitor, a window that is left on no screen goes to the nearest one (`DisplayNearest()`), and screens that do not overlap and touch (`_Separate()` / `_Normalize()`; R5 refuses an overlapping place instead of moving it). Not taken: air/OS keeps one `Screen` for all monitors; R5 keeps Haiku's one `Screen` per output in one `VirtualScreen`. Because no code was copied, no notice is added to `THIRD_PARTY_NOTICES.md`.

### Limits

- Only the mode of the Linux trace, 1920 x 1080 at 60 Hz, is offered on the HDMI screen, and only when the EDID has it: step 3 replays the trace's plane for that mode.
- A further screen goes right of or below the main screen, not left or above.
- The place is stored in the radeon_hd settings of the account that runs Settings; app_server reads the administrator's. A standard account's drag is therefore not used.
- DP over USB-C stays out (next section).
- Not run on the 5625U yet. QEMU has no DCN GPU: there the accelerant has no outputs and app_server has one screen.

## Round 11: the head from app_server, and a plane test that names its own result (29 Nov 2026)

The round 10 stick (`generated/boot-5625u-66`): boot 1 left standby but showed black; boots 2 and 3 never started the HDMI head. No new Linux trace was taken (owner); the causes come from round 9 against round 10, the existing trace and the read-back values.

### Boots 2 and 3: the head never started (fixed)

`R5OutputHWInterface::_ReadInfo()` set its current mode to the monitor's mode. VirtualScreen then asked for the preferred mode, the same mode, and Haiku's `Screen::SetMode()` returns at once when the new mode memcmp-equals the current one, so `R5OutputHWInterface::SetMode()` never ran. The same short-cut also skipped the stop on unplug (`GetPreferredMode()` gave the running mode). Now the current mode of a hardware screen is what its head shows: a "head off" mode (pixel clock 0, which no monitor mode has) until `SetMode()` starts the head, again after a stop, an unplug or a failed start, and `GetPreferredMode()` gives that off mode while unplugged. Checked on paper:

| Path | What reaches the head |
|---|---|
| Start with the cable in | a stored or the preferred mode differs from "off": start |
| Start without the cable, then plug in | start: off (equal, no call); plug in: preferred mode, start |
| Unplug, plug in | unplug: off mode differs from the running mode, stop; plug in: start |
| Display page sets a mode | another mode: start with it (a running head is stopped first); the same mode: nothing to do |
| Stored place changes | same mode, no call (correct); `UpdateFrame()` moves the screen |

Also in review: `SetMode()` freed the previous `AccelerantBuffer` while the main screen's interface could still copy into it until `UpdateFrame()` ran (a mode change on a running screen). The previous buffer is now freed one change later. The log line "no second output" said "no test output" in fact; it says so now.

### Boot 1: why black (round 9 against round 10)

- Round 9's colour squares came from its boot 1, step 2 alone. Round 9's boot 2 (steps 2+3) was black, exactly like round 10's boot 1. So round 10 is not a regression: the plane has never shown a picture.
- The squares lasted 0.13 s because the trace's own DPG writes switch the DPG off at row 125 of the replay, before the plane is set up (Linux blanks with the DPG while it programs).
- 10a (HUBBUB system context, DCHVM init, SMU `0x08`/`0x09`) is Linux's own dc init: `hubbub21_init_dchub()` runs `dcn21_dchvm_init()` unconditionally; with no IOMMU, `RIOMMU_ACTIVE` stays 0 and Linux goes on as R5 does. `DCHUBBUB_ARB_HOSTVM_CNTL` is arbiter QoS only (`dcn_2_1_0_sh_mask.h`). Round 9 sent `SetDprefclkFreq` by mistake; that boot was black too, so it did not hide or cause anything. Kept.
- `DCSURF_SURFACE_INUSE` 0 does not prove that the surface was not taken: `DCSURF_SURFACE_EARLIEST_INUSE` was R5's address, and Linux's `hubp1_is_flip_pending()` judges a flip by the earliest address.
- Deliberate differences that stay: DISPCLK/DPPCLK at least 720 MHz (round 10); display count 2 (Linux's `rn_get_active_display_cnt_wa()` counted 1 at that moment of the trace, before the HDMI DIG was enabled).

What is left can only be found on the hardware, so boot 1 now measures it.

### Boot 1 measures its own result

1. The trace's DPG rows are left out of the replay (logged: `DPG rows left to R5`), so the squares stay on while the pipe is set up; the boot test holds them at least 5 s (logged with times).
2. The plane buffer is read back through the BAR (first pixels, the centre, the last).
3. After the replay: every register the trace wrote is read back and compared with Linux's last value (`trace check:`), and the panel's pipe 0, which shows a picture, is compared with the HDMI pipe 1, register by register (`pipes:`, 182 registers from `dcn21_pipe_regs.h`, generated by `scripts/dcn21-pipe-regs.py` from amdgpu's offsets).
4. The OTG CRC is taken of the squares, of DPG black and of DPG magenta. MPCC1 and MPCC2 get a magenta background (12 bit, as `mpc2_set_bg_color()`), the DPG goes off, and the CRC of what the MPC tree gives is compared: the same as black, the plane delivers black pixels and the squares go back on; the same as magenta, the plane gives no pixels and magenta stays; another value, a picture, it stays. The DPP CRCs of pipes 1 and 2, with the panel's DPP 0 as reference, say whether the DPPs get pixels. The CRC units are put back afterwards.

So the owner sees one of three things: the R5 test frame (the plane works), magenta (the plane gives no pixels), or the squares again (the plane gives black). The log line `boot test: result ...` says the same. Every path that cannot run the test says so (`boot test: not run (...)`: no buffer, not the trace path, the replay failed, the block stopped answering). app_server's start does no holds, no comparisons and no CRC test; it switches the DPG off after the replay, as at the end of the trace.

### DisplayPort

The DisplayPort branch (PR #4718) is merged into this branch. It stays off by default (`dcn_dp_aux` false: one log line per DP connector, no register write); the HDMI boots run with it off. With nothing on USB-C, `dcn_dp_aux true` only sets up and reads HPD3/HPD4 and stops at `hpd low`. A DP head takes the last free OTG, so OTG1 stays free for the HDMI trace path, and the DP hot-plug watch arms the settle marker again after its own marker. A DP output is not one of app_server's outputs yet (no DP plane); the round 11 SetMode fix is in `R5OutputHWInterface` and covers a DP output when one is added.

### Limits

- Not run on the 5625U. The boot-1 test reads the CRC units for the first time; if the CRCs are not usable it says so and leaves the plane on.
- That a magenta background shows when the plane gives no pixels follows from how MPCC blends; it is not proven on this hardware. The CRC result does not depend on it.

## Round 12: a desk round on stick 67 (30 Nov 2026)

Stick 67 (`generated/boot-5625u-67`, 7 boots). No new Linux trace; the whole path was gone through on paper against the trace and the stick's own read-backs.

### What stick 67 really showed

- **Only the boot test hung.** The step lists a start prints ("last start step") are the history of the start before it, not a failure; only one start reports `did not finish`, the boot test (boot at line 3005, reported at 6955). The app_server starts with the cable in at boot, the unplug and plug in, and the plug in on the desktop all reached `settle-head ... marker cleared` and sign-in.
- **The boot test ran to its end, then the machine hung within 10 s.** The owner saw squares, magenta, black, squares: the test's own sequence up to `PLANE BLACK`, which comes after steps 16 to 18. The marker said `armed settle-head`, so the start had returned. The step log's appends 16 to 18 and the syslog tail were lost with the power-off; the marker, rewritten whole and fsynced, survived.
- **The verdict: black pixels, not "no pixels".** Black after magenta means the MPC tree shows the plane's pixels and they are black; the magenta background did not show.
- **"DPG still on at head on" (`dpg 0x00661000`) is off:** `DPG_EN` is bit 0. The other bits are the squares' mode and size, left in the register.
- **Every wait in the plane start has a bound** (DMUB, SMU, DPG double buffer, pipe power, DCHVM, blank). The hang was not a loop in R5's code.

### Linux's register state against R5's

Every pipe 1/2, MPC, CM, DSCL, FMT and DCHUBBUB register Linux wrote over the whole trace (to 92.7 s) ends at the value the replay leaves, with these exceptions:
- written at Linux's dc init, outside the window: the system context (10a mirrors it); `DCN_VM_AGP_BOT/TOP/BASE` (Linux `0xffffff/0/0`, AGP off; R5 wrote `0/0/0`, a 16 MiB window at address 0); `HUBPREQ1/2_DCSURF_FLIP_CONTROL2` 0; `ODM1_OPTC_INPUT_GLOBAL_CONTROL` underflow clear. R5 now writes them as Linux.
- VMID 0: R5 mirrors its own GART (deliberate).

Linux's own read-backs after its flip (`FLIP_CONTROL 0x04100000`, `EARLIEST_INUSE 0xf41f000000`) are the state R5 reaches; Linux never reads `INUSE`, so `INUSE 0` is no evidence. What does differ is outside the DCN registers: Linux had the IOMMU running (`DCHVM_RIOMMU_CTRL0 3`, AMD-Vi), R5 has none. Whether the plane fetches the right memory at all cannot be decided on paper, so stick 68 measures it.

### What changed

- The boot test's **report** (`radeon_hd_dcn_report` next to the marker): every result line is written into it, the whole file rewritten and fsynced at each line (the way the marker survived). The next start prints it (`last report:`) and keeps it as `.prev`; `boot-next` and `read-stick-logs.py` copy it. The last 1 KiB is kept for the test's own lines, so the comparison can never push the verdict out.
- A plane that **fails the test is blanked** (`hubp2_set_blank()`: `HUBP_BLANK_EN` and `HUBP_TTU_DISABLE`, then up to 100 ms for no outstanding requests) before the squares go back on; the boot test no longer touches the panel's DPP 0.
- **Linux-equal setup:** AGP off, `FLIP_CONTROL2` 0, ODM1 underflow clear.
- **Two switches for the hypotheses:** `dcn_plane_mirror_panel true` (the plane fetches the panel's own frame buffer, HUBP0's surface, when it has the same format) and `dcn_dchvm false` (no HOSTVM init).
- `dcn21_log_plane()` reads pipe 0 (the panel's) as the reference.

### Stick 68 (`boot-next dcn12`)

| Boot | Question | Picture: works | Picture: fails |
|---|---|---|---|
| 1 | does the Linux-equal setup fix R5's buffer? | the R5 test frame | squares again (black) or magenta (no pixels) |
| 2 | is the pipe fine and R5's buffer the problem? | the panel's picture on HDMI | squares again |
| 3 | does the DCHVM init without an rIOMMU stop the fetch? | the R5 test frame | squares again |
| 4 | the desktop with the same setup | the desktop on HDMI | black HDMI screen |

Every boot leaves `boot test: result ...` in the report, also when it hangs. When the CRC gives no usable values (`UNKNOWN`), the plane stays on as it is, as in round 11, and the owner's picture is the answer.

## Round 13: the clock path, the read-back, records that reach the disk (30 Nov 2026)

Stick 68: boots 1 to 3 (the boot test) showed squares, the flash and squares again, then hung; boot 4 (`multi_screen`) showed a black HDMI monitor and did not hang. An independent review (`generated/hdmi-research/FINDINGS.md`) was checked claim by claim.

### Why the records stop too early

Haiku's BFS `fsync()` is `bfs_fsync()` → `Inode::Sync()` → `file_cache_sync()`: the file's data only. The new size and block list of a truncated or appended file stay in the BFS journal, and the USB stick's cache is not flushed, until the next journal flush (`Journal.cpp`, which sends `B_FLUSH_DRIVE_CACHE`) or a `sync()` (`vfs.cpp`). The marker, the step log and the report were all written with `O_TRUNC` or `O_APPEND` and `fsync()` only. After a hang and a power-off the stick held their metadata from the last periodic flush: the records stop at some earlier point, not where the code stopped, and the marker can be newer than the step log (stick 67, and boot 2 of stick 68 with `settle-head`). So stick 68's step log and report cannot place the hang. Now every record write (marker, step, report, marker clear) is followed by `sync()`, which commits the journal of every volume and flushes the drive cache. It costs a few seconds per head start on a USB stick.

### The freeze (owner, stick 68 boots 1 to 3)

The boot test ran, sign-in and the desktop with Deskbar came up, and a few seconds later the mouse froze with the picture still on screen. Stick 68's boot 4 (no boot test) and round 10's boot 1 (plane, no extras) did not freeze; the freeze came with round 11's boot-test extras (the 5 s hold, the OTG and DPP CRC units, DPG solid colours, the MPCC background, the register comparisons, the DPG squares over the plane). That nothing of those 20 to 30 seconds reached the disk, not even the syslog, fits the BFS finding above (no journal flush happened in that window, and the power was then cut); a USB stall is not needed to explain it, and not ruled out. A frozen pointer with the picture up is a system stall (CPU, interrupts or the bus), not a dead display.

### The clock path against Linux

- `DENTIST_DISPCLK_CNTL 0x141f1414` is 720 MHz: DISPCLK and DPPCLK DID `0x14`, divider 5 (DID 0x08–0x3F: 2 + (DID − 8) × 0.25) of the 3600 MHz VCO. R5 asks for 720 MHz, so the SMU has nothing to change; its answer 1 is right. Linux's `0x00794400` has the read divider `0x44` = 18, 200 MHz: Linux asked for 151 MHz and the SMU set 200 (the trace reads 200 back). The 720 MHz stays deliberate (R5's panel runs on one pipe).
- Linux's whole VBIOS SMU sequence (trace): GetSmuVersion, EnableTmdp48MHzRefclkPwrDown(1) at init; display count 1; hard min DCFCLK 400; deep sleep 11; DISPCLK; DPPCLK; SetPhyclkVoltageByFreq 270; UpdatePmeRestore(0) at the start of the commit the replay is taken from; deep sleep 10 after it. R5 sent only count (2), DCFCLK, deep sleep, DISPCLK and DPPCLK. Now R5 sends Linux's sequence (count 1), reads the value the SMU actually set (`C2PMSG_83`) and DENTIST after every message, into the report.

### Other claims of the review

- `MPCC_STATUS` 0 on the HDMI pipes after boot 4's replay while the panel's reads `0x2` (busy): real, and the only reading Linux has is `0x5` before it attached the pipes. It is now read back with the rest of the blend tree (below).
- "Boots 1 to 3 died in the 5 s wait": not supported; the records could not place it (above), and the owner saw the test's sequence.

### The machine comparison with Linux

From this round on, "matches Linux" is checked by a script, not by reading.

- **The access log** (`dcn_access_log true`). Every register access of the accelerant goes through `_read32()`/`_write32()` (`accelerant.h`, copied into `distro/` with an R5 snippet). From the probe until the first head is on, each access is kept in memory and written to `radeon_hd_dcn_access` next to the marker, in mmiotrace's format (map 31, Linux's BAR address `0xd0500000` plus the offset). The log is flushed and synced at every step, so a hang keeps everything up to the step it hung in. It covers DCN, the VBIOS SMU mailbox, the MMHUB/GC reads, the DMUB registers and the VBIOS interpreter. It does not cover the kernel driver's accesses (PSP, GFX, NBIO).
- **`scripts/dcn21-diff-linux.py`** takes Linux's trace (to the plane, 72.7163 s by default) and the R5 log, names both from `dcn_2_1_0_offset.h` and the SMU mailbox, decodes the SMU messages, and lists every difference: missing, extra, a different last value, a different order, and reads Linux makes and R5 does not. Each difference with a known reason is marked "expected" with that reason; the rest are open. Self-test: Linux against Linux gives 0.
- **Dry run.** QEMU has no DCN, so the HDMI start cannot run there. The plane phase was modelled from the code as written: the replay table, the hub init with the values the 5625U logged, the SMU sequence, the init table. The link (step 2) cannot be modelled; the stick's log covers it. The plane-phase diff (`--only` the pipe 1/2, MPC, ODM1, OPP1, DPG1, DCHUBBUB, DCN_VM, DCHVM, DOMAIN 2–5 and DPPCLK registers):

| | SMU | missing | extra | value | order | open total |
|---|---|---|---|---|---|---|
| R5 round 12 | 9 | 2 | 0 | 1 | 37 | 49 |
| R5 round 13 | 0 | 0 | 0 | 0 | 1 | 1 |

- **Found by the script and fixed:**
  - Linux's dc init of pipes 1 and 2 before its commit: power up, MPC tree and mux reset, HUBP blank with TTU off, `FLIP_CONTROL2`, clocks off, power gate (71.087 to 71.396 s), then the DPP DTO and the watermarks (71.709947 s). R5 had started the replay from the firmware's pipe state. These 113 writes are now `dcn21_pipe_init_1080p60.h` (generated by `scripts/dcn21-pipe-init-from-trace.py`), run in Linux's three parts around R5's hub init and SMU messages. A power gate waits for the domain to reach its state, as `dcn20_dpp_pg_control()` does.
  - The SMU: `IsPeriodicRetrainingDisabled(1)` and display count 1 at init, display count 0 then 1 before the clocks (round 12 had sent 2).
  - The ODM1 underflow clear is Linux's exact value now (`0x80001000`, from the table).
- **Still open, with reason:**
  - the `OPP_PIPE1_OPP_PIPE_CONTROL` order: R5's step 2 writes it at Linux's moment (72.558 s); the plane-phase model leaves step 2 out.
- **Expected, with reason:** the panel's pipes 0 and 3; the DPG rows (squares); the surface address; VMID 0 (R5's GART); `DCHVM_RIOMMU_CTRL0`/`DCHVM_CLK_CTRL` (Linux writes them only after the rIOMMU answers); DISPCLK/DPPCLK 720 MHz.

### What the next start reads

On app_server's start (boot 4's path, no boot test, no 5 s wait), after the replay and again about 1 s later (a thread of its own; skipped if the head was stopped): MPCC control, top, bottom, OPP and status of pipes 1 and 2, the panel's MPCC status, `MPC_OUT1_MUX`, DENTIST, `DCHUBBUB_ARB_HOSTVM_CNTL`, and the HUBP state of pipes 0 to 2. `dcn_plane_mirror_panel` now also works on app_server's start. After that, a heartbeat: every 2 s for 60 s a synced line (OTG1 frame count and control, HUBP1/2, MPCC 0 to 2 status, DPG1), also after the boot test, so the last line before a freeze gives its time and state.

### Stick 69 (`boot-next dcn13`)

| Boot | Settings | Picture: works | Picture: fails |
|---|---|---|---|
| 1 | `multi_screen`, `dcn_access_log` | the desktop reaches the HDMI monitor | black |
| 2 | + `dcn_plane_mirror_panel` | the panel's picture on HDMI | black |
| 3 | + `dcn_dchvm false` | the desktop on HDMI | black |
| 4 | the boot test once more (with the access log), last | squares, flash, then the verdict picture; a freeze is possible | the report keeps the verdict and the heartbeat |

### Round 14: the state, the panel guard, the opt-in deep sleep

Stick 69 boot 1 (`multi_screen`, access log) ended with a dead DCN core: after `UpdatePmeRestore(0)` and deep sleep 10 every DCN read returned all ones in 139 ms, and the panel went dark. DMUB and DIO still answered.

- **Panel guard.** After every VBIOS SMU message and every step of the HDMI start, `dcn21_panel_guard()` reads HUBP0's `DCHUBP_CNTL` (not all ones, answered in under 10 ms) and, while OTG0 runs, waits up to 50 ms for its frame count to move. On a failure the step goes into the report, the start returns `B_IO_ERROR`, and no further SMU message is sent this boot (`smu ...: not sent (the panel guard tripped)`).
- **Deep sleep and PME are opt-in.** `UpdatePmeRestore(0)` before the replay and `SetMinDeepSleepDcfclk(10)` after it are sent only with `dcn_smu_pme_sleep true`. Under Linux the main SMU driver (MP1 `C2PMSG_66/82/90`) sends its own messages first; R5 sends none of them, so that path stays off until the state says why Linux survives it.
- **State dump.** `dcn_state_dump true` reads the list of `scripts/hw-trace/state-regs.py` (`dcn21_state_regs.h`, 5607 registers, the same list as Linux's dump) with the same gating, on the first HDMI start of a boot: before the replay (`radeon_hd_dcn_state_before`) and after it (`_after`). The file is filled first and committed with `sync()`; then each read writes the previous value and `reading` for this offset with one `pwrite()` and `fsync()`, so after a hang the file names the register. Three slow all-ones reads in a row stop the dump. The access log is paused while it runs. `docs/HARDWARE-BRINGUP.md`, "State dump", has the diff tools.
- **The full state diff.** Linux's state (3580 registers, run 2) against R5's programmed state from stick 69 boot 1's access log (493 registers, cut at the first all-ones read): 76 differ, 4 move by themselves, 3126 read only by Linux (R5 never touched them, so R5's value is the firmware's or the reset value), 37 only by R5. Linux run 1 against run 2: 14 differ (counters, read lines, DMCUB ring pointers, pending and status bits). Lists: `generated/hdmi-handover/round14-state/`.
- **HUBP1/2 stay `IN_BLANK` (Linux `0x000f0112`, R5 `0x000f011a`).** What the diff shows, field by field:
  - The configuration R5 writes into HUBP1/2, HUBPREQ1/2 (TTU, DLG, prefetch, VM aperture, request size), DPP, MPCC and OTG1 is Linux's: none of those registers differs.
  - `DCHVM_RIOMMU_STAT0`: Linux 3 (`RIOMMU_ACTIVE`, `HOSTVM_PREFETCH_DONE`), R5 0 ("riommu NOT ACTIVE" in every R5 log). Under Linux the AMD IOMMU answers, so `riommu_active` is true and dc's DML is computed with HostVM on (`pipe.src.hostvm`); the replayed DLG values budget page-table fetches in vblank (`DST_Y_PER_VM_VBLANK` 0xb, `ENABLE_L1_TLB` 1, `SYSTEM_ACCESS_MODE` 3). R5 has no IOMMU driver, so the rIOMMU never answers. This is the strongest candidate: R5 replays values made for a HostVM path that R5 does not have. The reference that settles it is Linux with the IOMMU off (`amd_iommu=off`): a trace and a state dump of that boot give dc's values without HostVM.
  - `DSCL1/2_LB_MEMORY_CTRL`: amdgpu writes `0x3f00`, the state holds `0x11113f00` (`LB_NUM_PARTITIONS` 0x11), so the hardware or the firmware sets the partitions. R5's value is unknown until its own dump.
  - `HUBP1/2_HUBP_CLK_CNTL`: Linux `0x00f00001` (all four clocks on), the value R5 replays `0x00500001` (DPPCLK_G and DCFCLK_G off). These are status bits; R5's state dump shows whether they come on.
  - `DCSURF_FLIP_CONTROL2`: Linux's state `0x40`, its trace writes `0x40` (the read default) and then 0, as R5 does. Both work under Linux; not changed.
- **Fixed from the diff (in this round):** the dc-init globals Linux writes and R5 never wrote (`HPD1_DC_HPD_TOGGLE_FILT_CNTL` 0x00a00032, `MICROSECOND_TIME_BASE_DIV` 0x120230, `MILLISECOND_TIME_BASE_DIV` 0x10bb80, `DISPCLK_FREQ_CHANGE_CNTL` 0x0e01003c, `REFCLK_CNTL` 0, `DIO_MEM_PWR_CTRL` 0, `DCCG_GATE_DISABLE_CNTL`/`2` 0, `DCFCLK_CNTL` 0x200; `dcn_dc_init_globals false` leaves them), `OTG1_OTG_DOUBLE_BUFFER_CONTROL` 0x02010000, and `OTG1_OTG_STATIC_SCREEN_CONTROL` 0x20800 after the replay.
- **The 772 open log differences of stick 69 boot 1** (`scripts/dcn21-diff-linux.py`): 11 fixed (above); 670 expected with a reason (GPU blocks outside the display that R5's kernel sets itself or does not use: GC 283, MMHUB 153, VCN 35, SDMA0 32, NBIO 14, OSSSYS 9, MP0 PSP 5, HDP 5, UVD 2, MP1 1; the panel and the other links: DP/AUX 38, DIG0/3/4 17, backlight and ABM 6, their power domains 7, MPC_OUT0/2/3 17, OTG/ODM/VTG 2 and 3 and VTG0 9, DC GPIO/I2C 22 (R5 bit-bangs DDC), HPD2/3 2, DPCS and PHY_AUX 2, `OTG1_OTG_GLOBAL_SYNC_STATUS` 1; values: DMCUB ring layout 6, `DPPCLK_DTO_CTRL` (panel pipes) 1, `DC_GPIO_DDC2_MASK` 1, HUBP1/2 all ones (the hang) 2); 91 open: the DIG1 HDMI audio, ACR, 60958 and infoframe packets (28, not the picture: the HUBP blank is upstream of the DIG), the main SMU driver's messages (3, decided above: off), and the order of the first writes in DIG1/OTG1/FMT1 (60; R5's start runs dc's functions in order at the head start, Linux at dc init and in the commit; R5's state dump shows whether the end state differs).
- **Not changed, with reason:** DISPCLK/DPPCLK 720 MHz and `DPPCLK_DTO_CTRL` 0x110 (R5's panel runs on one pipe at full DPPCLK), VMID 0 (R5's GART), the surface address, the DMCUB regions.

### Round 14: Linux without an IOMMU is R5's reference

Linux booted with `amd_iommu=off` shows a picture on HDMI (`generated/hdmi-research/linux-state-noiommu/`, 3582 registers twice; `DCHVM_RIOMMU_STAT0` 0, HUBP1 `0x000f0112`, MPCC1 status 2). So the picture does not need the IOMMU, but the values R5 replayed were dc's DML outputs with HostVM on.

- **Why the values move (Linux v6.12).** `get_meta_and_pte_attr()` takes `dpte_group_bytes` 512 with HostVM and 2048 without; `extract_rq_sizing_regs()` writes log2 - 6, so `DPTE_GROUP_SIZE`/`VM_GROUP_SIZE` go from 3 to 5 (`DCHUBP_REQ_SIZE_CONFIG` 0x033d1b40 to 0x055d1b40). `CalculatePrefetchSchedule()` multiplies the VM and row fetch bytes by `HostVMInefficiencyFactor` and adds `HostVMDynamicLevels` to the urgent latency only with HostVM; so the prefetch time, VSTARTUP (0x11 to 0xd), `DST_Y_PREFETCH` (0x37 to 0x13), `DST_Y_PER_VM_VBLANK` (0xb to 2), the flip and nominal parameters, the TTU and the watermarks all change.
- **Status only, not DML:** `DCHUBBUB_ARB_HOSTVM_CNTL` (0x38 to 0x08 is `PRQ_GID_FREE_STATUS` and `DCHVM_RET_FIFO_FREE_STATUS`; `hubbub21_program_watermarks()` only sets the QoS threshold 0xf), `DCHVM_MEM_CTRL` (`HVM_GPUVMRET_POWER_STATUS`), CNVC update pending, OBUF power state.
- **Changed:** `scripts/dcn21-noiommu-values.py` puts the no-IOMMU state's value into every replay row of a DML output that differs between the two Linux states: 84 rows in `dcn21_plane_1080p60.h`, 14 in `dcn21_pipe_init_1080p60.h` (watermarks A-D, urgent bandwidth, request size, prefetch, VBLANK/FLIP/NOM parameters, delivery, TTU, `OTG1_OTG_VSTARTUP_PARAM` 0xd, `VERTICAL_INTERRUPT2_POSITION` 0x1d). Each row keeps the trace value in its comment. R5's own OTG timing already wrote VSTARTUP 0xd (the trace's first commit). Earlier writes of the watermarks in the trace get the final value too: the no-IOMMU intermediate values are only in a no-IOMMU trace.
- **Write order without an IOMMU.** In the code read (`dcn21_dchvm_init()`, `hubbub21_init_dchub()`, `hubbub21_program_watermarks()`, the DML), the only IOMMU-dependent register writes are in `dcn21_dchvm_init()`: `HOSTVM_INIT_REQ` is written either way, and the `DCHVM_RIOMMU_CTRL0` power and prefetch requests, `DCHVM_CLK_CTRL` and the prefetch wait run only when `RIOMMU_ACTIVE` answers. R5 already does exactly that (no rIOMMU, so it skips them). The DML changes values, not which registers the hardware sequencer writes or when. Not read: the rest of dc's sequence and where `pipe.src.hostvm` is set; that the state boot used the same surface in the frame buffer aperture (`HUBPREQ*_DCSURF_PRIMARY_SURFACE_ADDRESS` equal in both states) points to the same path. A no-IOMMU mmiotrace would give the exact intermediate watermarks and confirm the order; it is not needed for stick 70.
- **State diff, no-IOMMU Linux against R5's programmed state** (stick 69 boot 1 access log): 116 differ, each with a reason (`generated/hdmi-handover/round14-state/reasons-noiommu.txt`): 44 fixed (43 DML values, the static screen), 25 R5's own memory layout, 16 status bits in the values R5 writes, 11 HDMI packets (open, not the picture), 10 the panel and its clocks, 2 DDC by bit-bang, 2 R5's buffer, 2 `FLIP_CONTROL2` (Linux works with 0x40 and 0), 2 `LB_MEMORY_CTRL` (set by the hardware; R5's dump shows it), 1 `HOSTVM_CNTL` status, 1 the DPG squares. Linux without an IOMMU, run 1 against run 2: 16 differ (counters and status bits, the MPC output CSC switching between its A and B sets, and OTG0's vertical interrupt 0 enable).
- **Log diff again** (`scripts/dcn21-diff-linux.py`, every reason now in the script): 97 open of 1 104 differences (reads not counted): 11 fixed in this round's code (the log is from before), 28 HDMI audio and infoframe packets, 57 first-write order (DIG1 23, OTG1 20, FMT1 8, ODM1 3, OPP_PIPE1, PHYPLLB, VTG1; R5 runs dc's functions in order at the head start, Linux at dc init and in the commit; R5's dump shows whether the end state differs), 1 `DPCS+0x2946` (a PHY register whose instance the headers do not name).

### Stick 70 (`boot-next dcn14`)

| Boot | Settings | Picture: works | Picture: fails |
|---|---|---|---|
| 1 | `multi_screen`, `dcn_state_dump`, `dcn_access_log` | the desktop on HDMI | black; the two state files say why |
| 2 | the boot test with `dcn_state_dump` | squares, then the picture | the report and the states |
| 3 | `multi_screen`, `dcn_smu_pme_sleep`, `dcn_state_dump` | the desktop, the panel stays on | the guard stops the start; the panel stays on |

### Round 14c: stick 70, the DMCUB stream mask, a guard that ends the loop

Stick 70 boot 1 (`multi_screen`, state dump, access log): the SMU messages answered (deep sleep 11 sent; PME and deep sleep 10 not), then the state dump before the replay read 1713 registers in order and from `OTG1_OTG_STATUS_POSITION` (0x14228) on everything read all ones. The guard then tripped before the replay (HUBP0 all ones after 139 ms). Every later start did the same: nothing on the disk said the start had failed.

- **Not the dump's read.** The registers read last (OTG1 0x14200 to 0x14224) answered normally; Linux reads the same block; and the same death came without any dump: stick 67 within 10 s after its boot test, stick 68 boots 1 to 3 inside the 5 s wait before the replay, stick 69 boot 1 right after deep sleep 10. Stick 70 died about 2.2 s after the SMU messages.
- **Not the deep sleep value.** Linux v6.12 `CalculateDCFCLKDeepSleep()`: per plane 1.1 x swath width x bytes per pixel / 64 over the line delivery time, at least pixel clock / 16, the maximum over the planes, at least 8 MHz. For R5's panel on one pipe (138.8 MHz) that is 9.5 MHz, for Linux's split panel 8.7 MHz, for HDMI 9.3 MHz: 11 MHz covers R5's panel too.
- **What Linux does that R5 did not.** Between its deep sleep 11 (71.709 s) and its commit (72.596 s) Linux's trace has one write R5 never makes: `DMCUB_GPINT_DATAIN1` 0x10080003, GPINT command 8 `IDLE_OPT_NOTIFY_STREAM_MASK` with the pipes that carry a stream (0x3, then 0xb and 0xf in the next commits; dc's `dc_dmub_srv_notify_stream_mask()`), acked by the firmware clearing bit 28. R5 starts the DMCUB itself and never told it. Every start that died ran the DMCUB this way; no start with the DMCUB off (every boot 0) ever did; stick 69 saw the DMCUB and DIO still answer while the DCN core read all ones. One start with the DMCUB on survived (stick 68 boot 4, replay at once). This is the evidence, not a proof: boot-next dcn15 decides it.
- **Changed:**
  - the stream mask, as Linux sends it: 0x1 (the panel's pipe 0) as soon as the DMCUB runs, 0x7 (with HDMI pipes 1 and 2) at the start of the replay, 0x1 when the head stops; each ack in the report; `dcn_dmub_stream_mask false` leaves it out;
  - a guard trip writes the marker `failed guard-<step>` with the settings generation and keeps it: the next start with the same settings leaves DCN off, the panel keeps the firmware picture and the desktop comes up; the next boot-next step (new settings) tries again;
  - the state dump no longer runs before the replay (`dcn_state_dump_before true` brings it back); in the dump, the first slow all-ones read stops it, and every 64 reads the panel guard runs;
  - `dcn_plane_hold_ms` (off by default) holds stick 70's window, OTG1 on and the plane not yet, with the guard every 250 ms, for the bisect below.
- **The state dump before stick 70's death** (1713 registers, `generated/hdmi-handover/round14-state/state-diff-noiommu-vs-stick70-before.txt`): R5's DCCG, DCHUBBUB arbiter and DMU registers equal Linux's without an IOMMU, except the expected ones (DENTIST, DTO, R5's GART); the DSC domains 16 to 18 are powered in R5 (firmware) and gated under Linux; pipes 1/2 are gated before the replay, as in Linux's dc init.

### Stick 71 (`boot-next dcn15`)

| Boot | Settings | Works | Fails |
|---|---|---|---|
| 1 | `multi_screen`, the stream mask, state dump after the replay, access log | the desktop on HDMI or black, the panel stays on | the guard trips; the next start leaves DCN off |
| 2 | boot 1 + `dcn_plane_hold_ms 10000` | the panel survives the 10 s | the guard trips: the mask is not the cause |
| 3 | boot 2 without the stream mask | the guard trips (stick 70's case) | the panel survives: the time window was not the cause |

## DisplayPort over USB-C

Status 29 Nov 2026: written, opt-in, not run on the 5625U. Branch `claude/displayport-usbc`, stacked on the HDMI branch (PR #4712).

The 5625U has two DisplayPort outputs on its USB-C ports (`DP-1`, `DP-2` under Linux, round 3), next to `HDMI-A-1`. The DP path reuses the HDMI head's pipe part (OTG, OPP, FMT, DPG colour squares; `dcn21_head.h`) and adds what is DP's own, in new files: `dcn21_aux.cpp` (AUX), `dcn21_dp.cpp` (detection, Alt Mode, training, stream, hotplug), `dcn21_dp_regs.h`, `dcn21_dp.h`. In the shared files: `dcn21_head.cpp` exports the pipe functions and takes the DP DTO for a DP head (`head.dp`); `dcn_display.cpp` calls the DP probe and start; `dcn_ops` has three new entries at the end.

### The switches (radeon_hd settings, all off)

| Setting | What runs | Writes |
|---|---|---|
| `dcn_dp_aux true` | HPD enable and filter, the Alt Mode state, AUX init, DPCD caps, source OUI, EDID over AUX | the HPD block of the DP connector, its AUX engine and DDC pad mode; on the sink the OUI and `DP_SET_POWER` |
| `dcn_dp_modeset true` | + DMUB start, link verify (training with fallback), the stream on a free OTG, DPG colour squares | + the PHY (VBIOS tables in the DMCUB), DIG and DP block of that connector, a free OTG/OPP, the DP DTO of that OTG |
| `dcn_dp_hpd_watch true` | + a thread that polls HPD every 100 ms: unplug turns the head off, plug probes and starts once more, a short pulse is handled as Linux does | as above |

Crash marker steps: `dp-probe`, `dp-head`, `dp-link-loss`, and inside them `head-<nn>-<step>` with `dp-phy-reset-wa`, `dp-verify`, `dp-fmt`, the shared `otg-clocks` to `otg-enable`, `dp-dig-connect`, `dp-encoder-setup`, `dp-train`, `dp-reconfigure`, `dp-enable-stream`, `dp-unblank`. A failure other than "no sink", "not supported", "busy" or "no DMUB" switches DCN off for the boot, as for HDMI. The eDP panel's DIG (the one with a front end) is refused, as for HDMI; the HDMI head and its DIG are not touched.

### The sequence, side by side with Linux (v6.12)

Detection (`dcn_dp_aux`):

| # | Linux | R5 (`dcn21_dp.cpp`, `dcn21_aux.cpp`) |
|---|---|---|
| 1 | `dcn21_link_encoder_create()`: AUX engine = DDC line - 1; HPD source from the VBIOS | the same, through `gpio_pin_lut` as step 1 |
| 2 | `dcn21_link_encoder_construct()`: `DP_IS_USB_C`, HBR2/HBR3 from the VBIOS encoder caps record (`bios_parser2.c`) | `encoder.capabilities` (`0x100` USB-C, `0x02` HBR2, `0x08` HBR3); 0 is read as "no record" (Linux then keeps HBR3) |
| 3 | `dcn10_link_encoder_enable_hpd()`, `link_hpd.c program_hpd_filter()` (DP: connect 80 ms, disconnect 0); connected is `DC_HPD_SENSE_DELAYED` (`hw_hpd.c get_value()` in interrupt mode) | the same; 100 ms wait when R5 had to enable HPD itself |
| 4 | `link_detection.c wait_for_entering_dp_alt_mode()`: `dcn20_link_encoder_is_in_alt_mode()` (`RDPCSTXn_RDPCSTX_PHY_CNTL6.DPALT_DISABLE == 0`), 400 x 500 us | the same |
| 5 | `enc2_hw_init()`: `AUX_DPHY_RX_CONTROL0`, `TX_CONTROL`, `RX_CONTROL1` from the VBIOS golden table (`dce_info` v4.4, version 1) or `0x103d1110`/`0x21c7a`; `dcn10_aux_initialize()` | the same; the boot logs which |
| 6 | `retrieve_link_cap()`: AUX timeout 3.2 ms; LTTPR caps not read on DCN 2.1 (`vbios_lttpr_aware` false); `wake_up_aux_channel()`; source OUI `00 00 1a` and device id; 30 ms; caps at `0x000` (3 tries); timeout 552 us; extended caps `0x2200`, `0x2210` | the same, in that order |
| 7 | EDID: DRM `drm_do_get_edid()` over `drm_dp_i2c_xfer()` (I2C over AUX, 16-byte pieces, MOT) | block 0 the same way; the extension count is logged |
| — | one AUX transaction: `dce_aux_transfer_raw()` (acquire: pad to AUX mode, engine enable + reset, SW request; submit; status; reply), retried by DRM (`drm_dp_dpcd_access()` 32 tries; `drm_dp_i2c_do_msg()` 7 plus I2C defers) | the same |

Start (`dcn_dp_modeset`):

| # | Linux | R5 |
|---|---|---|
| 8 | `verify_link_capability()` (destructive for an SST 8b/10b sink): `apply_usbc_combo_phy_reset_wa()` (true for DCN 2.1), `dp_verify_link_cap()` at the common limit of encoder and sink (USB-C not in DP4 mode: 2 lanes), fallback by `decide_fallback_link_setting()`, 2 attempts | the same |
| 9 | `decide_dp_link_settings()`: the lowest rate x lanes that carries the stream | the same (RGB 8 bpc) |
| 10 | `resource_map_clock_resources()`: a DP stream takes the DP DTO; `dce112_program_pix_clk()` sends SetPixelClock with `ATOM_DP_DTO`, DP mode, no resync | `dcn21_enable_stream_timing()` with `head.dp`: the same; checks `DP_DTO0_ENABLE` |
| 11 | `dce110_apply_single_controller_ctx_to_hw()`: FMT (DP gets the dynamic expansion), OTG timing, DPG, OTG on, VUPDATE, `dig_connect_to_otg` | the HDMI head's functions, unchanged |
| 12 | `link_set_dpms_on()`: `dcn10_link_encoder_setup(DP)` (`DIG_MODE 0`), `setup_dio_stream_attribute()` (stereo sync, MSA by `enc1_stream_encoder_dp_set_stream_attribute()`, SDP splitting) | the same |
| 13 | `enable_link_dp()`: source OUI, `perform_link_training_with_retries()` (4 tries, 50 ms more each time, `setup_stream_encoder()` first) | the same |
| 14 | `dp_enable_link_phy()`: `dcn21_link_encoder_acquire_phy()` (USB-C: `DPALT_DISABLE_ACK 0`, 40 us, check; `DP_REF_CLK_EN 1`), `enc1_configure_encoder()`, VBIOS transmitter enable (DP mode, symbol clock = rate x 27 MHz), `DP_SET_POWER D0` | the same; the table runs in the DMCUB |
| 15 | `dp_perform_link_training()`: exit training, channel coding 8b/10b, spread 0.5 %, lane count and enhanced framing (with `POST_LT_ADJ_REQ_GRANTED` below TPS4), rate; CR (TPS1, 5 tries at the same swing, 100 in all, interval from `0x00e`), EQ (TPS4, else TPS3, else TPS2; 6 tries); lane settings maximised over the lanes and sent as VBIOS `SETUP_VSEMPH` once per lane; exit; `dp_transition_to_video_idle()` (link loss check 5 ms later, or the post-LT adjust sequence) | the same |
| 16 | FEC ready and enable | not done (below) |
| 16b | `link_set_dpms_on()`: `link_enc->funcs->setup()` again after `enable_link()` ("workaround for the incorrect value being applied from transmitter control"); the OTG test pattern off | the setup again (`dig after training` line); R5 never turns the OTG test pattern on |
| 17 | `dcn20_enable_stream()`: `connect_dig_be_to_fe` again | the same |
| 18 | `enc2_stream_encoder_dp_unblank()`: M/N (`N 0x8000`), stream off, `DIG_START` pulse, steer FIFO reset, `DP_VID_STREAM_ENABLE` | the same |
| — | — | added: `chain` read-back lines and a final check (DTO, BE in DP mode with its FE, `DIG_ENABLE`, symbol clock, training complete, `DP_VID_STREAM_STATUS`, no DIO FIFO error, the sink's lane status) |

Hotplug (`dcn_dp_hpd_watch`): Linux gets the HPD and HPD-RX interrupts (`amdgpu_dm`). R5 polls `DC_HPD_INT_STATUS` every 100 ms and acks `DC_HPD_INT_ACK` and `DC_HPD_RX_INT_ACK`. Short pulse, as `dp_handle_hpd_rx_irq()`: the IRQ data from `0x200` (`0x2002` ESI from DPCD 1.4), an automated test request cleared, and on link loss (`dp_parse_link_loss_status()`, sink in D0) `dp_handle_link_loss()`: blank, PHY off, dpms on again at the same link. Long pulse: unplug turns the head off (`link_set_dpms_off()`: blank, PHY off, pipe off); plug probes again and starts once.

### DP Alt Mode on this chip

amdgpu does no Alt Mode negotiation on DCN 2.1: the USB-C side (the PD controller and its firmware, outside the GPU) muxes the lanes, and the display block reads the result in `RDPCSTXn_RDPCSTX_PHY_CNTL6`: `DPALT_DISABLE` (0 = in Alt Mode), `DPALT_DP4` (four lanes), plus `DPALT_DISABLE_ACK` and `DP_REF_CLK_EN`, which the driver sets. The DMUB command `TRANSMITTER_QUERY_DP_ALT` (`dmub_cmd.h`, 26) is used only from DCN 3.1 on (`dcn31_dio_link_encoder.c query_dp_alt_from_dmub()`); R5 says so in the log and reads the register, as Linux does on DCN 2.1.

### Deliberate differences

- **No FEC.** Linux makes FEC ready before training when the sink can (`dp_set_fec_ready()`) and turns it on after. FEC is needed only for DSC, which R5 does not have. A later step.
- **No MST, no DSC, no audio, no SDP.** SST, RGB 8 bpc, sRGB; Linux sends no VSC SDP for this case either.
- **DPG colour squares, no plane.** As HDMI step 2: no HUBP fetch, so no watermark or DISPCLK change. A buffer on DP is HDMI step 3 plus this head.
- **Polling, not the HPD interrupt.** The interrupt belongs in the kernel (`R5_DISPLAY_WAIT_HOTPLUG` below); until then the accelerant polls every 100 ms. `DC_HPD_RX_INT_STATUS` latches, so a short pulse between two polls is not lost.
- **Verify at start, not at detection.** Linux trains when it detects the sink; R5 does the same training when `dcn_dp_modeset` starts the head, because training powers the PHY.
- **One mode:** the EDID's first progressive timing the verified link carries.
- **The DCN lock in the watch.** Since round 10 app_server can start the HDMI head at any time (`R5_DISPLAY_SET_OUTPUT_MODE`), so the DP watch takes the DCN lock (`dcn_lock()`), then its own, before it uses the DMUB inbox, in the same order as the probe.
- **Not yet in the multi-screen list (round 10).** A DP monitor is not an `r5_display_outputs.h` output yet: that list's HPD poll and probe are the HDMI connector's (DDC bit-bang, which must not run on a DP pad), and app_server needs a plane buffer, which the DP head does not have yet (DPG only). The next step: per-type calls in `dcn_output_*` (`read_hpd` and probe through `dcn21_dp.cpp` for DP), a plane on the DP head, and the connector name `DP-n`.

### Reference trace

The Nov 2026 trace had both DP ports empty: it shows the AUX init, no DP link. The next Linux boot runs `scripts/hw-trace/capture-dp.sh` (on the stick as `dp.sh` next to `trace.sh`) with a monitor on USB-C. The mmiotrace of amdgpu's load then holds the AUX, DPCD, EDID, training and stream writes; `drm.debug 0x106` logs every AUX transaction and the training; the DPCD, `link_settings`, `phy_settings` and the PHY Alt Mode register are saved; one unplug and plug logs the hotplug. The write-by-write diff against R5 follows that capture (`docs/HARDWARE-BRINGUP.md`).

### Expected lines

Boot 1 (`dcn_dp_aux`, a monitor on USB-C):

```
radeon_hd: dcn dp: connector N DP encoder 0x.. enum . -> dig D, caps 0x01.. (usb-c 1), i2c 0x.. -> aux A, hpd pin 0x.. -> HPDh; TRANSMITTER_QUERY_DP_ALT is DCN 3.1+, ...
radeon_hd: dcn dp: connector N hpdh status 0x........ sense 1; usb-c 1 alt mode 1 (cntl6 0x........ dp4 0|1)
radeon_hd: dcn dp: vbios dce_info 4.x (... bytes)
radeon_hd: dcn dp: auxA init (vbios golden table|enc2_hw_init defaults): ...
radeon_hd: dcn dp: connector N dpcd 1.x max HBRn x4 tps3 . tps4 . ...
radeon_hd: dcn dp: connector N edid over aux: n extension block(s)
radeon_hd: dcn dp: connector N connected yes (aux n transactions, 0 failed)
```

Boot 2 (`dcn_dp_modeset`): the lines above, then `link limit`, `phyD on HBRn x4: No error`, `training HBRn x4: success (vs . pe ., tps.)`, `verified link`, `dp dtoO: rate 0x...1. ...`, `otgO control ... frames a -> b in 100 ms`, `chain after training`, `unblank: m ... n 32768`, `chain ok: ...`, `head on: ...`, and colour squares on the monitor.

Boot 3 (`dcn_dp_hpd_watch`): after an unplug `connector N hpd low (unplugged)` and `head off: unplugged`; after the plug `hpd high (plugged)`, the probe lines and `start after plug: No error`.

## Kernel interface

The modeset stays in the accelerant, as for DCE: it owns the VBIOS parse and the atom interpreter, and the Haiku accelerant hooks are the API app_server uses. The kernel gets only what needs interrupts or must outlive app_server. These are new, additive calls in `radeon_hd`, MIT, vendor-neutral in shape (a head number, a buffer handle, a fence), not a port of `amdgpu_dm`:

| Call | Step | What |
|---|---|---|
| `R5_DISPLAY_GET_HEADS` | 3 | number of connectors, type, HPD state, cached EDID (128 bytes plus extensions) |
| `R5_DISPLAY_WAIT_HOTPLUG` | 3 | blocks until an HPD interrupt, returns which head changed |
| `R5_DISPLAY_FLIP` | 4 | head, scanout buffer handle, fence; the kernel writes the HUBP address at vblank |
| `R5_DISPLAY_WAIT_VBLANK` | 4 | head, returns the vblank count and time |

A call that shipped does not change. Step 1 needs none of these: it runs in the accelerant and only logs. Intel (step I0 in `GPU-ARCHITECTURE.md`) would answer the same calls from its own driver.

## Licensing

Checked 27 Nov 2026 on Linux `v6.12`: every file named in this document carries the AMD MIT (X11) permission notice ("Permission is hereby granted, free of charge...") and no GPL text. The files read for step 1:

- `drivers/gpu/drm/amd/include/renoir_ip_offset.h` (Copyright 2019 AMD)
- `drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_2_1_0_offset.h`, `dcn_2_1_0_sh_mask.h` (2019 AMD)
- `drivers/gpu/drm/amd/include/atomfirmware.h` (AMD)
- `drivers/gpu/drm/amd/display/dc/bios/bios_parser2.c` (2012-15 AMD)
- `drivers/gpu/drm/amd/display/dc/gpio/dcn21/hw_translate_dcn21.c`, `hw_factory_dcn21.c` (2018, 2013-15 AMD)
- `drivers/gpu/drm/amd/display/dc/gpio/hw_gpio.c`, `hw_ddc.c`, `hw_hpd.c`, `hpd_regs.h`, `ddc_regs.h` (2012-16 AMD)
- `drivers/gpu/drm/amd/display/dc/dce/dce_i2c_hw.c`, `dce_i2c_hw.h` (2018 AMD)
- `drivers/gpu/drm/amd/display/dc/resource/dcn21/dcn21_resource.c` (2018 AMD)
- `drivers/gpu/drm/amd/display/dc/link/link_detection.c` (2022 AMD)

Read for step 2, all MIT, all under `drivers/gpu/drm/amd/display/dc/`: `hwss/dcn20/dcn20_hwseq.c`, `hwss/dcn21/dcn21_init.c`, `hwss/dce110/dce110_hwseq.c`, `hwss/dcn10/dcn10_hwseq.c`, `optc/dcn10/dcn10_optc.c`, `optc/dcn20/dcn20_optc.c`, `opp/dcn10/dcn10_opp.c`, `opp/dcn20/dcn20_opp.c`, `mpc/dcn20/dcn20_mpc.c`, `dccg/dcn21/dcn21_dccg.c`, `dce/dce_clock_source.c`, `bios/command_table2.c`, `bios/dce112/command_table_helper2_dce112.c`, `dio/dcn10/dcn10_stream_encoder.c`, `dio/dcn10/dcn10_link_encoder.c`, `link/link_dpms.c`, `link/hwss/link_hwss_dio.c`, `link/link_factory.c`, `core/dc_resource.c`, `inc/hw/hw_shared.h`.

Also checked for steps 3 and 4: `amdgpu_dm/amdgpu_dm.c`, `dmub/src/dmub_srv.c`, `clk_mgr/dcn21/rn_clk_mgr.c`, `rn_clk_mgr_vbios_smu.c`, `optc/dcn20/dcn20_optc.c`, `hubp/dcn21/dcn21_hubp.c`, `dccg/dcn20/dcn20_dccg.c`, `dcn21/dcn21_link_encoder.c`: all MIT.

Read for DisplayPort (29 Nov 2026), all AMD MIT under `drivers/gpu/drm/amd/`: `display/dc/dce/dce_aux.c`, `dce_aux.h`, `dce_clock_source.c`; `display/dc/dcn21/dcn21_link_encoder.c`; `display/dc/dio/dcn10/dcn10_link_encoder.c`, `dcn10_stream_encoder.c`, `dio/dcn20/dcn20_link_encoder.c`, `dcn20_stream_encoder.c`, `dio/dcn31/dcn31_dio_link_encoder.c`; `display/dc/link/link_detection.c`, `link_dpms.c`, `link_factory.c`, `hwss/link_hwss_dio.c`, `protocols/link_dp_training.c`, `link_dp_training_8b_10b.c` and `.h`, `link_dp_capability.c`, `link_dp_phy.c`, `link_dp_irq_handler.c`, `link_hpd.c`, `link_ddc.h`; `display/dc/gpio/hw_ddc.c`, `hw_hpd.c`, `ddc_regs.h`, `gpio/dcn21/hw_factory_dcn21.c`; `display/dc/bios/bios_parser2.c`, `command_table2.c`; `display/dc/resource/dcn21/dcn21_resource.c`; `display/dc/dc_dp_types.h`, `display/include/dal_types.h`, `link_service_types.h`, `i2caux_interface.h`; `display/dmub/inc/dmub_cmd.h`; `display/amdgpu_dm/amdgpu_dm_mst_types.c`; `include/asic_reg/dpcs/dpcs_2_1_0_offset.h`, `dpcs_2_1_0_sh_mask.h`. And `drivers/gpu/drm/display/drm_dp_helper.c` and `include/drm/display/drm_dp.h` (DRM, Copyright 2009 Keith Packard, a permissive notice: "Permission to use, copy, modify, distribute, and sell this software"), read for the AUX retry rule and the DPCD addresses only.

R5 writes its own code from these and cites them; it does not paste them. MIT-to-MIT would allow copying, but the R5 code is much smaller than DC and has its own structure. The register offsets are facts taken from the headers. The DMCUB firmware is not used; if a later step needs it, it is a firmware blob under AMD's firmware licence (`LICENSE.amdgpu` in linux-firmware), checked in `docs/LICENSING.md` like the GFX blobs.

## Test rules for this track

- QEMU has no DCN. A QEMU boot only shows that nothing else broke.
- Every step needs one 5625U boot with an HDMI monitor attached, and its syslog lines recorded in `CHANGELOG.md`. A step without that boot is "written", not "tested".
- Each step stays opt-in on the 5625U until its boot passes, and becomes the default only by the owner's decision, as in "From opt-in to default" in `GPU-ARCHITECTURE.md`.
