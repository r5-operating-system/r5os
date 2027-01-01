# Icon perspective: one view for every icon

Research and design, 19 Dec 2026 (issue [#5699](https://github.com/r5-operating-system/r5os/issues/5699)). No icon was changed in this round; many were redrawn after it, from 20 Dec 2026 on (#5715, #5807 and others in `CHANGELOG.md`). Section 5 is a draft for `docs/ICONS.md`; the owner's choices of 19 Dec 2026 are below.

## Owner's choices (19 Dec 2026)

1. **Shadow:** Haiku's: cast on the floor, straight to the right, black at about 40 %. Not the 9 Nov drop shadow (2.6, 2.2) and not Writan's lower left (C1, C3).
2. **Size:** Haiku's: 56 to 64 of 64 wide, floor at 60 to 64. Not the 9 Nov size 50 and baseline 57 (C3).
3. **Check:** `icon-view` warns only for the first round, with an exception list; after that the outline and the shadow direction can fail a pull request (section 6).
4. **Icon designer:** both Icon-O-Matic extended (on R5) **and** a Windows app, because icons must also be made on Windows. The Windows app is a Python program (Tk) on the same core as the check: one HVIF reader and writer, one renderer, one table of rule numbers (section 7).

5. **Settings icon (C2):** the pebble stays as it is, but Settings gets an icon of its own: a new object drawn the Haiku way (floor axes, outline, shadow to the right) with Haiku's preferences wrench. Settings first, as the trial; the other R5 icons (Writan, Sendan, Aomi, Patience, Wi-Fi) wait until that one is liked. Sketches first, next to real Haiku icons at 16, 32 and 64 px; the owner picks; then the HVIF is written by a generator script, like the pebble's. The line in AGENTS.md ("The Settings application icon is that pebble with the preferences wrench") changes in the pull request that ships the new icon, with the owner's OK on the text.

This round changes no icon.

Files next to this page, in `docs/design/icon-perspective/`:

- `measure_icons.py`: the research tool (Python 3 and Pillow, a dry run on Windows; not part of the build). `py docs/design/icon-perspective/measure_icons.py measure` prints the tables of section 3, `... render` writes the pictures.
- `measurements.md`: its full output.
- `haiku-sample.png`, `r5-sample.png`, `beos-vs-haiku-query-volume.png`, `haiku-vs-r5-sizes.png`, `axes-*.png`: the renders.
- `icon-designer-mockup.html`: the mockup of section 7.

The renders come from `measure_icons.py`, an approximation of Haiku's `IconRenderer` (even-odd fill, no hinting, a simplified stroke). They are good enough to compare shapes and colours, not to judge single pixels.

## 1. Sources

| Source | What it says | Read |
|---|---|---|
| Haiku Icon Guidelines, https://www.haiku-os.org/development/icon-guidelines/ | Perspective, light, gradients, colours, shadows, outlines, highlights, overlays, detail, neutral icons | In full, 19 Dec 2026 |
| Haiku Interface Guidelines (HIG), chapter 7 "Branding", https://www.haiku-os.org/docs/HIG/ (source `index.xml`, `chapter7`) | One paragraph on program icons: two perspectives, flat and isometric, and a pointer to the Icon Guidelines | In full |
| Haiku's own icons: HVIF in `haiku/src/apps/*/*.rdef`, `haiku/src/kits/tracker/TrackerIcons.rdef` | 29 icons measured (section 3) | Decoded |
| Be Inc.'s own bitmaps: four 32x32 `'ICON'` resources in `haiku/src/kits/tracker/TrackerIcons.rdef` (query, volume, query template, symlink), "Copyright (c) 1991-2000, Be Incorporated", Open Tracker license | The only Be Inc. icon artwork in the tree with a licence that lets us show it | Decoded with the BeOS system palette (`haiku/headers/private/interface/Palette.h`) |
| Haiku's icon sizes: `B_LARGE_ICON` 32 and `B_MINI_ICON` 16 (`haiku/headers/os/storage/Mime.h`), HVIF made by Stephan Aßmus (https://www.haiku-os.org/news/2006-11-06_icon_facts, https://www.haiku-os.org/articles/2006-11-13_why_haiku_vector_icons_are_so_small) | BeOS had bitmap icons at two sizes in the 256-colour system palette; Haiku's vector icons replaced them | Read |
| R5: `docs/ICONS.md`, `docs/design/WRITAN.md` (App icon), `docs/design/MAIL.md` (decision 25), `docs/design/APPSOLUTELY.md`, `AGENTS.md` ("The pebble", "Settings window"), issue #5699 | R5's decisions so far | Read |
| Owner's links, for information only (19 Dec 2026): https://github.com/jcherven/BeOS-r5-Icons, https://motorcycl3.com/beos/ | The first is a mixed collection (BeOS R5, Zeta, Haiku, KDE, GNOME, Windows 95 and its curator's own work) with no licence file; the second is BeOS icons re-made in Blender, all rights reserved | Looked at; not used, not measured, nothing copied |

What I could not find:

- **No Be Inc. icon style guide.** The Be Book documents only the icon sizes and the colour space (`BMimeType::SetIcon()`, `BNodeInfo`, `B_CMAP8`). I found no Be User Interface Guidelines chapter on icon drawing and no interview with Be's icon artists. A Haiku forum post credits frog design and Scott Jenson for the early BeOS interface (https://discuss.haiku-os.org/t/haiku-icons-are-so-cute-who-designed-them/18854); it gives no source, so this page does not rely on it.
- **No original BeOS R5 icon set with a usable licence.** The four Tracker bitmaps above are the only Be Inc. icons we may show. They are enough to measure the BeOS axes, not the BeOS look as a whole.

## 2. What Haiku's guidelines say, point by point

The brief listed what an earlier reading gave. Each point checked against the page (paraphrased; the page is the source):

| Point from the earlier reading | On the page | Detail the earlier reading missed |
|---|---|---|
| Isometric base: floor edges 1 down per 2 right, and 1 up per 1 right | Yes. The edge where the left front side meets the floor drops one pixel per two to the right (26.57°); the right side's floor edge rises one pixel per pixel (45°) | Only the edges that start at the corner nearest to the viewer, on the floor, follow these angles strictly |
| Vertical lines straight | Yes. Real perspective would make the top wider; Haiku keeps verticals straight for crispness | |
| No strictly defined perspective | Yes. Other edges are tweaked a little for a more dramatic perspective than BeOS's pure isometric view; crispness first; design isometric first and add perspective last | "Don't exaggerate", keep it consistent within the icon |
| Main light neutral from the top left, faint warm ambient from the other side | Yes. The ambient light may be slightly coloured, for example warmer, and is not seen on surfaces the main light hits | |
| (not listed) Gradients | Faces towards the viewer lighter at the top; top faces lighter on the left; faces on the right darkest, darkest where they meet the lit faces. Gradient directions may be tweaked for contrast rather than follow one angle | |
| Never pure RGB, pastel light tones | Yes. No palette is defined. Clean colours are avoided except untoned greys; never pure red, green or blue; light ends desaturated and pastel; shade still saturated, warmer or colder | |
| Shadow straight to the right | Yes. A shadow is the silhouette projected from the light onto the floor, then seen in perspective; same direction in every icon, straight to the right; it does not widen with distance; leave room so it is not cut off at the right edge | Self-shadowing is encouraged; a shadow on the right side cast by the ambient light goes another way (Expander) |
| Black outline around the silhouette, 1 px at 32x32 | Yes. Use inner outlines sparingly; Haiku uses fewer than BeOS; a detail that should not be stressed gets a darker tone of its own colour instead of black (Folder, Workspaces) | |
| (not listed) Highlights | Gloss only on curved metal or glass, and only where the material carries the meaning | |
| (not listed) Overlays | Flat symbols, like labels, readable at 16x16; placed so that lines of similar angle do not merge | |
| (not listed) Detail and size | Optimise for 32x32; nothing that does not show at 32; hide details at small sizes with LOD | |

**Haiku's two documents disagree on the viewpoint.** HIG chapter 7 says isometric icons look down from a point above and to the *right*, with angled lines at about 30 degrees. The Icon Guidelines give 26.57° on the left and 45° on the right, which puts the viewer above and to the *left* of the front corner (the left face is the wide one). The measurements in section 3 side with the Icon Guidelines. Issue #5699 says "three-quarter view from the top left", which matches.

## 3. Measurements

29 Haiku icons (Tracker's app, file, folders, trash, query, volume, printer; Terminal, Mail, Expander, DiskProbe, DriveSetup, Installer, Magnify, MediaPlayer, Icon-O-Matic, HaikuDepot, DeskCalc, Devices, ActivityMonitor, CharacterMap, Pairs, StyledEdit, ShowImage, People, Screenshot, Workspaces) and 12 R5 icons. Tracker's Person icon did not parse in the tool and is left out. Full table: `icon-perspective/measurements.md`.

How each number is taken:

- **Edges**: every straight path segment of 4 units or more (of 64), after the shape's transformers and matrix. Angles in screen axes: +26.6° is one down per two right.
- **Light**: for every linear gradient whose ends differ by 24 or more in brightness, the direction in which it gets lighter.
- **Shadow**: shapes in a dark, partly transparent style. How far they reach past the opaque body on the left and right, and below its bottom, in units of 64.
- **Outline**: rendered at 32 px, the share of the silhouette's edge pixels that are dark (brightness under 80 of 255).

### Haiku

| Measure | Result |
|---|---|
| Oblique edges (by length) | **26 % at 1:2 down (+26.6°), 17 % at 1:1 up (−45°)**, 6 % at 1:2 up (−26.6°), 1 % at 1:1 down; 50 % at other angles |
| The two biggest peaks of all oblique edges (2° bins) | +26° (12 %) and −44° (10 %); next +24°, +20°, +22°, −30°, −42° |
| Vertical edges | 0 to 57 % of all straight edges, per icon |
| Light (172 linear gradients) | lighter towards the upper left 22 %, up 16 %, left 15 %, right 14 %, lower left 11 %, lower right 9 %, upper right 8 %, down 5 %. Top-left quarter (left, upper left, up): **53 %** |
| Shadow | **28 of 29 reach past the body on the right** (by 0 to 18 units) and start inside it on the left; 1 to 4 units below the body's bottom (the floor in perspective). Installer's shadow lies under the box (16 units in from both sides) |
| Shadow colour | Black, one solid style, alpha 84 to 146 of 255 (33 to 57 %), most 100 to 117 (about 40 to 45 %) |
| Outline at 32 px | **94 to 100 %** of the silhouette edge is dark, in all 29 |
| Pure RGB | 3 icons, each one small light: red (255, 0, 0) on DiskProbe and DriveSetup, green (0, 255, 0) on Workspaces |
| Size | Opaque width 39 to 63 of 64 (most 59 to 63); the lowest opaque pixel at 54 to 64 (most 62 to 64) |

Where Haiku's icons differ from the guideline:

1. **Half of the oblique edges follow neither floor axis.** That is the "tweaked" perspective, plus round and organic shapes (the dog, the popcorn, the mailbox lid). The two floor axes are still the clearest peaks.
2. **Sheets lying on the floor use the mirror axis.** The Tracker file, StyledEdit and Icon-O-Matic icons have most of their oblique length at −26.6° (1:2 up): a sheet turned on the floor, not a box. The guideline does not mention this.
3. **Gradients do not show one light direction.** Only half point to the top-left quarter. The guideline allows this (directions tweaked for contrast), so the light cannot be checked from gradient vectors alone.
4. **A few icons use pure red or green** for a tiny LED.
5. **Expander's and HaikuDepot's shadows end at the box's right edge** (−1 unit) because the open flaps reach further right than the shadow.

`axes-tracker-volume.png` and `axes-tracker-app.png` show the volume cabinet and the app blocks on the two floor axes (blue: 1:2 down, red: 1:1 up).

![The axes over Haiku and R5 icons](icon-perspective/axes-tracker-volume.png)

### BeOS (Be Inc.'s Tracker bitmaps)

| Icon | Dark silhouette edge at 32 px | Runs of the top edge, left to right |
|---|---|---|
| query | 77 % | 1,1,1, then 2,2,2,2,2,2,2,2,2,2,2, 1,2,1,1 |
| volume | 72 % | eleven runs of 1, then 2,2,2,2,2,2, 1,1, 2,2,2, 1 |
| query template | 76 % | 1,2, twelve runs of 1, 3, 2,2,2,2,2, 1,1,1 |
| symlink | 75 % | 1,1,1,1,4,2, eleven runs of 1, 2,2,2,2,1,2 |

A run of 2 is a 1:2 edge, a run of 1 a 45° edge: BeOS's pixel edges use the same two axes. The outline is a 1 px dark line; the corners of a bitmap make the measured share lower than a vector icon's. `beos-vs-haiku-query-volume.png` shows the BeOS bitmaps (enlarged without smoothing) next to Haiku's vector query and volume.

![BeOS and Haiku query and volume](icon-perspective/beos-vs-haiku-query-volume.png)

### R5's own icons

| Icon | Edges on the floor axes | Light | Shadow | Outline | Notes |
|---|---|---|---|---|---|
| Settings (pebble + wrench) | the wrench only | – | none | 0 % | AGENTS.md: the pebble has no outline and no shadow |
| Pebble | no straight edges | – | none | 0 % | |
| Writan | 0 %: the tile's edges run at −4 to −8° and +82 to +86° | from below | under the tile, 2 units right, 3 below; the bar's shadow to its lower left | 0 % | A tile seen nearly from the front, tilted, not on the floor axes |
| Sendan | 6 % | – | as Writan | 0 % | Same tile |
| Writan DOCX document | 30 % at 1:1 up, 26 % at 1:2 up | from the upper right | right | 100 % | Haiku's PDF sheet; passes like Haiku's |
| Aomi | no straight edges | upper left | none | 1 % | A flat, pebble-like globe |
| Doubles | 18 % at 1:2 down | mixed | none | 70 % | |
| Memory | same as Haiku's Pairs | | right | 100 % | Same artwork as Pairs |
| Patience | none | | 1 unit right | 0 % | Two flat cards |
| Device Manager | same as Haiku's Devices | | right | 94 % | Haiku's Devices icon |
| Wi-Fi | flat arcs | upper left | 1 unit | 35 % | |
| MIDI Monitor | 72 % at 1:2 down | | right | 100 % | Haiku-like |

`r5-sample.png` and `haiku-sample.png` show both sets at 96 px; `haiku-vs-r5-sizes.png` shows Terminal, DiskProbe and the preferences folder next to Settings, Writan and Sendan at 16, 32 and 64 px.

![Haiku icons](icon-perspective/haiku-sample.png)
![R5 icons](icon-perspective/r5-sample.png)
![Haiku and R5 at 16, 32 and 64 px](icon-perspective/haiku-vs-r5-sizes.png)

### HVIF Store (hvif-store.art), an outside collection

Added at the owner's request (19 Dec 2026). https://hvif-store.art/ is a public collection of HVIF icons with a search, an upload form and a download per icon (HVIF, SVG, Icon-O-Matic source). Read on 19 Dec 2026:

- **No terms of use, no robots.txt** (404), no bulk archive. The site links Haiku's Icon Guidelines and hvif-tools. Each icon carries its own licence, chosen by the person who uploaded it from a fixed list (MIT, CC-BY-3.0, CC-BY-NC-SA-4.0, CC-BY-SA-3.0, CC-BY-SA-4.0, DSL, Freeware, GPL-2, GPL-3, LGPL-2.1). The site does not verify it.
- **1292 icons.** Licences: MIT 1148, DSL (Design Science License, a copyleft licence for art) 139, GPL-2 4, LGPL-2.1 1.
- **Authors** (as entered, by count): zuMi 452, Haiku, Inc. 426 (copies of Haiku's own icons), 3dEyes 145, Matthew McClintock 139 (all DSL), Meanwhile 57, Arti 50, humdinger 12, daniel3663 2, and one each by DigitalBox, Wassim (LGPL-2.1), EXL, JureLc (GPL-2), AmirHossein Shams (GPL-2), Justin Stressman and "Lazarus Project" (GPL-2). Two icons have no author (Kchmviewer MIT, KMines GPL-2): those stay out.
- **What was fetched:** the list of all icons (one request to the site's own `api.php`), then 37 MIT application icons, one copy each, through the site's own download button (`download.php`), 1.5 s apart: 10 by zuMi, 8 by 3dEyes, 8 by Meanwhile, 8 by Arti, 3 by humdinger. They were measured outside the tree and are **not committed**; no render of them is in this pull request. `measure_icons.py outside <folder> <list>` repeats the measurement on any such sample.

| Measure | 37 HVIF Store icons | Haiku (29, above) |
|---|---|---|
| Oblique edges at 1:1 up / 1:2 down | 17 % / 14 % (peaks −44° and +26°) | 17 % / 26 % |
| Other angles | 58 % (Arti's 8 icons have no straight edge at all: fruit, animals, logos) | 50 % |
| Shadow to the right | 35 of 37 (Vim and Gnash have none) | 28 of 29 |
| Outline at 32 px, 90 % or more | 34 of 37 (Wine by Arti 83 %, FotoWall 82 %, Beacon 68 %) | 29 of 29 |
| Linear gradients lighter to the left or upper left | 62 % | 37 % (53 % for the whole top-left quarter) |

So the collection follows Haiku's view, shadow and outline about as closely as Haiku's own icons. Most of it is drawn the same way.

**Licence and trademark notes.** The licence is what the uploader chose; a later check per icon must still look at the source (an upload titled Firefox, Telegram, Vim, Wine or RetroArch is the artwork of a trademarked logo, and MIT on the drawing does not cover the trademark). The DSL icons are copyleft: if one is ever used, changes to it stay DSL. GPL icons follow the GPL rules in `docs/LICENSING.md`.

**How R5 could take MIT icons later** (the owner's decision; nothing is taken in this round):

1. One folder, `distro/artwork/hvif-store/`, one `.hvif` per icon, unchanged bytes, named after the store's id (`1316-chipass.hvif`).
2. A table `distro/artwork/hvif-store/SOURCES.tsv`: store id, title, author, licence, the `hvif_hash` the store gives, the date. A check compares the hash, so an icon is never changed silently (a changed icon gets a new line).
3. `THIRD_PARTY_NOTICES.md` gets one entry per author ("HVIF Store icons by zuMi, MIT"), with the MIT text in `LICENSES/`, as for Haiku's icons (`distro/icons/HAIKU_ICON_NOTICE.txt`).
4. Only MIT (and, with the owner's OK per icon, CC-BY), only with an author, and no trademarked logos; DSL, GPL, NC and "Freeware" stay out.
5. Each icon passes the `icon-view` check of section 6 before it is used, like R5's own.

## 4. Conflicts with R5's decisions so far

| # | R5 decision | Haiku guideline and measurement | Conflict |
|---|---|---|---|
| C1 | Writan icon (`docs/design/WRITAN.md`, owner 4 Dec 2026) and Sendan icon (`docs/design/MAIL.md` decision 25): a tile in perspective, its shadow to the lower left, no black outline | Floor axes 26.6° / 45°, cast shadow straight to the right, black outline | All three: view, shadow direction, outline. The measured tile shadow lies under and slightly right of the tile; "lower left" holds for the bar's shadow on the tile |
| C2 | The pebble and the Settings icon (AGENTS.md "The pebble", owner 9 Dec 2026): no gloss, no shadow, no outline; the Settings icon is the pebble with the wrench | Outline and cast shadow on every icon | #5699 asks for a Settings icon that looks like Haiku's. **Decided 19 Dec 2026:** the pebble stays; Settings gets a new Haiku-style object with the wrench (Owner's choices, 5) |
| C3 | The 9 Nov 2026 icon rule (in `docs/design/APPSOLUTELY.md`; the trial scripts in `generated/icons-r5/trial` are outside git and not on this machine): drop each icon's own shadow, one size (50 of 64) and baseline (57), one thin outline `#1b1b1b`, one cast shadow offset (2.6, 2.2) at about 26 % | A shadow projected on the floor, straight to the right, alpha about 40 %; outline black, 1 px at 32 (2 units of 64); Haiku icons fill 59 to 63 of 64 and reach down to 62 to 64 | The 9 Nov drop shadow goes to the lower right; Haiku's runs along the floor to the right. A size of 50 and a baseline of 57 shrink Haiku icons by about a fifth. The 9 Nov rule was never applied to the shipped icons |
| C4 | Issue #5699: "three-quarter view from the top left" | Icon Guidelines: viewer above and left of the front corner. HIG chapter 7: "above and to the right", about 30° | No conflict with the Icon Guidelines; Haiku's HIG contradicts them. This draft follows the Icon Guidelines and the measurements |
| C5 | Aomi, Patience, Wi-Fi, Doubles: flat or partly outlined | Outline 94 to 100 % in Haiku | These icons are not on the rule; listed for a later round, not changed now |
| C6 | Line glyphs, tray symbols, level icons (`docs/ICONS.md`): flat, one colour | Overlays flat too | No conflict: the rule below covers program, document, folder and device icons, not glyphs |

## 5. Draft rule for `docs/ICONS.md`

> ## The icon view (draft, 19 Dec 2026)
>
> R5's program, document, folder and device icons are drawn as Haiku draws them (Haiku Icon Guidelines). Line glyphs, tray symbols, level icons and badges are flat and are not covered. The pebble keeps its own rule ("The pebble"). Everything is measured on HVIF's 64-unit grid.
>
> 1. **View.** Seen from above and to the left of the object's front corner. Edges on the floor from that corner: to the left 1 unit up per 2 units (26.57°), to the right 1 unit up per 1 unit (45°). Vertical edges are exactly vertical. Other edges may lean up to 8° more for perspective, the same way within one icon. A sheet lying on the floor uses the same two axes (either way round).
> 2. **Light.** Main light neutral from the upper left; a faint, slightly warm light from the right. Faces towards the viewer are lighter at the top, top faces lighter on the left, right-hand faces darkest, darkest where they meet a lit face.
> 3. **Shadow.** The silhouette cast on the floor, straight to the right, not wider further away. One shape, black at 35 to 50 % (alpha 90 to 128). It may reach the right edge of the 64 grid but is not cut off.
> 4. **Outline.** Black (each channel 40 or less) around the whole silhouette: 2 units wide on the 64 grid, 1 px at 32. Inner lines only where parts overlap; a detail that should not stand out gets a darker tone of its own colour.
> 5. **Colour.** No colour with one channel at 255 and the others at 0. Greys untoned. Light ends pastel, shade still saturated. R5's accent and pebble colours may be the main colour.
> 6. **Size.** Detail for 32 px; check at 16 and 64 px. Use LOD to drop small parts at 16. The object fills 56 to 64 of 64 in width and stands on a floor at 60 to 64.
> 7. **Gloss.** Only on curved glass or metal.
> 8. **Exceptions.** Only by the owner, with a line here (now: the pebble and the Settings icon, AGENTS.md).

The numbers in 3 and 6 are what Haiku's icons measure (section 3), not the 9 Nov trial (C3): the owner's choice of 19 Dec 2026.

## 6. Checking a pull request

### What can be measured reliably

Dry run on the 29 Haiku icons and 12 R5 icons above:

| Check | How | Haiku result | Reliable? |
|---|---|---|---|
| Outline | Render at 32 px, share of dark silhouette-edge pixels | 94 to 100 % | **Yes.** A line at 90 % passes all 29; it catches Writan, Sendan, Aomi, Patience (0 to 1 %), Wi-Fi (35 %), Doubles (70 %) |
| Shadow direction | Dark, partly transparent shapes; overhang right against left | 28 of 29 to the right, 1 under | **Yes** for "not to the left". Writan and Sendan measure "under, slightly right"; the bar shadow on the tile is not a floor shadow, so a check must look only at shapes that reach below the body |
| Shadow colour | Style colour and alpha | black, 33 to 57 % | Yes |
| Pure RGB | Style colours | 3 small LEDs | Yes, but Haiku itself would fail: a warning, or only above a share of the area |
| Floor axes present | Share of oblique edge length within 4° of +26.6° or −45° (or the mirror for sheets) | 2 to 72 % per icon | **Only as a warning.** Round objects have none (Magnify 9 %, MediaPlayer 4 %) |
| Size and floor | Opaque bounding box at 64 | 39 to 63 wide | Warning |

### What cannot be measured reliably

- **Light direction.** Only 53 % of Haiku's own gradients get lighter towards the top-left quarter, because the guideline lets designers tweak gradients for contrast. A check would fail good Haiku icons.
- **"Tweaked" perspective, curves and character.** Half of Haiku's oblique edges are on neither axis; whether they look right is a judgement.
- **Whether a shape is a floor, a wall or a sheet.** The tool sees paths, not objects.

### Proposal

A check `icon-view` in `scripts/check-pr-policy.py` for every added or changed HVIF (`.hvif` file, or a `VICN` / `vector_icon` resource in an `.rdef`) under `distro/`:

- **Fails** when the outline is under 90 % at 32 px, or a cast shadow reaches further left than right; unless the icon is on the exception list in `docs/ICONS.md`.
- **Warns** for pure RGB over 2 % of the area, no edges on the floor axes, a shadow lighter than 30 % or darker than 60 %, and a size outside the numbers of rule 6.
- Prints the measured numbers, so a reviewer sees them in the log.

`check-pr-policy.py` runs in the policy workflow with only the Python standard library (`.github/workflows/policy-checks.yml` installs nothing; `compile-check.yml` installs Pillow 13.0.0). Two ways:

- **(a)** The outline is measured on the vector instead of pixels: the outermost dark shape must cover the outline of the union of all opaque shapes. Standard library only, but harder to get right (curves, strokes, contours).
- **(b)** The policy workflow installs Pillow 13.0.0, the version already pinned in `compile-check.yml`, and the check renders at 32 px as the dry run did.

Recommended: (b). The pixel measure is the one tested here, and the pin already exists.

The check reads the same HVIF parser as `measure_icons.py`. The 64-unit numbers of the rule live in one table in the check; `docs/ICONS.md` names them.

## 7. The icon designer

The tool is for drawing an icon in this view: a grid on the floor axes, snapping to them, a box and a cylinder to start from, Haiku's light gradients and the shadow in one click, and the rule check while you draw.

### Three ways

| | A. Icon-O-Matic, extended | B. A separate R5 app | C. A script generator (like `generate-r5-artwork.py`) |
|---|---|---|---|
| What it is | Haiku's own vector icon editor, of which R5 already keeps a copy in `distro/rest/src/apps/icon-o-matic` | A new program with its own canvas | Python that writes HVIF from a description (boxes, cylinders, colours) |
| Draws free shapes | Yes, already | Would have to be written | No; only what the script knows |
| Saves HVIF, rdef, SVG, PNG | Yes, already | Would reuse Icon-O-Matic's exporters | Yes, its own writer (as the pebble generator) |
| Learning | Haiku's icon artists know it | New | For developers only |
| Fits "look before you build" | Yes: the nearest Haiku program | No: duplicates Icon-O-Matic | Fits repeatable artwork (the pebble, document labels), not drawing |
| Work | Grid, snap, two primitives, a light menu, a check panel | Everything | Primitives and a format |

**Owner's choice (19 Dec 2026): A and a Windows app.** Recommended was A alone. Icon-O-Matic already has the canvas, paths, styles with gradients, transformers (including perspective), LOD, the 16/32/64 snap grid and the exporters. What is missing is small and fits its existing menus. B would be a second Icon-O-Matic. C stays the way for generated artwork (the pebble, document labels, folder badges) and can call the same check.

### The Windows app

Icon-O-Matic runs only on R5 and Haiku. For Windows, a Python program with a Tk window (owner, 19 Dec 2026), built on the same core as the `icon-view` check:

| Piece | Existing code | Missing |
|---|---|---|
| HVIF reader | `measure_icons.py` `parse()`; the writers in `scripts/generate-user-folder-icons.py`, `generate-writan-icons.py` | One shared module (reader and writer) instead of a copy per script |
| Renderer | `measure_icons.py` `render()` (Pillow) | Strokes and contours as Haiku draws them; non-zero fill |
| Rule check | `measure_icons.py` measures | The thresholds of `docs/ICONS.md` in one table, used by the check, this app and (as numbers copied in C++) the Icon-O-Matic panel |
| Canvas, floor-axes grid, snap, box, cylinder, light presets, outline, shadow | – | The Tk window, the same items as the Icon-O-Matic menus |
| Open and save | – | `.hvif`, rdef `VICN` resource, PNG at 16/32/64; opens what Icon-O-Matic exports |

It runs with Windows Python and Pillow, like `scripts/write-stick.py`, and in WSL. It does not replace Icon-O-Matic: an icon drawn in one opens in the other, as HVIF.

### Inventory (A)

Step 1, the drawing tools (Floor axes snap and grid, Add box, Add cylinder, Light, Add outline, Add shadow), is in `distro/rest/src/apps/icon-o-matic/FloorTools.{h,cpp}` (owner, 20 Dec 2026). Shift already selects points in Icon-O-Matic, so the axis snap needs no key in Floor axes mode. The Check panel is step 2.

Step 2, the Check panel, is `IconCheck.{h,cpp}` (the measurements) and `gui/CheckView.{h,cpp}` (the panel) there (owner, 22 Dec 2026: right of the canvas, on and off in the Settings menu, a size warning under 56, advice only). The rule of section 5 is now in `docs/ICONS.md`, "The icon view", with the panel's numbers. Three numbers differ from section 6, after measuring again on the 29 Haiku icons and R5's 21: the size is the longest side instead of the width (17 of the 21 and 7 of the 29 are narrower than 56, but every Haiku icon is at least 59 on its longest side); a shadow that reaches past the object on neither side is not "to the left" (Aomi, Appsolutely); and the floor axes warn under 5 %. The `icon-view` check of pull requests is not built.

| Piece | Existing class or code | Missing |
|---|---|---|
| Canvas, zoom, the icon at 16/32/64 beside it | `CanvasView`, `IconView` (Icon-O-Matic) | – |
| Square snap grid 64/32/16 | `CanvasView::FilterMouse()`, `_DrawInto()` "grid", menu "Snap to grid" (`MainWindow`) | A fourth mode **Floor axes**: the lattice spanned by (2, 1) and (1, −1) units, drawn as two families of lines plus verticals |
| Drawing a line on an axis | `PathManipulator` (adds points); Shift constrains nothing today | With Floor axes on, Shift keeps the new segment on the nearest of 26.57°, 45°, 90°, 0° |
| Rect and circle paths | `PathListView` "Add rect", "Add circle" | **Add box** (three faces: left, right, top, as three paths) and **Add cylinder** (an ellipse on the floor axes plus side), sized by drag on the lattice |
| Styles and gradients | `Style`, `Gradient`, `StyleView`, `GradientControl` | **Light** presets per face: front (lighter at the top), top (lighter on the left), right (darkest at the lit edge), from one base colour |
| Outline | Shapes with `StrokeTransformer`, `ContourTransformer` (`TransformerListView` "Contour", "Stroke") | **Add outline**: one black contour shape under all, 2 units |
| Shadow | `ShapeListView` "Add with path & style"; `AffineTransformer` | **Add shadow**: the silhouette projected to the right on the floor, black at 40 %, placed first |
| Perspective after isometric | `PerspectiveTransformer`, `PerspectiveBox` | – (the guideline's last step) |
| Reference picture | `ShapeListView` "Add reference image" (`ReferenceImage`) | – (a Haiku icon to draw beside) |
| LOD per shape | Shape properties min/max LOD | – |
| Rule check | None in Icon-O-Matic. `measure_icons.py` in Python | A **Check** panel: outline, shadow, colours, axes and size, with the numbers of `docs/ICONS.md`. In C++ inside Icon-O-Matic; the CI check stays Python. One table of numbers in each, both pointing to `docs/ICONS.md` |
| Save | `FlatIconExporter`, `RDefExporter`, `SourceExporter` | – |

No new library call is needed: the check runs inside Icon-O-Matic. If a second program ever needs it, it moves to `libr5icons.so` as an `r5_` call (`docs/LIBR5.md`).

The mockup is `icon-perspective/icon-designer-mockup.html`: Icon-O-Matic's window with the Floor axes grid, the Shape menu's new items and the Check panel.

### Steps if the owner says go

1. The rule in `docs/ICONS.md` (section 5, with the owner's choices).
2. The `icon-view` check in `check-pr-policy.py`, warn-only for the first round, with the exception list.
3. The shared Python core (HVIF reader and writer, renderer, rule table), used by the check.
4. Icon-O-Matic: Floor axes grid and snap, Shift on the axes.
5. Icon-O-Matic: Add box, Add cylinder, Light presets, Add outline, Add shadow.
6. Icon-O-Matic: Check panel.
7. The Windows app on the shared core.
8. Later, by the owner's choice: the R5 icons of section 3 that do not pass (#5699).

## 8. Settings icon: first sketches

The owner's choice 5: a new object drawn the Haiku way, with the wrench. Three sketches by `icon-perspective/settings_sketches.py` (Pillow; the real icon will be HVIF from a generator). All three stand on the floor axes (front face 36 right and 18 up from the front corner, side 8 by 8), have a black outline of 2 units, a black shadow at 40 % straight to the right, and Haiku's preferences wrench (the last two shapes of Tracker's `R_PrefsDirIcon`, as the Settings icon has now). Haiku puts the wrench at the lower left, so the controls sit to its right.

- **A, console:** a thin upright panel with three sliders (orange, green, blue knobs).
- **B, desk:** a low mixing desk on the floor with three sliders on its top.
- **C, dials:** the upright panel with two dials and a switch.

![Settings sketches next to Haiku icons at 16, 32 and 64 px](icon-perspective/settings-sketches.png)
![The three sketches at 128 px](icon-perspective/settings-sketches-128.png)

The owner liked none of the three (19 Dec 2026) and pointed at Apple's gear. Other systems: macOS, iOS, Windows 10 and 11, Android and ChromeOS all show a gear for Settings (from memory; GNOME and KDE not checked); Haiku and BeOS have no single Settings program, only the Preferences folder with the wrench. Apple's drawing is not copied; a gear as a symbol is common to all of them.

**Round 2: six gears** (`icon-perspective/gear_sketches.py`, owner: "experiment until it fits"). Each gear is drawn in its own plane and mapped onto the floor axes; its rim is extruded and every side shaded by how much it faces the light from the upper left; the shadow is the gear's outline cast on the floor straight to the right.

1. One gear standing upright, grey metal with a hub.
2. Two gears in mesh, a big grey one and a small orange one.
3. A gear lying on the floor, with Haiku's wrench.
4. An upright gear with the wrench beside it.
5. An upright gear in the pebble's colours (blue to yellow).
6. For comparison, not the Haiku way: a flat gear on a rounded grey tile, front on, no outline.

![Six gears next to Haiku icons at 16, 32, 64 and 128 px](icon-perspective/settings-gears.png)
![The same at 64 px on a dark background](icon-perspective/settings-gears-dark.png)

The owner's direction (19 Dec 2026): sketch 1, one upright gear; these rounds only choose a direction, nothing is final.

**Round 3: twelve variants of sketch 1** (`icon-perspective/gear_variants.py`), each at 96 px with 16, 32 and 48 px under it, next to Haiku icons: a the base (10 teeth), b 12 fine teeth, c 8 coarse teeth, d round teeth, e pointed teeth, f five spokes, g thick, h dark steel, i brass, j R5 blue, k facing right, l spokes in blue.

![Twelve gear variants next to Haiku icons](icon-perspective/settings-gears-round3.png)
![The same at 64 px on a dark background](icon-perspective/settings-gears-round3-dark.png)

**Round 3b: variant a in DiskProbe's colours** (owner, 19 Dec 2026; `gear_variants.py diskprobe`). The colours are read from DiskProbe's own HVIF (`haiku/src/apps/diskprobe/DiskProbe.rdef`): untoned greys, body `#ffffff` to `#d3d3d3`, dark side `#474747` to `#a5a0a0`, lighter side `#7d7d7d` to `#d4d4d4`, lens `#dcf4ff` to `#6094aa`. a1 uses the body and the dark side, a2 the lighter side, a3 adds a hub in the lens colour.

![Variant a in DiskProbe's colours](icon-perspective/settings-gears-diskprobe.png)
![The same on a dark background](icon-perspective/settings-gears-diskprobe-dark.png)

All fifteen variants (a to l, a1 to a3), each directly next to DiskProbe at 64, 32 and 16 px, as two icons stand side by side in Tracker or the Deskbar (`gear_variants.py pairs`):

![Every variant next to DiskProbe](icon-perspective/settings-gears-pairs.png)
![The same on a dark background](icon-perspective/settings-gears-pairs-dark.png)

The owner's short list (19 Dec 2026): the grey variants and R5 blue, in one row with DiskProbe at 128, 64, 32 and 16 px (`gear_variants.lineup()`):

![Grey variants and R5 blue next to DiskProbe](icon-perspective/settings-gears-lineup.png)
![The same on a dark background](icon-perspective/settings-gears-lineup-dark.png)

**Round 4** (owner's pick, 19 Dec 2026: a1, h and j; `gear_variants.round4()`). Each colour in four shapes (base, 8 coarse teeth, thick, five spokes), and the base of each among real Haiku program icons at 32 and 16 px, as in a menu or a Tracker window.

![a1, h and j in four shapes](icon-perspective/settings-gears-round4.png)
![The same on a dark background](icon-perspective/settings-gears-round4-dark.png)
![Among Haiku programs](icon-perspective/settings-gears-context.png)
![Among Haiku programs, dark](icon-perspective/settings-gears-context-dark.png)

**Decided so far (owner, 19 Dec 2026):** the shape is the base gear of round 3 (variant a: 10 square teeth, a hub with a bore, upright on the floor axes, thickness 9 of 64); the other shapes of round 4 are not needed. Three colours stay in the running: **a1** (DiskProbe's greys), **h** (dark steel) and **j** (R5 blue). Which one becomes the icon is still open.

10 against 8 teeth for a1, h and j at 64, 32, 24 and 16 px (`gear_variants.teeth_compare()`), and the 16 and 24 px rows enlarged without smoothing. With 8 teeth the gaps between the teeth stay open at 16 px; with 10 they close up into a ragged ring. Judged by eye on these Pillow renders, not on Haiku's renderer.

![10 and 8 teeth](icon-perspective/settings-gears-teeth.png)
![16 px (top, x6) and 24 px (bottom, x4)](icon-perspective/settings-gears-teeth-zoom.png)

**Decided (owner, 19 Dec 2026): 8 teeth.** The gear is the base shape of variant a with 8 square teeth (round 3's c: root radius 18.5, outer 25, tooth top 0.45), upright on the floor axes, thickness 9 of 64, outline and floor shadow as the rule says. Colour still open: a1, h or j.

The three colours with 8 teeth in the Deskbar menu (`gear_variants.deskbar_menu()`): a QEMU screenshot of the menu (round of 19 Dec, `generated/dm6/q3-after-settings.png`, not committed) with the Settings icon replaced at its own spots, 32 px in the pinned row and 20 px under Recent. A paste on a screenshot, not a build.

![The Deskbar menu with the pebble, a1, h and j](icon-perspective/settings-gears-deskbar.png)

**Chosen (owner, 19 Dec 2026): j, R5 blue, 8 teeth, without the wrench.** This changes a fixed line of `AGENTS.md` ("The Settings application icon is that pebble with the preferences wrench"); the pull request that ships the icon changes that line and `docs/ICONS.md` with the owner's OK on the wording. **Home gets the gear too (owner, 19 Dec 2026; picture B below)**, which changes a second fixed line of `AGENTS.md` ("Home uses the R5 wave pebble"); the same pull request changes it, with the owner's OK on the wording. About R5 keeps the pebble.

The gear in a screenshot of the Settings window with the Deskbar menu open (`gear_variants.settings_window()`, screenshot `generated/deskbar-menu-home-dark.png` of 18 Dec, not committed). A: only the application icon changes (the Deskbar row); Home keeps the pebble. B: Home's title icon and list row get the gear too.

![A: application icon only](icon-perspective/settings-gear-window-a.png)
![B: Home too](icon-perspective/settings-gear-window-b.png)

**Outline too heavy in rounds 3 and 4 (owner noticed, 19 Dec 2026).** Measured as the first dark run from the outside, per row (`gear_variants.py`, `OUTLINE`): the 29 Haiku icons average 3.3 px at 64, 1.7 px at 32 and 1.3 px at 16; the gear with a 2.0-unit band had 3.9 and 2.0. Two causes: the band was set to 2 units, and the sketch rounded the band to whole sketch pixels, so 1.5 and 2.0 came out the same at 32. The band is now worked out on a four times finer grid, and the gear uses 1.5 units: 2.9, 1.7 and 1.1 px. The Deskbar menu and Settings window pictures above are made again with it; the round 3 and 4 sheets keep the old outline. The rule in §5 ("1 px at 32") stays; this is a fix to the sketch, not to the rule. In the HVIF the outline is a contour or stroke that Haiku's renderer draws, so it gets checked again there.

![Old (2.0) and new (1.5) outline between Haiku icons](icon-perspective/settings-gear-outline.png)

**Outline cut off at the top (owner noticed, 19 Dec 2026).** The top tooth ran to y = 0 of the 64 grid, so the outer half of the outline fell outside the icon and was cut. 7 of the 29 Haiku icons also reach y = 0, but with their outline whole. The gear is now a little smaller and lower: centre (26, 35), radii 23 and 17, thickness 8.5 (`chosen_kw()`); the opaque part runs from y = 3 to 61. The shadow still reaches the right edge, as on 19 of the 29 Haiku icons.

![The chosen gear next to DiskProbe, and enlarged x4 at 64 px](icon-perspective/settings-gear-chosen.png)

**Teeth at the upper left ran into the side walls (owner noticed, 19 Dec 2026).** Where the front face of a tooth meets the walls of the teeth behind it there was no line, so the teeth on the left and top blurred into the walls. The front face now has a dark edge (`RIM`, 0.75 units, the wall's dark colour at 60 %), as Haiku icons edge a face. 1.0 doubled the weight along the bottom, where the edge meets the black outline.

![No edge, 0.75 and 1.0](icon-perspective/settings-gear-rim.png)

**Owner's choice: no edge (0), the most Haiku-like.** `RIM` is 0 again; the edge is kept in the script as an option only.

**Shadow checked against Haiku (owner asked, 19 Dec 2026).** Measured on the 29 Haiku icons with the same shadow test as §3 (dark, partly transparent shapes): all are one flat black, alpha 84 to 146; they reach a median 5 units past the object on the right (at most 18, Pairs), about 2 below it, and never past x = 64. The gear's shadow was right in colour (black, flat, alpha 104), direction (straight right, on the floor) and strength, but too long: 15 units past the gear, running to x = 68 and cut off at the icon's edge, and it did not reach below the gear. It now uses reach 0.3 and floor 63: it ends at x = 61, 8 units past the gear and 1.6 below it. The Deskbar menu and Settings window pictures are made again with it.

**Size (owner, 19 Dec 2026: the gear looked small next to other icons).** Opaque part at 64 px: the gear was 48 x 58 with 1873 pixels; the 29 Haiku icons have a median of 59 x 60 and 2220 pixels (Haiku range 39 to 63 wide), so it was about 16 % smaller. The height was already close to the grid, so three options (`gear_variants.size_compare()`): A as it was; B the same perspective scaled up, 50 x 61, 2112 pixels; C the face turned 20 % further toward the viewer, 56 x 61, 2290 pixels. C keeps the two floor-axis directions but stretches the face along the left axis, so the gear is no longer a true circle in that projection. **The owner chose B.** The gear stays a little narrower than most Haiku icons; that is its shape standing upright, not its size.

![Size options A, B and C between Haiku icons](icon-perspective/settings-gear-size.png)

## 9. Found on the way

- Haiku's `FlatIconImporter::_ReadTransformer()` reads an affine transformer's six numbers as 4-byte floats (`buffer.Read(value)`), while `FlatIconExporter` writes them as 3-byte floats (`write_float_24`). An HVIF with an affine transformer would then be read wrongly. Not tried on R5 yet.
- `measure_icons.py` fails on Tracker's Person icon ("shape type"); not looked into.

## 10. Writan icon (from 20 Dec 2026)

The owner asked for the same design session for Writan, with its earlier decision (4 Dec 2026, `docs/design/WRITAN.md`, "App icon": a white tile nearly face on, one bar in the pebble colours, shadow to the lower left, no outline) to be made again by the rules of this document (conflict C1). Only the program icon: Writan's document icons are Haiku's PDF sheet and already pass (section 3).

![Writan and Sendan now, next to StyledEdit, Mail, the gear and DiskProbe](icon-perspective/writan-now.png)

**Round 1: six directions** (`icon-perspective/writan_sketches.py`), all on the floor axes, light from the upper left, outline 1.5 units, shadow on the floor to the right: A a sheet lying on the floor with text lines and the R5 bar; B a sheet standing upright with the bar; C a sheet with a fountain pen lying on it; D a fountain-pen nib, standing, R5 blue; E a typewriter with a sheet in it; F a stack of sheets. **The owner chose C.**

![Round 1](icon-perspective/writan-round1.png)

**Round 2: C as large as StyledEdit.** The owner saw C as smaller than StyledEdit's sheet. Measured at 64 px (opaque part): C 54 x 39 with 1248 pixels, StyledEdit 63 x 60 with 1989. A sheet flat on the floor stays low. Three versions: C1 the sheet as wide as the icon allows, the pen flat on it (59 x 44, 1565); C2 a thick writing pad with the pen raised, as StyledEdit's pencil (56 x 59, 1595); C3 a thin sheet with the pen raised (57 x 57, 1520). C2 and C3 are as tall as StyledEdit but still fill less, because the pen is thin. Next: the owner picks one.

![Round 2, next to StyledEdit and Mail](icon-perspective/writan-round2.png)
![Round 2 on a dark background](icon-perspective/writan-round2-dark.png)

**Round 3: as StyledEdit does it.** The owner saw three differences with StyledEdit. Measured on StyledEdit's HVIF: its text lines run at +45 degrees, along the right floor axis (round 2 ran them along the left axis); its pencil has a black outline of its own, a black shape under it (round 2's pen lay inside the sheet's silhouette and got none); its sheet is nearly square, 55 x 44 px (round 2's was 36 x 28 units). Round 3 fixes all three: lines along the right axis, the pen at 45 degrees on a black shape 1.5 units larger, a square sheet. At 64 px: C1 54 x 50 (1386 pixels), C2 56 x 53 (1511), C3 59 x 50 (1393). Next: the owner picks one.

![Round 3, next to StyledEdit](icon-perspective/writan-round3.png)
![Round 3 on a dark background](icon-perspective/writan-round3-dark.png)

**Round 4: C2 chosen; shadow and pen outline.** The owner chose C2 and asked for the shadow to be right and for the pen to have an outline. Shadow: round 3 drew the pen's shadow as a streak from the nib to the right, floating beside the pad. StyledEdit (shape 0 of its HVIF) has one flat shadow on the floor, drawn under everything; of the pencil only the part beyond the sheets shows, a small patch under its end. Now the pen is a line in space, from the nib on the pad to its end 8 units higher, and both ends are cast on the floor like every other point. Outline: round 3 grew the black shape under the pen outward from its middle, which left the long sides almost bare; now it is grown 1.5 units on every side, as StyledEdit's pencil.

![Round 4, next to round 3 and StyledEdit](icon-perspective/writan-round4.png)
![Round 4 on a dark background](icon-perspective/writan-round4-dark.png)

**Round 5: one line width, pen at 45 degrees.** The owner saw the pen's line thicker where the pen sticks out past the pad. Two causes: there the icon's outline (a band centred on the silhouette edge) lay on top of the black shape under the pen, and both were grown with a square filter, about 1.4 times wider on a slant. Now the pen and the whole icon get the same band, every point within half the line width of the edge measured round, drawn on top. Its width is 2.0 units: on the pad's lower edge at 128 px that gives 4.0 px, the same as round 4 (1.5 units gives 3.0). The owner also asked for StyledEdit's pencil angle: its long edges (shapes 12 to 14 of its HVIF) lie at 45 degrees; the pen rising along v was at about 53, and tilting it toward the viewer by PEN_DH x sqrt 5 / 3 brings it to 45.0.

![Round 5, next to round 4 and StyledEdit](icon-perspective/writan-round5.png)
![Round 5 on a dark background](icon-perspective/writan-round5-dark.png)

**Round 6: a shorter pen.** The owner asked for the pen to stick out less past the pad. Four lengths, the same nib and the same 45 degrees: 100 % (round 5), 85 %, 75 % and 65 %. Next: the owner picks one.

![Round 6](icon-perspective/writan-round6.png)
![Round 6 on a dark background](icon-perspective/writan-round6-dark.png)

**Chosen (owner, 20 Dec 2026): C2 with the pen at 75 %.** A thick writing pad of white sheets on the floor axes, text lines along the right axis, a blue fountain pen with a gold nib and cap raised from the pad at 45 degrees, a round black line of 2.0 units round the pen and the whole icon, one flat shadow on the floor to the right. It has no pebble colours, so unlike the icon of 4 Dec it need not follow the artwork licence.

## 11. Aomi icon (from 20 Dec 2026)

The owner asked for the same session for Aomi, the web browser. Its icon (owner, 26 Nov 2026, `docs/design/AOMI-UI.md`, "App icon") is the R5 pebble shape in a lagoon gradient with one blue ring round it: flat, no Haiku outline, no floor (conflict C5). The new directions keep Aomi's own colours, the lagoon gradient (`#5eead4`, `#14b8a6`, `#0e4f5c`) and the ring blue `#4e7bfb`, and do not use the pebble shape (the pebble has one source and is not drawn by hand).

**Round 1: six directions** (`icon-perspective/aomi_sketches.py`), drawn like Writan's: floor axes, light from the upper left, a round black line of 2.0 units, a shadow on the floor to the right. A a globe of lagoon water with the blue ring as an orbit; B a compass lying on the floor; C a lighthouse with its lamp lit; D a sailboat on the lagoon; E a window standing upright with a lagoon wave on its page; F a drop of lagoon water with the blue ring. Next to Haiku's WebPositive and today's Aomi icon.

![Aomi round 1](icon-perspective/aomi-round1.png)
![Aomi round 1 on a dark background](icon-perspective/aomi-round1-dark.png)

**Round 2: today's icon as the base.** The owner asked to keep today's Aomi icon and draw it the Haiku way. The shape is read from its one source (`r5-symbol.svg`, path `r5-full`) with the parser of `scripts/generate-aomi-icon.py`; the sketch holds no coordinate of it. G as today, seen from the front, with the black line and a shadow on the floor to the right; H standing upright on the left floor axis with a thickness, like the Settings gear, the ring as an orbit; I lying on the floor as a flat stone, the ring round it on the floor. Any of these gives the pebble shape a black line and a shadow, which `AGENTS.md` ("The pebble") allows only when the owner asks; a new icon would need that exception written there, as for WavePebble 3D.

![Aomi round 2](icon-perspective/aomi-round2.png)
![Aomi round 2 on a dark background](icon-perspective/aomi-round2-dark.png)

**Round 3: WebPositive's surfer as the base.** The owner liked none of round 2 (H the most) and asked for Haiku's WebPositive icon, the surfer on the globe. WebPositive stays installed next to Aomi and is the default browser (`docs/AOMI.md`), so Aomi cannot carry the same icon unchanged. The sketches change only colours of WebPositive's own HVIF (Haiku, MIT) and drop parts: J the globe's sea in Aomi's lagoon colours; K as J with the board in the ring blue and a spray of lagoon water in place of the fire; L as K with the globe all water. A real icon would be a copy of WebPositive's icon with these changes, keeping Haiku's copyright and MIT licence.

![Aomi round 3](icon-perspective/aomi-round3.png)
![Aomi round 3 on a dark background](icon-perspective/aomi-round3-dark.png)

**Chosen (owner, 20 Dec 2026): L.** WebPositive's icon with the globe all lagoon water (no land), the board in the ring blue and a spray of lagoon water in place of the fire. It is a changed copy of a Haiku icon, so it keeps Haiku's copyright and is MIT; it no longer uses the pebble shape, so the pebble rule does not apply to it.

**Round 4: the surfer in another colour.** The owner asked for the surfer in R5 blue or white. L1 the shirt in R5 blue (the pebble's blue); L2 the shirt white; L3 the whole surfer white, the hair kept dark; L4 the whole surfer in R5 blue.

![Aomi round 4](icon-perspective/aomi-round4.png)
![Aomi round 4 on a dark background](icon-perspective/aomi-round4-dark.png)

**Chosen (owner, 20 Dec 2026): L3.** WebPositive's icon with the globe all lagoon water, the board in the ring blue, a spray of lagoon water in place of the fire, and the surfer all white with dark hair. The owner then saw a yellow speck at the surfer's foot: WebPositive's icon has six one-pixel shapes (38 to 43) that fill in where the foot meets the board and at the hand, in the board's yellow and the skin's shadow. The owner asked for the outline there: they are now black, so the outline runs on round the foot. This ends the Aomi design.

![Aomi L3 next to WebPositive](icon-perspective/aomi-l3.png)
![Aomi L3 on a dark background](icon-perspective/aomi-l3-dark.png)

## 12. Patience icon (from 20 Dec 2026)

The owner asked for Patience next, in perspective. Its icon (`scripts/generate-patience-cards.py`) is an R5 card back behind a face with a heart, both flat from the front, without the Haiku outline and without a floor (conflict C5).

**Round 1: five directions** (`icon-perspective/patience_sketches.py`), drawn like Writan's: floor axes, light from the upper left, a round black line of 2.0 units, a shadow on the floor to the right, the colours of today's icon (the blue back, the red heart). P1 two cards lying on the floor; P2 a deck lying on the floor with the ace of hearts across it; P3 three cards standing in a fan; P4 a Klondike column; P5 the ace standing on the deck. Haiku's Pairs icon is shown for comparison.

![Patience round 1](icon-perspective/patience-round1.png)
![Patience round 1 on a dark background](icon-perspective/patience-round1-dark.png)

**Round 2: P2, bigger, the top card with its own line.** The owner chose P2 and asked for the ace to have an outline of its own (in round 1 only the part over the deck's edge had one, a mistake of the sketch) and for a bigger icon. The deck is now 27 by 38 units instead of 22 by 32. P2a the ace as turned as in round 1; P2b the ace less turned; P2c the ace almost straight, on the deck. The owner also looked at the three card games in the HVIF Store (BeSpider, LGPL; QSoloCards and LSkat, MIT): all an upright card with a spade, none used.

![Patience round 2](icon-perspective/patience-round2.png)
![Patience round 2 on a dark background](icon-perspective/patience-round2-dark.png)

**Chosen (owner, 20 Dec 2026): P2b.** A deck of R5 blue backs lying on the floor, the ace of hearts lying on it a little turned, with its own outline. The real icon is still today's; making it in `generate-patience-cards.py` is a separate pull request.

**Round 3: the perspective and the ace's shadow.** The owner asked whether the perspective is right and to see it next to a hard disk. Both drawn at 256 with the floor axes through the deck's front corner: the deck's left edge runs along the 26.6° axis and its right edge along the 45° axis, as the edges of Haiku's hard disk (the volume icon in `TrackerIcons.rdef`) do. The ace is turned in the floor's own plane, so its edges leave those axes on purpose. The owner also missed the ace's shadow: it is now cast straight to the right onto the deck's top, and where the ace lies over the edge, onto the floor. A card is 0.9 units thick, which would hide the shadow, so it is cast as from 3 units (`CARD_LIFT`).

**Chosen (owner, 20 Dec 2026): P2b with the ace's shadow** ("P2b + ace shadow" above). This ends the Patience design.

![Patience P2b](icon-perspective/patience-p2b.png)
![Patience P2b on a dark background](icon-perspective/patience-p2b-dark.png)

## 13. Doubles icon (from 20 Dec 2026)

The owner asked for Doubles after Patience, in perspective. Its icon (`scripts/generate-doubles-icon.py`, owner 15 Dec 2026) is the cube of Haiku's Sudoku icon four times, recoloured, without a shadow.

**Round 1: five directions** (`icon-perspective/doubles_sketches.py`), drawn like Patience's, with the game's own tile colours (`docs/design/DOUBLES.md`, "Tiles") and its numbers in Manrope Bold, printed on the tiles' tops along the 45° axis like Writan's lines. D1 four tiles 2, 4, 8, 16 lying on the floor; D2 the same on a low board; D3 two tiles with a 2, the front one sliding; D4 a 4 lying on a 2, the double; D5 one big tile with a 2.

![Doubles round 1](icon-perspective/doubles-round1.png)
![Doubles round 1 on a dark background](icon-perspective/doubles-round1-dark.png)

**Round 2: D4.** As with Patience, the top tile casts its shadow straight to the right onto the lower tile. D4a a 4 on a 2; D4b a 2 on a 2; D4c thicker and bigger.

![Doubles round 2](icon-perspective/doubles-round2.png)
![Doubles round 2 on a dark background](icon-perspective/doubles-round2-dark.png)

**Round 3: D4a bigger, and the perspective checked.** The owner chose D4a and asked for it bigger and for a check of the perspective. The tiles are now 32 units instead of 26 (at 64 px from 4 to 61 across and 13 to 63 down, like Writan's). At 256 next to Haiku's hard disk, with the floor axes through the front corner, the lower tile's left edge runs along the 26.6° axis and its right edge along the 45° axis, as the hard disk's do.

![Doubles round 3](icon-perspective/doubles-round3.png)
![Doubles round 3 on a dark background](icon-perspective/doubles-round3-dark.png)
![Doubles next to Haiku's hard disk](icon-perspective/doubles-perspective.png)

**Chosen (owner, 20 Dec 2026): D4a bigger** ("D4a bigger" above): a 4 tile lying on a 2 tile in the game's colours, the top tile with its own line and its shadow on the lower one. This ends the Doubles design. The real icon is still today's; making it in `generate-doubles-icon.py` is a separate pull request.

## 14. Login icon (from 20 Dec 2026)

Login carries Haiku's own Login icon unchanged: the dog with a card (`haiku/src/apps/login/Login.rdef`). The owner asked for an R5 icon of its own.

**Round 1: five directions** (`icon-perspective/login_sketches.py`), drawn like Patience's and Doubles': S1 a key with an R5 blue bow; S2 a sign-in card lying on the floor; S3 that card standing with the key in front; S4 a key ring; S5 a person with the key. No padlock, as Haiku's padlocks are already the Settings lock.

![Login round 1](icon-perspective/login-round1.png)
![Login round 1 on a dark background](icon-perspective/login-round1-dark.png)

**Round 2: the padlock with the card.** The owner liked none of round 1, but liked the padlock R5 already uses, and asked to combine it with the sign-in card. Haiku's padlocks (`Action_Login` open, `Action_Logout` closed; MIT, `distro/icons/lock_icons.inc`) unchanged, at 55 %, in front of round 1's card. C1 the card lying, the lock closed; C2 lying, open; C3 the card standing, closed; C4 standing, open.

![Login round 2](icon-perspective/login-round2.png)
![Login round 2 on a dark background](icon-perspective/login-round2-dark.png)

**Chosen (owner, 20 Dec 2026): C1.** The sign-in card lying on the floor with Haiku's closed padlock in front of it. With the card it no longer looks like the Settings lock alone. The real icon is still Haiku's dog; making it is a separate pull request.

## 15. NVMe drive icon (from 20 Dec 2026)

An NVMe drive shows Haiku's hard disk icon: the NVMe driver hands out the same `kDriveIcon` as the other disk drivers (`distro/kernel/src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp`, `B_GET_VECTOR_ICON`). The owner asked for an NVMe icon of its own; other drives keep the hard disk.

**Round 1: an M.2 drive** (`icon-perspective/nvme_sketches.py`) lying on the floor with its gold contacts and key notch in front: N1 black with a white "NVMe" label; N2 green with its chips; N3 with an aluminium heat spreader and a blue label; N4 lying across, short and wide.

![NVMe round 1](icon-perspective/nvme-round1.png)
![NVMe round 1 on a dark background](icon-perspective/nvme-round1-dark.png)

**Round 2: N2 and N3, wider.** The owner was between N2 and N3. A real 2280 drive is thin at 16 and 32 px, so the board is wider and shorter here (20 by 44 units instead of 15 by 50), as Haiku widens small things. N2b green with chips; N3b with the heat spreader; N5 the green board under the heat spreader.

![NVMe round 2](icon-perspective/nvme-round2.png)
![NVMe round 2 on a dark background](icon-perspective/nvme-round2-dark.png)

**Chosen (owner, 20 Dec 2026): N5 without the label.** The green board under an aluminium heat spreader, no text and no label (the right of the sheet below). I first recorded the version with the label, having read the owner's answer as my recommendation; the owner corrected it. The real icon is made in the NVMe driver in #5717.

![NVMe N5](icon-perspective/nvme-n5.png)

## 16. The wave pebble in perspective (20 Dec 2026, "just for fun")

The owner asked for the wave pebble in perspective, for fun. The pebble has one source (AGENTS.md, "The pebble"), so the sketches (`icon-perspective/pebble_sketches.py`) do not draw it: they render `distro/artwork/r5-symbol.hvif` as it is and lay that picture on a plane of Haiku's floor axes (an affine map, since the floor is a parallel projection). The thickness is the same picture, darker, stacked behind; the black line and the shadow come from its silhouette. W1 lying flat; W2 standing, facing left; W3 leaning back 20 degrees, as the Login card; W4 standing, facing right.

![Pebble round 1](icon-perspective/pebble-round1.png)
![Pebble round 1 on a dark background](icon-perspective/pebble-round1-dark.png)

**Chosen (owner, 20 Dec 2026): W3**, the pebble leaning back. A design sheet only: no program shows it. An outline and a shadow on the pebble need the owner's word (AGENTS.md); a real icon from it, for example for WavePebble 3D, would be written by `scripts/generate-r5-artwork.py` like that program's icon now, and recorded as an exception there first.

**WavePebble 3D, yes; About R5, no (owner, 20 Dec 2026).** The owner asked for W3 as WavePebble 3D's program icon (#5718). A mockup of the About R5 page with W3 (A: everywhere, B: the title and the list row) was shown; the owner keeps the flat pebble there "for now": the pebble is R5's mark, and W3 belongs to the 3D demo. It can still be done later; that needs AGENTS.md and the `pebble-one-source` check changed, as About R5 must hold the flat pebble exactly.

![About R5 with W3, mockup](icon-perspective/pebble-about-mockup.png)

## 17. A flat screen, and Personalization (from 20 Dec 2026)

The owner finds Personalization's icon in Settings (Haiku's Appearance glasses, through `kCategories` in `distro/settings/SettingsWindow.cpp`) childish, and Haiku's Screen icon, a CRT monitor, too old. Two icons (`icon-perspective/screen_sketches.py`): a flat screen on a stand, and Personalization as that screen with something in it. F1 the flat screen with a blue picture; F2 Icon-O-Matic's sheet in it; F3 a window with a yellow tab in it; F4 that window with colour swatches.

![Screen round 1](icon-perspective/screen-round1.png)
![Screen round 1 on a dark background](icon-perspective/screen-round1-dark.png)

**Chosen (owner, 20 Dec 2026): F1 for the flat screen, F4 for Personalization.** Where they replace the old icons is decided with the real icons.

## 18. Sendan icon (from 20 Dec 2026)

Sendan carries a flat tile with an envelope line (`docs/design/MAIL.md`, decision 25), drawn after Writan's old tile. Writan now has an icon in Haiku's perspective (section 10), so Sendan gets one too. Haiku's own mail icons, a mailbox, are not the model (owner). Sketches: `icon-perspective/sendan_sketches.py`.

**Round 1.** E1 a closed envelope lying on the floor; E2 an open envelope with a letter; E3 the envelope leaning back, as the Login card; E4 a paper plane.

![Sendan round 1](icon-perspective/sendan-round1.png)
![Sendan round 1 on a dark background](icon-perspective/sendan-round1-dark.png)

**Round 2.** The owner chose E2, "but fitting": round 1 reached the icon's right edge. Smaller, and a thicker version. The owner then saw the letter and the envelope as one piece, so each got its own line.

![Sendan E2 fitted](icon-perspective/sendan-e2.png)
![Sendan E2 fitted on a dark background](icon-perspective/sendan-e2-dark.png)

**Round 3.** The owner: an open envelope does not look like that. The front is the lower half of the cross, a V from the two back corners to the middle; the letter sticks out above the V, and the flap lies open behind as a triangle. Then the line along the opening thinner.

![Sendan open envelope](icon-perspective/sendan-e2-open.png)
![Sendan open envelope on a dark background](icon-perspective/sendan-e2-open-dark.png)

**Chosen (owner, 20 Dec 2026): the open envelope with the letter out, the line along the opening 1.2 units, and no stamp** (the owner: a stamp belongs on the envelope's other side). The outer line stays the icon's outline (section 5).

![Sendan, chosen](icon-perspective/sendan-chosen.png)
![Sendan, chosen, on a dark background](icon-perspective/sendan-chosen-dark.png)

## 19. The CRT icons on the flat screen (from 20 Dec 2026)

Six Haiku programs draw the old CRT monitor: Terminal, ActivityMonitor, ProcessController, Pulse, ScreenSaver and Screenshot. The owner: the screen becomes the flat screen (section 17, F1) everywhere, all six in one round. Each sketch is F1 of `scripts/generate-screen-icons.py` with the program's own picture on the glass, written as real HVIF with `scripts/floor_icon.py` (`icon-perspective/crt_sketches.py`). ActivityMonitor, ProcessController and Pulse share one icon, as in Haiku.

**Round 1.** T1 Terminal, a dark screen with `>_` and lines of text; T2 the blue screen with a dark window with a yellow tab. M1 the monitors, a dark screen with a grid and the green trace; M2 that trace in a window. S1 ScreenSaver, a dark screen with stars and "Zz"; S2 a moon and stars. C1 Screenshot, the blue screen with white crop corners; C2 the same with Haiku's camera in front.

![CRT round 1](icon-perspective/crt-round1.png)
![CRT round 1 on a dark background](icon-perspective/crt-round1-dark.png)

**Chosen (owner, 20 Dec 2026): T1, M1, S1 and C1.**

## 20. tv, SoundRecorder, ShowImage and SerialConnect (from 20 Dec 2026)

Four Haiku programs show objects of BeOS's time: a CRT television with an antenna (tv), a cassette deck (SoundRecorder), a slide projector (ShowImage) and a beige computer with a serial cable (SerialConnect). The owner asked for all four in one round. Sketches: `icon-perspective/old4_sketches.py`, real HVIF with `scripts/floor_icon.py`.

**Round 1.** V1 and V2 put the picture on the flat screen; the owner: "the tv looks like a monitor", so V3 a wide 16:9 television on two feet and V4 one on a low cabinet. R1 a studio microphone, R2 a big record button. P1 a photo standing, P2 two photos lying. S1 a USB-C plug with its cable, S2 the Terminal screen with that cable.

![Round 1](icon-perspective/old4-round1.png)
![Round 1 on a dark background](icon-perspective/old4-round1-dark.png)

**Round 2, SoundRecorder.** The owner liked neither R1 nor R2. R3 a card with a sound wave and a red dot, R5 a handheld digital recorder, R6 sound bars with a record button.

![SoundRecorder round 2](icon-perspective/rec-round2.png)
![SoundRecorder round 2 on a dark background](icon-perspective/rec-round2-dark.png)

**Chosen (owner, 20 Dec 2026): V3, R5, P2 and S1.** `scripts/generate-old-icons.py` writes them.

**MediaConverter** (owner: "also old-fashioned"; a VHS tape with a gear). Sketches `icon-perspective/mc_sketches.py`: M1 a clapperboard with a round arrow, M2 a film tile and a sound tile with an arrow, M3 a play tile with two round arrows. The owner chose M2, "but it looks so small": M2b has larger, thicker tiles, and the arrow points from the film to the sound. **Chosen: M2b**, written by the same script.

![MediaConverter M2 and M2b](icon-perspective/mc-round1.png)
![MediaConverter M2 and M2b on a dark background](icon-perspective/mc-round1-dark.png)

## 21. Godot, the mount_server, CPU Info and Quick Preview (from 22 Dec 2026)

The owner asked which icons are left to modernize. All 115 program and server icons in the tree were put side by side. Left, by kind:

- **No icon of their own:** CPU Info, Quick Preview.
- **Another program's icon:** Memory (Haiku's Pairs), MIDI Monitor (the MIDI server), MusicCollection (MediaPlayer).
- **Another style:** Wi-Fi (flat, thin line), Bluetooth (a shadow of 17 %).
- **An old object:** Installer (a CD), CodyCam (a ball webcam), Network and RemoteDesktop (a tower, a torn picture), DriveSetup (an open hard disk).
- **A thin line at 32 px:** Shortcuts (67 %), Keymap (80 %).

The owner added Godot ("that icon, but in perspective") and the mount_server ("we have no floppy disks any more"), and then chose the first group.

**Godot.** G1 the logo as a thin standing board, G2 the same head as a thick block, G3 its face on a cube. **Chosen: G1.**

![Godot](icon-perspective/godot-round1.png)

**The mount_server.** M1 Haiku's drive with a USB stick, M2 the hand of Haiku's servers with the drive, M3 the hand with a stick. The owner: M1, but with an NVMe on it. N1 has R5's NVMe drive icon, silver on a gray drive; N2 a green board with black chips. **Chosen: N2.**

![The mount_server, round 1](icon-perspective/mount-round1.png)
![The mount_server, round 2](icon-perspective/mount-round2.png)

**CPU Info.** C1 a processor, C2 with a graph line, C3 with an i, C4 with Haiku's magnifying glass. **Chosen: C1.**

![CPU Info](icon-perspective/cpuinfo-round1.png)

**Quick Preview.** Q1 a photo with an eye, Q2 a photo with the magnifying glass, Q3 a window with a picture, Q4 that window with an eye. **Chosen: Q3.**

![Quick Preview](icon-perspective/quickpreview-round1.png)

`scripts/generate-info-icons.py` and `scripts/generate-godot-icon.py` write them (`docs/ICONS.md`).

## 22. Installer, CodyCam, Network, RemoteDesktop and DriveSetup (from 22 Dec 2026)

The old objects of section 21's list, in one round. Each has three sketches: Installer I1 to I3, CodyCam K1 to K3, Network W1 to W3, RemoteDesktop D1 to D3 and DriveSetup S1 to S3.

![Round 1](icon-perspective/old5-round1.png)

**Chosen (owner, 22 Dec 2026): I1, K1, W1, D2 and S1.** `scripts/generate-modern-icons.py` writes them (`docs/ICONS.md`).

Found on the way: Tracker's Disks icon on the desktop (`R_RootIcon` in `TrackerIcons.rdef`) is the old mount_server icon with the floppy disk and the CD. NetworkStatus still draws the tower computer.

## 23. Memory, MIDI Monitor, MusicCollection, Wi-Fi and Bluetooth (from 22 Dec 2026)

Memory, MIDI Monitor and MusicCollection had another program's icon. Wi-Fi was flat, and Bluetooth had a paler shadow than the rest. Each has three sketches: Memory E1 to E3, MIDI Monitor N1 to N3, MusicCollection U1 to U3, Wi-Fi F1 to F3 and Bluetooth B1 to B3.

![Round 1](icon-perspective/program5-round1.png)

**Chosen (owner, 22 Dec 2026): E1, N1, U3, and the boards F2 and B2.** `scripts/generate-program-icons.py` writes them (`docs/ICONS.md`).

## 24. Disks and NetworkStatus (from 22 Dec 2026)

Disks has three sketches, H1 to H3, and NetworkStatus T1 to T3. NetworkStatus keeps its light, which shows the state.

![Round 1](icon-perspective/disks-network-round1.png)

**Chosen (owner, 22 Dec 2026): H2 and T2, and the five Deskbar pictures of NetworkStatus drawn the same way.** `scripts/generate-modern-icons.py` writes them (`docs/ICONS.md`).

The outlines of Shortcuts, Keymap and Login followed in section 25. Other old objects seen on the way, not asked for: the floppy disk on the Downloads folder and the tower computer of the print_server and the print_addon_server.

## 25. The outlines of Shortcuts, Keymap and Login (from 22 Dec 2026)

Measured at 32 px, three icons had too little black round them: Shortcuts 70 %, Login 71 % and Keymap 80 %, where 90 % is the limit (section 5). Three causes:

- **Shortcuts**: the line round the two pressed keys is blue, with a blue glow. The icon is also small, 51 of 64.
- **Keymap**: the line is 3 units wide in place of 4.
- **Login**: the padlock is scaled to 55 %, and its line with it.

![Now and new](icon-perspective/outlines-round1.png)

**Chosen (owner, 22 Dec 2026):** a black line round all of them. For Shortcuts V2, with the pressed keys themselves blue, but without Haiku's leaf. All three measure 100 % now. `scripts/generate-key-icons.py` writes Shortcuts and Keymap, `scripts/generate-login-icon.py` writes Login. On 23 Dec 2026 the keys of Shortcuts became 4 % smaller, because the point of the shadow was cut off at the right edge.

## 26. Tracker and Deskbar (from 22 Dec 2026)

These two are always on screen and have a history, so BeOS was looked at first. BeOS R5's Team Monitor (https://guidebookgallery.org/pics/gui/system/managers/tasks/beos5.png, looked at only, nothing copied) shows the same two pictures at 16 px: Tracker is a brown dog with a window with a yellow tab, and Deskbar has windows with yellow tabs, a blue and a red object. The lower half of Deskbar is cut off there. Haiku drew both again.

So the dog, the desk and the yellow tabs stay. What looked old were the windows, with thick gray beveled frames.

**Round 1.** Tracker: T1 R5's window; T2 also light in the eyes and on the nose; T3 a folder in place of the window, which loses the yellow tab. Deskbar: B1 R5's windows; B2 also a bar with programs in the edge of the desk, hardly visible at 32 px. A blue collar for the dog and a flat screen on the desk did not work and were left out.

![Round 1](icon-perspective/tracker-deskbar-round1.png)

**Chosen (owner, 22 Dec 2026): T2 and B1.** `scripts/generate-desktop-icons.py` writes them.

## 27. BootManager and CharacterMap (from 22 Dec 2026)

Haiku's boot and treasure map did not fit the other icons, the owner said. Both are off the floor axes: 5 % of the boot's lines and 29 % of the map's follow them. So both were drawn new.

**Round 1.** BootManager: L1 a boot menu on R5's screen; L2 a disk with a blue power button; L3 a disk with a green start button. CharacterMap: K1 a folded map with a pin; K2 four blocks with special characters; K3 a sheet with nine characters, which blur at 32 px. Fresh colors on the boot, and the boot on a drive, were tried first and left out.

![Round 1](icon-perspective/boot-character-round1.png)

**Chosen (owner, 22 Dec 2026): L2 and K2.** `scripts/generate-modern-icons.py` writes them.

## 28. Notifications, Printers and the print servers (from 23 Dec 2026)

Asked by the owner. Haiku's are a loose horn, a round gray printer with lamps, and that printer with a tower computer.

**Round 1.** A bell, a red megaphone or a screen; a new white printer, Haiku's printer with fresh colors or a dark one; the printer with a queue, a network plug or a router. The owner: not good yet, and it may be something quite different.

![Round 1](icon-perspective/print-notifications-round1.png)

**Round 2**, without horn, bell or ordinary printer. Notifications: N4 two notifications; N5 a balloon; N6 a note with a pin. Printers: P4 ink cartridges; P5 a page with ink drops; P6 a page out of a slot. Server: S4 a tray, S5 ink with a plug, S6 a globe. **Chosen: N4 and P6**, no server.

![Round 2](icon-perspective/print-notifications-round2.png)

**Round 3**, servers that go with P6: S7 with a plug; S8 three pages in a row; S9 a server of three layers with the page. **Chosen: S9.**

![Round 3](icon-perspective/print-server-round3.png)

`scripts/generate-print-icons.py` writes them.

## 29. Sounds (from 23 Dec 2026)

Haiku's icon is a hand bell with thin lines for its sound; 40 % of its lines follow the floor axes. Asked by the owner.

**Round 1.** G1 a dark speaker with sound waves; G2 that speaker with a note; G3 two speakers; G4 blue headphones; G5 a wooden speaker with sound waves.

![Round 1](icon-perspective/sounds-round1.png)

The owner chose G5, but its waves were not good: they touched each other and did not come from the speaker.

**Round 2**, the waves. H1 two on the left, clear of the box and of each other; H2 on both sides; H3 thin black ones as on Haiku's bell; H4 none.

![Round 2](icon-perspective/sounds-round2.png)

**Chosen (owner, 23 Dec 2026): G5 with H1.** `scripts/generate-sounds-icon.py` writes it. The line round the box and the waves is wider than in the picture, and the waves are a little further apart: R5 measured the first version at 65 % outline.

## 30. Shared, Downloads, the system folder and the boot disk (from 23 Dec 2026)

Asked by the owner: Shared had no icon of its own, Downloads showed a floppy disk, and the system folder showed Haiku's leaf. All badges sit on Haiku's folder, as on Home and Documents.

**Round 1.** Shared: S1 two figures, S2 two people, S3 a share sign. Downloads: D1 an arrow in a tray, D2 an arrow. System: Y1 the flat pebble, Y2 a gear, Y3 a processor. **Chosen: S1 and D2**, no system folder. For Shared the owner first took S2 and changed it to S1 later that day, so the pictures of round 2, round 3 and the boot disk still show S2.

![Round 1](icon-perspective/folders-round1.png)

**Round 2**, the system folder: Y4 the pebble on a tile, Y5 R5's drive, Y6 a window, Y7 to Y9 the same ideas on a blue or gray folder. The owner asked for the pebble of WavePebble 3D.

![Round 2](icon-perspective/folders-round2.png)

**Round 3**, that pebble on a yellow (Y10), blue (Y11) and gray (Y12) folder. At this size its line was too thin (85 % at 32 px), so it is wider here, and its shadow is left out because it fell across the folder. **Chosen: Y10.**

![Round 3](icon-perspective/folders-round3.png)

**The boot disk.** Haiku's leaf and ladybug were also in `R_BootVolumeIcon`, a spare picture that was not shown. On 20 Dec 2026 the owner took the flat pebble off the boot disk. V1 is the drive without it, V2 and V3 have the pebble in perspective. **Chosen: V2, and V3 for an NVMe drive, as spare pictures only.** Tracker showed them by mistake for a few hours on 23 Dec; the boot disk has no mark.

![The boot disk](icon-perspective/boot-disk-round1.png)

`scripts/generate-tracker-folder-icons.py` writes the system folder, Downloads and the boot disk, `scripts/generate-user-folder-icons.py` writes Shared.

## 31. Software packages (23 Dec 2026)

The archives and packages show Haiku's parcel (#5758). Sketches with a box, a folder in a color, a flat box and a narrow box standing up were made on 22 and 23 Dec 2026. **Chosen (owner, 23 Dec 2026), for the two package types only:** the narrow box standing up (R0) in cardboard, and on an `.hpkg` the three blocks of Haiku's application icon, small, in place of its three hexagons. The archives followed in section 32.

![Before and after](icon-perspective/packages.png)

`scripts/generate-package-icons.py` writes them.

## 32. Archives (23 Dec 2026)

The archives had Haiku's parcel with a flag. The owner asked for icons based on Haiku's folder, because Tracker opens an archive as a folder.

**Round 1**, M1 to M4: the front in a color, the whole folder in a color with tape, and Haiku's folder with a small or a larger colored box. The folder with the small box was too hard to read at 32 pixels.

**Round 2**, N1 to N4, drawn for the small size: larger letters, one letter, and a wide label. The owner chose the folder in a color with the name on it.

**Round 3**, the colors: K1 to K6 (which part has the color) and P1 to P5 (five sets of colors). **Chosen (owner, 23 Dec 2026): K4 with the colors of P1:** the back in a bright color, a light front, and dark letters. At 16 pixels the letters cannot be read; the color tells the type.

![Archives](icon-perspective/archives.png)

`scripts/generate-archive-icons.py` writes them (`docs/ICONS.md`, "Archives").

## 33. Backgrounds, video, power_daemon, VirtualMemory, Input, DeviceManager and Time (23 Dec 2026)

Old objects (the video tape, the lamp, the chip, the roll of wallpaper) and three pairs of programs with the same icon: Media and Input, Devices and DeviceManager, Clock and Time. Of each pair one program keeps the icon: Media, Devices and Clock. Each subject has three sketches, A to G; Haiku's icon is at the left.

![Round 1](icon-perspective/computer7-round1.png)

**Chosen (owner, 23 Dec 2026): A3, B3, C2, D1, E1, F2 and G3.** The lines of Haiku's brush and mouse are wider than in the sketches: at 32 pixels A3 and E1 had 81 % of their outline dark, and 90 % is the limit.

![Chosen](icon-perspective/computer7.png)

`scripts/generate-computer-icons.py` writes them (`docs/ICONS.md`).

## 34. The servers and daemons, and the USB floppy drive (23 Dec 2026)

Asked by the owner after section 33: the floppy disk and package_daemon. Tracker's own floppy disk is used by no program; the one with the USB sign shows for a USB floppy drive.

![Round 1](icon-perspective/servers-round1.png)

**Chosen (owner, 23 Dec 2026): H1**, the drive with a disk in it, **and J1**, the server with the box of a package.

The owner then asked whether the other daemons should not change too. Eleven still had Haiku's picture: monkeys, a croissant, a dove, a saw in a log.

![Round 2](icon-perspective/servers-round2.png)

**Changed by the owner:** app_server has Haiku's three blocks in place of the window. The owner also asked for a new mount_server:

![Round 3](icon-perspective/servers-round3.png)

**Chosen: K2**, the USB stick. The envelope of mail_daemon also replaces the dove in the notification of new mail (owner). The owner then asked for the server behind bluetooth_server, keystore_server and notification_server too. Two servers were still missing:

![Round 4](icon-perspective/servers-round4.png)

**Chosen: L3**, the signpost, **and M3**, the name card. All of them:

![Chosen](icon-perspective/servers.png)

`scripts/generate-server-icons.py` writes them (`docs/ICONS.md`).

### The last six (23 Dec 2026)

Eight programs in `/boot/system/servers` still had the general application icon. The owner first asked for the clipboard between VirtualBox and R5, which does not use VirtualBox's logo:

![Clipboard](icon-perspective/servers-round5.png)

**Chosen: V1**, the clipboard. Then the others:

![Round 6](icon-perspective/servers-round6a.png)

![Round 6](icon-perspective/servers-round6b.png)

**Chosen: A1, C2, D1, E2 and F1.** airplay_deskbar and bluetooth_deskbar stay as they are (owner): in the Deskbar they are symbols.

![Chosen](icon-perspective/servers-last.png)

## 35. Fonts, e-books, old Office files and Recovery (29 Dec 2026)

The owner asked which icons are still missing, with Windows beside it. These had none: fonts, e-books, DOC, XLS and PPT, and the program Recovery.

![Round 1](icon-perspective/file-types-round1.png)

**Chosen: F2**, the A of the Fonts folder on a sheet with a label, **E1**, the thick book, **A**, a sheet of its own for each Office type, **and H3**, the drive with the arrow back.

`scripts/generate-file-type-icons.py` writes them (`docs/ICONS.md`).

## 36. Settings pages with an icon of their own (31 Dec 2026)

Five pages of Settings had the icon of another page or of their category. The sketches have the preferences wrench on them, as in Settings:

![Round 1](icon-perspective/settings-pages-round1.png)

**Chosen: T2**, the window half light and half dark, **F1**, the blue A, **C1**, the switch with cables, **D1**, the radar, **and G1**, the light controller.

`scripts/generate-settings-page-icons.py` writes them (`docs/ICONS.md`).

**Later that day** the owner took the preferences wrench off all icons in Settings, because it covered the pictures. Two pairs were then the same, and the owner chose from icons that R5 already had: the motherboard of Device Manager for the System category, and the processor of CPU Info for Information.
