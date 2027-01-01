# Design references

Pictures of how R5 should eventually look. They are references, not specifications. The rules for forms and the account card are in `docs/STYLE.md`. The fixed layout of the Settings window is in `AGENTS.md`.

These files are not part of any image.

## `sign-in-reference.jpg`

The user's target for the look of a window, shared on 7 Nov 2026. It shows a Sign in window. **The logo in it is not the R5 logo.** Look at the window, not the logo. The text "R5OS" in the picture becomes "R5" in user-facing text (`AGENTS.md`, "Name").

What to take from it:
- **The BeOS yellow tab,** with rounded corners and a lighter finish. **The tab keeps the BeOS buttons and their places, not the "X" in the picture** (the user, 7 Nov 2026):
  - the close box on the left;
  - then the title;
  - the zoom box on the right.

  Both stay the BeOS square boxes, restyled to the new look. The picture's "X" at the right is not taken.
- **A window body with large rounded corners.**
- **A frosted, slightly translucent light surface** with a soft shadow over the desktop.
- **Controls:**
  - a large password field with a show/hide (eye) toggle;
  - one blue primary button;
  - secondary buttons with an icon and a label;
  - a small grey line of text at the bottom.

How R5 gets there:
1. **Before the GPU work:**
   - an R5 window decorator add-on (the rounded tab and frame);
   - an R5 control look (`BControlLook`: rounder controls, the primary button, icon buttons through `libr5icons`);
   - the eye toggle and this layout in the Sign in window (`distro/login`).

   The current Haiku decorator and control look stay available.
2. **After GPU milestone M8** (app_server on the GPU, `docs/GPU-ARCHITECTURE.md`): translucency, blur and soft shadows, which need a compositing app_server. Without a supported GPU the window keeps the same shape and layout with an opaque surface.

## `settings-mockup/`

The design for the Settings window, chosen by the user on 9 Nov 2026. It uses the look of the About R5 window, not the round Sign in reference above. It has the real Haiku icons, and a list where each category folds open. Home and Back are not in the bottom row. `settings-mockup/README.md` says what it decides. Settings is rebuilt to match it.

## `login-mockup/`

Interactive mockup for the Sign in window (`sign-in.html`), adapting the Settings window aesthetic (yellow tab, square BeOS close/zoom boxes, panel gray body, R5 wave desktop, authentic icons) to the login screen with multi-user selection, password reveal toggle, live clock, and power actions. Addresses issue [#71](https://github.com/r5-operating-system/r5os/issues/71).


## `R5-MODERN-DECORATOR.md`

The build brief for **Default (R5 Modern)**, the round R5 window decorator chosen on 22 Nov 2026 after the sign-in reference above: a soft yellow tab behind the window, 18 px corners, Haiku's close and zoom buttons in glass, close on the left and zoom on the right. It sits next to Default (R5) and Classic (Haiku). Built, and kept as history.

## `DESKBAR-STYLES.md`

The build brief for the Deskbar styles chosen on 22 Nov 2026: **Classic** (Deskbar as it is now) and **Default (R5)** (as now, pill or bar; round or square; floating or against the edge; following the window-effect steps). It also sets the hover and click states, the line under the front application, and one-colour line symbols for R5's own tray items. Step 0 of the brief is a report; nothing is built before the owner's go.

The mockups for both are private design canvases of the owner, linked from the briefs.

## `FAST-USER-SWITCHING.md` and `fus-mockup/`

The design for fast user switching (25 Nov 2026), with the owner's choices, the research with file and line, the steps and the open questions. The mockup is made on the shipped Sign in and lock windows. Built (build 10074).

## `WRITAN.md` and `writan-mockup/`

The design for Writan, the R5 word processor (2 Dec 2026): the owner's choices (one toolbar row and a side panel, one window per document, R5's own text layout on HarfBuzz), the building blocks with the gaps found, and the steps. Built; `docs/WRITAN.md` says how it works.

## `TRACKER-2027.md` and `tracker/`

The design for four Tracker improvements (4 Dec 2026): quick preview with a preview button or Space, folder sizes, file work (a zip as a folder, renaming many files with F2, one copy queue with a fixed Replace / Skip / Keep both question) and thumbnails for PDF, video and documents. It has the owner's choices, an inventory of what already exists per item, and the order of work. Tracker keeps its Haiku look: no sidebar, breadcrumbs, tabs or toolbar (#4821). Not built yet.

## `MAIL.md` and `mail-mockup/`

Sendan, R5's mail program, and the Online accounts page in Settings. Decided with the owner on 9 Dec 2026. Built; Sendan is not in the menu yet.

## `TOUCH.md` and `touch-mockup/`

Touch screens and convertibles (23 Dec 2026): from a finger to the application, the right screen, turning the picture, a folded computer, the on-screen keyboard in Haiku's keyboard drawing, sizes for a finger, and the Touch screen page in Settings. It has the owner's choices, what exists in R5, Haiku and other Haiku-based systems, and the steps with what QEMU can test. Steps 1 to 4 are built (25 Dec 2026): scrolling, pinch, the pen and the Settings page.

## `PEBBLE-3D.md` and `pebble3d-mockup/`

WavePebble 3D, a demo app with the R5 wave pebble as a glass stone on Vulkan that you can throw around (13 Dec 2026): the owner's choices, how the stone comes from the pebble generator, rendering, physics (Jolt) and input, and open questions. The mockup is playable in a browser; serve the repository root to open it. Built.

## `tracker-window-mockup/`

A tidier Tracker window (29 Dec 2026): quiet headings, higher rows, the selection as a band, a status line, and scroll bars only when needed. Its `README.md` has the owner's choices and what changes in which class. Built on 29 Dec 2026.

## `mastodon-mockup/`

Postan, a Mastodon client in R5's own look (29 Dec 2026): the list with the timeline, the side that opens on a click, writing, notifications, the menus, and Mastodon's own words in three languages. Its `README.md` has the owner's choices, the facts about the API and what R5 already has. Built: Postan is in Appsolutely.

## `SNAP.md` and `snap-mockup/`

Window snapping (24 Dec 2026, #4878): halves and quarters at the edges of the screen, the bar with layouts at the top edge, the keys, the area without the Deskbar, how it is drawn with and without a GPU, and the box Windows on the Desktop and Deskbar page. It has the owner's choices, what exists, and the steps with their tests. Step 1 has code (section 12 of the document); the other steps do not.
