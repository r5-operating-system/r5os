<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# Why 46 of 508 draw-compare cases differ on Intel (ANV)

Desk research, 20 Dec 2026, for #5628. Nothing here is built or tested. No code changed.

## In plain words

On the Intel test laptop, the p6 check fails at `compare set on ANV: every case within the M12 tolerance (draw-compare 462/508 ok)`. The same 46 drawings fail on every stick, with byte-identical numbers. Almost all of them belong to groups that also fail without Intel: on Lavapipe (the software GPU) and on Skia without a GPU (455/508, worse than Intel's 462). So the main reason the check fails is not that Intel draws wrong. The check asks Intel for 508 out of 508, and no device has ever reached that. The AMD check never asked for it. For 5 of the 46 cases we do not know yet whether they also fail elsewhere.

## 1. The logs

**The folder from the brief has no compare lines.** `R5OS-g12/generated/boot-5625u-79/p6/x1h/` (checks.txt, g5, g5.txt, numbers.txt, syslog.txt, settings) is the `x1h` scenario (HWP, thermal, Godot G5, touch, m13-measure). `checks.txt` has no compare line, and neither `syslog.txt` nor `g5.txt` contains `draw-compare`. That boot did not run the compare set. Its own FAIL is `touch: no '06cb:cd8c at 0x2c: N handlers'`.

**The compare lines are in the `bootx1a` folders.** `check` (`m12_scenario()` in `distro/graphics/boot/check`) writes `r5-draw-compare`'s full output to `compare-anv.txt`:

| Boot | File | Result |
|---|---|---|
| boot-5625u-69 | `p6/bootx1a/compare-anv.txt`, `p6/bootx1a-2/compare-anv.txt` | 462/508 |
| boot-5625u-70 | `p6/bootx1a/compare-anv.txt` | 462/508 |
| boot-5625u-71 | `p6/bootx1a/compare-anv.txt` | 462/508 |
| `R5OS/generated/x1-freeze/stick2,3,5`, `boot-x1-p7x` | `compare-anv.txt` | 462/508 |

The FAIL lines of boot 69 and boot 71 are byte-identical (`diff` of the `FAIL` lines: no difference). So the result is deterministic. It is not a race, a hang or a timeout. No case printed `gpu failed`.

**What is logged per case:** name, `max` (largest channel difference, 0 to 255), `share` (percent of the box with a difference above the class threshold), `class`, `inner` (differences on pixels whose 3×3 neighbours are equal in Painter's image), `edge` (the edge rule of part 5 in px, 99 = position check failed). Text cases add a `metrics` line (pen after `DrawString()`, ink box). Not logged: the images themselves, which pixel differs, or the Painter and Skia values of that pixel. `r5-draw-compare --dump` would write both images (`/boot/home/draw-compare/<n>-painter.pam`, `<n>-gpu.pam`), but `check` does not call it.

### The 46 failing cases (boot-5625u-71, identical on 69 and 70)

| Case | Class | max | share | inner | edge px | Group |
|---|---|---|---|---|---|---|
| `stroke-shape-pen1/opaque` | A2 | 182 | 9.6% | 0 | 99.00 | 1 thick/curved strokes |
| `stroke-roundrect-pen3/opaque` | A1 | 216 | 13.9% | 0 | 99.00 | 1 |
| `stroke-roundrect-pen3/clear` | A1 | 255 | 13.9% | 2 | 0.00 | 1 |
| `pattern-mixed-ellipse/opaque` | A1 | 186 | 2.0% | 0 | 0.27 | 2 pattern edges |
| `pattern-mixed-line/opaque` | A1 | 186 | 2.8% | 0 | 0.33 | 2 |
| `pattern-custom-ellipse/opaque` | A1 | 186 | 1.7% | 0 | 0.48 | 2 |
| `pattern-custom-line/opaque` | A1 | 186 | 1.9% | 0 | 0.66 | 2 |
| `transform-rotate30-bitmap/opaque` | B2 | 121 | 5.9% | 0 | 0.00 | 3 rotated/sheared bitmaps |
| `transform-rotate30-bitmap/clear` | B2 | 255 | 6.3% | 0 | 0.00 | 3 |
| `transform-shear-bitmap/opaque` | B2 | 120 | 4.0% | 0 | 0.00 | 3 |
| `transform-shear-bitmap/clear` | B2 | 255 | 3.8% | 0 | 0.00 | 3 |
| `bitmap-rgb32-x2-bilinear/opaque` | B2 | 255 | 0.0% | 0 | 0.00 | 4 scaled bitmaps, bilinear |
| `bitmap-rgb32-x2-bilinear/clear` | B2 | 255 | 0.1% | 4 | 0.00 | 4 |
| `bitmap-rgb32-x0.7-bilinear/opaque` | B2 | 255 | 0.2% | 0 | 0.00 | 4 |
| `bitmap-rgba32-x2-bilinear/opaque` | B2 | 191 | 0.1% | 0 | 0.00 | 4 |
| `bitmap-rgba32-x2-bilinear/clear` | B2 | 155 | 0.1% | 3 | 0.00 | 4 |
| `bitmap-rgba32-x0.7-bilinear/opaque` | B2 | 8 | 0.2% | 0 | 0.00 | 4 |
| `bitmap-rgba32-x0.7-bilinear/clear` | B2 | 247 | 0.2% | 0 | 0.00 | 4 |
| `bitmap-cmap8-x2-bilinear/opaque` | B2 | 255 | 0.0% | 0 | 0.00 | 4 |
| `bitmap-cmap8-x2-bilinear/clear` | B2 | 255 | 0.1% | 2 | 0.00 | 4 |
| `bitmap-cmap8-x0.7-bilinear/clear` | B2 | 255 | 0.2% | 0 | 0.00 | 4 |
| `bitmap-rgb16-x2-bilinear/clear` | B2 | 255 | 0.1% | 3 | 0.00 | 4 |
| `bitmap-rgb16-x0.7-bilinear/clear` | B2 | 255 | 0.2% | 0 | 0.00 | 4 |
| `bitmap-gray8-x2-bilinear/clear` | B2 | 255 | 0.1% | 3 | 0.00 | 4 |
| `bitmap-gray8-x0.7-bilinear/clear` | B2 | 255 | 0.2% | 0 | 0.00 | 4 |
| `bitmap-rgb32-unscaled/clear` | E | 255 | 3.1% | 0 | 0.00 | 5 B_RGB32 transparent colour on clear |
| `bitmap-rgb32-x2-nearest/clear` | B1 | 255 | 3.6% | 0 | 0.00 | 5 |
| `bitmap-rgb32-x0.7-nearest/clear` | B1 | 255 | 3.9% | 0 | 0.00 | 5 |
| `text-plain-9-aliased/opaque` | T | 216 | 6.4% | 15 | 99.00 | 6 aliased text |
| `text-plain-9-aliased/clear` | T | 255 | 6.4% | 15 | 0.00 | 6 |
| `text-plain-12-aliased/opaque` | T | 216 | 0.8% | 0 | 2.00 | 6 |
| `text-plain-24-aliased/opaque` | T | 216 | 0.5% | 0 | 8.00 | 6 |
| `text-plain-72-aliased/opaque` | T | 216 | 0.2% | 0 | 8.00 | 6 |
| `text-bold-9-aliased/opaque` | T | 216 | 1.4% | 0 | 1.00 | 6 |
| `text-bold-24-aliased/opaque` | T | 216 | 0.4% | 0 | 8.00 | 6 |
| `text-bold-72-aliased/opaque` | T | 216 | 0.2% | 0 | 22.00 | 6 |
| `text-fixed-9-aliased/opaque` | T | 216 | 1.5% | 6 | 99.00 | 6 |
| `text-fixed-9-aliased/clear` | T | 255 | 1.5% | 6 | 0.00 | 6 |
| `text-fixed-12-aliased/opaque` | T | 216 | 0.5% | 0 | 3.00 | 6 |
| `text-fixed-24-aliased/opaque` | T | 216 | 0.5% | 0 | 13.00 | 6 |
| `text-fixed-72-aliased/opaque` | T | 216 | 0.2% | 0 | 11.00 | 6 |
| `text-plain-72-subpixel/clear` | T | 255 | 49.7% | 8491 | 0.00 | 7 subpixel text on clear |
| `text-bold-72-subpixel/clear` | T | 255 | 52.4% | 6411 | 0.00 | 7 |
| `text-fixed-72-subpixel/clear` | T | 255 | 66.3% | 9454 | 0.00 | 7 |
| `mode-blend-text/opaque` | T | 6 | 0.0% | 0 | 99.00 | 8 text in a drawing mode; metrics FAIL, ink box 6 px |
| `mode-alpha-text/clear` | T | 255 | 1.5% | 0 | 0.00 | 8; metrics FAIL, ink box 7 px |

The file has 48 `FAIL` lines: 46 cases plus 2 `metrics FAIL` lines for the two group 8 cases. All other text cases print `metrics ok`, including every aliased case: there the pen after the string and the ink box are equal, and only the glyph pixels differ.

## 2. How draw-compare works

- **Tool:** `distro/graphics/src/bin/r5-draw-compare/r5-draw-compare.cpp` records each operation into a `BPicture` and sends it with `AS_R5_DRAW_COMPARE`. Every operation runs on two backgrounds: `opaque` (`0xffd8d8d8`) and `clear` (`0x00785028`, alpha 0). The last line is `draw-compare <passed>/<total> ok`.
- **Compare:** `distro/app_server/skia/DrawCompare.cpp`. app_server plays the picture into **Painter** (AGG, CPU, the reference) and into **Skia on the GPU** (Graphite on the device app_server draws with, ANV here). The difference is Skia against Painter, not ANV against RADV. On a clear background both images are compared premultiplied.
- **The tolerance (M12, decision 6):** `docs/APP-SERVER-GPU-DRAWING.md`, part 5, with the edge rule of 15 and 16 Nov 2026. In code (`DrawCompare.cpp`, lines 499-593):
  - every class: `inner == 0` (a fill or stroke body never changes colour);
  - E: `max == 0`;
  - A1, A2, G: edge rule `edge <= 0.2 px`, and 99 (position) fails;
  - T: `edge <= 0.35 px`, pen equal, ink box `<= 1 px`; the share threshold is 16 instead of 1;
  - B1: share `<= 1 %` and every Skia pixel has a matching Painter pixel within 1 px;
  - B2: `max <= 4` and share `<= 5 %`, with no edge rule (part 5: "Bitmaps (E, B1, B2) keep the rules above, strictly").
- **The ANV gate:** `m12_scenario()` in `distro/graphics/boot/check` passes only when passed equals total (`"${got% *}" = "${got#* }"`), so 508/508. The AMD path (`m12_measure()`) only checks that the set ran (`have 'draw-compare [0-9]+/[0-9]+ ok'`) and prints the line as INFO. **AMD was never held to 508/508.**

### What other devices scored (CHANGELOG.md and docs/changelog/)

| Device | Set | Score | Source | FAILs named |
|---|---|---|---|---|
| Lavapipe (QEMU) | 490 | 458 → 459 | `docs/changelog/2026-W46.md:37`, `2026-W47.md:2890, 2989` | aliased text, 72-point subpixel text on clear, rotated, scaled and sheared bitmaps, pattern edges, two 3-pixel strokes, clip-region inner diff 1 |
| Lavapipe, `gpu_lavapipe_msaa 1` | 490 | 458 | `2026-W47.md:2624` | new: `stroke-roundrect-pen3/clear`, `stroke-shape-pen1/opaque`; one fewer: `stroke-shape-pen3/opaque` |
| Lavapipe (QEMU), skia-direct | 508 | not printed | `2026-W49.md:608` | thick strokes, custom-pattern edges, text, bilinear and transformed bitmaps "as in the earlier baselines" |
| Skia raster (CPU, no GPU) | 508 | 455, four boots | `CHANGELOG.md:4701` | thick strokes, pattern edges, text, bilinear and transformed bitmaps; "0 new" |
| **RADV (5625U)** | 508 | **not yet known** | none found | no `compare-classic.txt` or other per-case RADV output in `R5OS/generated`, `R5OS-g12/generated`, the other `R5OS-*` checkouts or `Desktop\Logs` |
| **ANV (X1)** | 508 | **462** | this document | 46 cases above |

How M12 was judged on other devices: "the same FAIL lines each time, so 0 new" (`CHANGELOG.md:4701`). That is a baseline rule, not 508/508.

## 3. The groups, the likely causes, and the verdict

Facts from Mesa 26.3.2 (read-only, `~/r5os/mesa-build/mesa-26.3.2` and `~/k14tree/mesa-26.3.2` in WSL):
- `anv_physical_device.c:1696-1698`: `subPixelPrecisionBits = 8`, `subTexelPrecisionBits = 8`, `mipmapPrecisionBits = 8`; `:1751` `standardSampleLocations = true`; `:2226` `lineSubPixelPrecisionBits = 4`.
- `radv_physical_device.c:1881-1882`: 8 and 8; `:1928` `standardSampleLocations = true`; `:2074` `lineSubPixelPrecisionBits = 4`.
- `lvp_device.c:1056`: `subTexelPrecisionBits = 8`; `:1102` `standardSampleLocations = true`.

So ANV, RADV and Lavapipe report the same Vulkan standard 4× sample positions and the same subpixel and subtexel precision. A grep of `anv_shader_compile.c`, `anv_pipeline.c` and `brw_nir.c` found no `mediump` lowering, so fp16 precision in Skia's shaders is not a likely ANV-only cause (not proven: the whole Intel compiler was not read).

Skia draws curved shapes with 4× MSAA, with `fMinimumPathSizeForMSAA = 0`, so every path goes through MSAA (`SkiaGpu.cpp:1419-1425`, "Q3").

| # | Group | Cases | Seen elsewhere? | Likely cause (source) | Verdict |
|---|---|---|---|---|---|
| 1 | Thick and curved strokes | 3 | Yes: "two 3-pixel strokes" on Lavapipe (W46:37, W47:2989). The exact two ANV cases `stroke-roundrect-pen3/clear` and `stroke-shape-pen1/opaque` failed on Lavapipe once MSAA was turned off (W47:2624). | Edges with MSAA coverage (4 samples, so 5 levels) against AGG's exact cell area, close to the 0.2 px and position limits. Which of the borderline cases tips over depends on how the device rasterises. Sample positions are the same on all three drivers (Mesa above), so the exact ANV-only reason is **not yet known**. | **Tolerance or Skia path, not ANV-specific.** The set is borderline on every device. |
| 2 | Pattern edges | 4 | Yes: "pattern edges" on Lavapipe and raster (W46:37, W47:2989, CHANGELOG:4701). | A1 with an odd origin (`SetOrigin(3, 5)`): edge 0.27-0.66 px over the 0.2 limit, inner 0. The pattern on an anti-aliased edge goes through the R5 shader, not AGG's pattern span. Same on the CPU raster. | **Skia path or tolerance, not ANV.** |
| 3 | Rotated and sheared bitmaps | 4 | Yes: "rotated and sheared bitmaps" on Lavapipe and raster. | Class B2 has no edge rule (part 5), so the anti-aliased outer edge of a rotated bitmap is judged pixel by pixel against `max <= 4`, `share <= 5 %`. max 120 to 255 with inner 0 means the interior is equal and only the edge differs. | **Tolerance too tight (the class has no edge rule), not ANV.** |
| 4 | Scaled bitmaps, bilinear | 14 | Yes: "scaled bitmaps", "bilinear" on Lavapipe and raster. | share 0.0 to 0.2 % with max up to 255: a handful of pixels, at the bitmap's border (`SkTileMode::kDecal`, `SkiaPainter.cpp:3813-3815`) against Painter's own bilinear (`BitmapPainter`). The sampler precision is the same 8 bits on all three drivers. `inner 2-4` on clear: a few interior pixels too. | **Skia path at the border (and B2 has no edge rule), not ANV.** Whether ANV adds the `inner` pixels: **not yet known**, no RADV list. |
| 5 | B_RGB32 transparent colour on a clear background | 3 | **Not yet known.** The earlier lists name "scaled bitmaps" but not unscaled E or nearest. | The numbers match the test bitmap exactly. `make_bitmap()` writes `B_TRANSPARENT_MAGIC_RGBA32` on the 24 diagonal pixels of the B_RGB32 bitmap. Unscaled: 24 of 28×28 = 784 box pixels = 3.1 %. ×2 nearest: 96 of 52×52 = 3.6 %. ×0.7 nearest: about 17 of 21×21 = 3.9 %. All three pass on the opaque background. So the transparent-colour pixels differ fully on a clear background only. The conversion is CPU code (`_ConvertColorSpace()` copy in SkiaPainter, part 4 table), so the cause is likely in R5's code, not in the GPU. Which side is right: **not yet known** (needs `--dump`). | **Most likely an R5 Skia path difference, not ANV**, but not proven until RADV or Lavapipe output is compared. |
| 6 | Aliased text (`B_DISABLE_ANTIALIASING`) | 14 | Yes: "aliased text" on Lavapipe and raster. | Glyphs are rasterised on the CPU (Skia's FreeType scaler into the glyph atlas); the GPU only copies them. max 216 = 0xd8, a whole black glyph pixel against the d8 background: different hinting or snapping of one-bit glyphs between AGG and Skia. Pen and ink box are equal (`metrics ok`). | **Not ANV.** A Skia text-path difference. |
| 7 | 72-point subpixel text on a clear background | 3 | Yes: "72-point subpixel text on a clear background" on Lavapipe (W46:37). | LCD text on a transparent target: thousands of inner pixels differ. Painter writes coloured subpixel coverage; Skia's LCD path on a non-opaque surface works differently. | **Not ANV.** A known Skia path difference. |
| 8 | Text in `B_OP_BLEND` (opaque) and `B_OP_ALPHA` (clear) | 2 | **Not yet known.** Not named in the earlier lists. | `mode-blend-text/opaque` has max 6, so the colours are almost equal, but the ink box moves 6 px. The ink box (`ink_box_difference()`) takes pixels that moved at least half of the largest move from the background, and here the blue rectangle drawn before the text is that largest move. Text pixels near that half-way line flip with a difference of a few steps. A rounding difference in the blend (shader float against AGG's 8-bit) could be enough. `mode-alpha-text/clear`: max 255, share 1.5 %. | **Not yet known.** Possibly a weak metric (the ink box on a two-colour background) rather than a drawing fault. |

**Summary:** groups 1, 2, 3, 4, 6 and 7 (41 cases) have the same group failing on Lavapipe or the CPU raster, from the CHANGELOG. Groups 5 and 8 (5 cases) are not yet known. Nothing found points to ANV drawing wrong. The Mesa properties that could make Intel differ (sample positions, subpixel and subtexel precision, line precision) are the same as RADV's.

What this does not prove: the earlier lists name **groups**, not cases, and are on 490 or on raster. A case-by-case diff against RADV on the same build has never been made.

### Groups 5 and 8 explained (23 Dec 2026, from the code; no RADV list yet)

**Group 5 is R5's own Skia path, on every GPU.** Since 6 Dec 2026 (audit 2.2) `SkiaPainter::DrawBitmap()` imports a B_RGB32 bitmap drawn with `B_OP_COPY` onto an image with alpha as opaque (`opaqueCopy`), because its fourth byte is not alpha. Painter copies the bytes as they are. The transparent colour is `0x00777477`, with alpha 0, so on the clear background Painter's 24 diagonal pixels are invisible and Skia's are grey and opaque: a difference of 255 on exactly the pixels counted above. The older scores of 508 of 508 are from before that change. No driver is involved, so RADV must show the same three. The change was on purpose; the list could mark the three as `deliberate`, which is a choice for the owner.

**Group 8 is the measure.** Ink is "moved at least half as far as the largest move", and in both cases the text moves exactly half:

- `mode-blend-text/opaque`: the background is 216, the blue rectangle's red is 30, a move of 186. Red text blended on the background gives (216 + 30) / 2 = 123 in blue, a move of 93. That is half of 186, so one step less and the text is no ink any more: ink box 6 px and edge 99 at a largest difference of 6 steps.
- `mode-alpha-text/clear`: the rectangle has alpha 255 and the text alpha 128. 2 × 128 = 256 is ink, 2 × 127 = 254 is not.

A GPU may round one step differently, so RADV can fall on the other side of the line. If it does, the two are "only on ANV" without a drawing fault. The I8 stick's start 5 keeps both images (`--dump`).

## 4. Proposal for the next step

**Done (23 Dec 2026):** the I8 stick runs step A's RADV list on the AMD laptop first (`~/i8/compare-radv.txt`), and `check` judges ANV by it (`intel_compare_verdict()`). On a stick without that list it prints the count and leaves the verdict to the lead.

**Step A (recommended first): a baseline list, no X1 stick.** The lead runs `r5-draw-compare` on current `main`, in QEMU (Lavapipe, `gpu_debug true`, `gpu_draw true`), and on the next 5625U boot that is already planned (RADV). Keep the full output as `compare-lavapipe.txt` and `compare-radv.txt`. Then diff the FAIL names against the 46 above. That answers groups 5 and 8 and shows whether any ANV case is ANV-only.

**Step B: what the I7 gate asks. Decided (owner, 20 Dec 2026): option 1, no Intel-only FAILs.** Until the RADV list of step A exists, `check` cannot apply that rule, so the ANV compare line stays a FAIL. After step A the gate changes in `check` (`m12_scenario()`) and in `docs/design/INTEL-GPU-PLAN.md` (I7). The options were:
1. *(recommended)* The ANV gate asks the same as M12 did on the other devices: **no FAIL that RADV does not also have** (the baseline rule of `CHANGELOG.md:4701`). `check` then compares `compare-anv.txt` with a recorded RADV list. 508/508 stays the goal for all devices, through step C.
2. Keep 508/508 for ANV. I7 then waits for step C, and step C also has to make RADV, Lavapipe and the CPU raster pass 508/508.
3. Loosen the classes (an edge rule for B2, a different ink-box rule for text on a two-colour background). This changes decision 6 of `docs/APP-SERVER-GPU-DRAWING.md` for all devices.

**Step C (separate issues, for all devices): fix the shared FAILs in Skia's path.** Aliased text, subpixel text on clear, pattern edges, bitmap borders under bilinear and transforms, and the B_RGB32 transparent colour on clear. Each one is a SkiaPainter change that helps every device, not an Intel fix.

**Extra logging for the next X1 boot** (only if step A leaves an ANV-only case): in `m12_scenario()`, after the full run, `r5-draw-compare --dump --only <name>` for each ANV-only case, plus a copy of `/boot/home/draw-compare/*.pam` into the boot's log folder. `--only` takes one substring (`r5-draw-compare.cpp:685`), so one call per case. Also keep the compare output on every p6 scenario that runs it, not only `bootx1a`. The `x1h` folder of boot 79 had none.

## Sources

- Logs: `R5OS-g12/generated/boot-5625u-{69,70,71}/p6/bootx1a*/compare-anv.txt`, `check.txt`; `R5OS-g12/generated/boot-5625u-79/p6/x1h/*`.
- Code: `distro/app_server/skia/DrawCompare.cpp`, `distro/graphics/src/bin/r5-draw-compare/r5-draw-compare.cpp`, `distro/graphics/boot/check` (`m12_measure()`, `m12_scenario()`), `distro/app_server/skia/SkiaGpu.cpp:1419-1425`, `distro/app_server/skia/SkiaPainter.cpp:1753-1766, 3813-3815`.
- Docs: `docs/APP-SERVER-GPU-DRAWING.md` part 5 and part 7; `docs/design/INTEL-GPU-PLAN.md` I7.
- Changelog: `docs/changelog/2026-W46.md:17, 29, 37`; `2026-W47.md:2608, 2624, 2890, 2989`; `2026-W49.md:608`; `CHANGELOG.md:4701`.
- Mesa 26.3.2: `src/intel/vulkan/anv_physical_device.c`, `src/amd/vulkan/radv_physical_device.c`, `src/gallium/frontends/lavapipe/lvp_device.c`.
