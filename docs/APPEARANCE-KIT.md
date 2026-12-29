# Appearance Kit

The R5 interface classes: what exists, and when to use it. The exact calls, colors and sizes are in `docs/LIBR5.md`. Window chrome (tab, frame, control look) is `docs/LOOK.md`. Form layout is `docs/STYLE.md`.

## Before you design a window

- Glass: read R5Book `docs/r5book/appearance-effects.html`, "Window effects". A program window asks for glass with `BAppearanceKit::set_window_glass(this, true)` in its constructor (or `set_view_glass()` for one view) and uses the theme colors. Do not paint an opaque fill of its own over the background: only `B_OP_ALPHA` and `B_ALPHA_COMPOSITE` drawing lets the glass through. Glass shows only in the GPU mode and when the user has frosted glass on; otherwise the window is the plain theme panel. A mockup shows both states.
- Reuse first: `libr5ui` and `libr5icons` (`docs/LIBR5.md`, `docs/ICONS.md`), then the Haiku kits.
- Match one existing Settings page and About R5 for spacing, bold box titles and icons.

## What it is

- C++ classes in BeOS style, in namespace `BAppearanceKit`, the same way as `BPackageKit`. A program writes `using BAppearanceKit::BCard;` or the full name.
- One class per header, named after the class (`<Card.h>`).
- Library `libr5ui.so`, source `distro/ui`, MIT. Any program may link it. A Haiku program that does not link it is unchanged.
- Sizes come from Haiku's spacing (`B_USE_*_SPACING`) and from `be_plain_font`. Colors come from `ui_color()`, so dark mode and font size work. No pixel values in a program that uses these classes.

## Classes

| Class | Header | Use it for | Do not use it for | First user |
|---|---|---|---|---|
| `BCard` | `<Card.h>` | A heading or a summary in its own area: the About heading (`B_CARD_DOCUMENT`), the system information (`B_CARD_PANEL`), an account summary | A form you fill in: that stays on the panel (`docs/STYLE.md`). A stack of pages: that is Haiku's `BCardView` / `BCardLayout`, a different thing | About R5 |
| `BSidebarItem` | `<SidebarItem.h>` | One row in a sidebar: a name, an optional icon, a count or a lock | A control the user edits. The icon is handed in; the row does not load one, except the small lock | Settings, in the list |
| `BSidebar` | `<Sidebar.h>` | A list of categories that fold, with one category open, and a filter that hides the rest | The contents of a settings page | Settings, beside the page |
| `BActionCard` | `<ActionCard.h>` | A card the user clicks, with a title, a short summary, and small labels | A form. The card does not contain other views | Settings home. The R5 Hub and Store start page is the second user |
| `BChoiceCard` | `<ChoiceCard.h>` | One choice of several, as a card: a title, an optional summary, icon, radio marker, tag and usage bar; with `SetIconAbove()` a tall card with the icon in the middle and the title under it; with `SetPicture()` a picture across the top and the title and summary under it; `SetCornerAction()` adds a delete badge in the corner; `SetDashedBorder()` draws the border dashed, for a card that adds something; `SetPictureBeside()` draws it as a card of `BCardStrip`, for a strip that holds `BChoiceCard`s. The cards in one parent form a group, like `BRadioButton`s; `SetEnabled(false)` draws one gray | A card that only opens something (that is `BActionCard`). A horizontal row that scrolls (that is `BCardStrip`) | The R5 installer (how to install, disks, partitions) and its welcome screen (Try R5, Install R5). The Settings Theme page (#4995). The Wallpaper page's picture cards, inside its `BCardStrip` (`SetPictureBeside()`, `BCardStrip::AddCard()`, #4996) |
| `BPageHeader` | `<PageHeader.h>` | The heading of a page: a small category line, a title, a description, and an icon | The controls under that heading | Settings. Users & Accounts is the second user, for the account card heading |
| `BScreenArrangement` | `<ScreenArrangement.h>` | The screens on a desk, each one drawn with `r5_screen_draw()`, with a number and a name | Changing the mode or the workspace count. The view only reports a click or a drag | Display. Desktop and Deskbar is the second user, when that page shows more than one screen |
| `BUserCard` | `<UserCard.h>` | A compact account card with an avatar, display name, and role badge | Large forms | Sign in. Users & Accounts is the second user |
| `BUserListItem` | `<UserListItem.h>` | A two-line user list item with avatar, bold display name, and username/role subtitle | Single-line plain text items | Sign in. Users & Accounts is the second user |
| `BPasswordControl` | `<PasswordControl.h>` | A password text field with an integrated show/hide eye toggle button | Plain text controls | Sign in. Users and Accounts and Network are future users |
| `BTextField` | `<TextField.h>` | A one-line plain-text field with the same frame as `BPasswordControl`, a placeholder and a right-edge hint | A password (that is `BPasswordControl`). A Haiku field with no placeholder (`BTextControl`) | Add account, Change password, and the name and email on Users and Accounts |
| `BNote` | `<Note.h>` | A rounded, tinted note with wrapped text; `SetKind(B_NOTE_ERROR)` for the red note of a failure, with the error icon | A document card (`BCard`). A text view with no plate (`BTextView`) | Change password, and the guest and first-start notes on Sign in |
| `BFirstStartWindow` | `<FirstStartWindow.h>` | The window of a program that needs something before it can start: icon and title, a card for each way to go on, a note, Cancel | A question with two or three answers (`BAlert`). A page of settings | vkQuake2 and Red Rocks |
| `BPasswordStrengthBar` | `<PasswordControl.h>` | The four-part strength hint under a new password, with `StrengthOf()` and `HintFor()` | A meter for anything other than a new password | Add account and Change password in Settings, and the first-start screen of Sign in |
| `BIconView` | `<R5IconView.h>` | One icon at its own pixel size, such as a logo beside a heading | An icon that has to grow or shrink with the view. Render a new bitmap instead | Sign in, for the R5 pebble and the clock |
| `BAccentButton` | `<AccentButton.h>` | The one main action of a window, in the accent blue; `SetDestructive(true)` for a red action that cannot be undone | Every button in a row. Restart, Cancel and the like stay plain `BButton`s | Sign in, for Sign in |
| `BTiltLevel` | `<TiltLevel.h>` | A two-axis value around a centre, shown as a bubble in a circle (x and y from -1 to 1): a tilt, a balance, a stick position. `SetEnabled(false)` draws it gray | A value the user sets: that is a control. A single value: use `BAxisBar` | `BGameControllerMotionView` in libr5game, the Tilt of a game controller. The Game controllers page in Settings is the second user |
| `BAxisBar` | `<AxisBar.h>` | A value from -1 to 1 with a centre, filled from the middle: a turn rate, a stick axis. `SetEnabled(false)` draws it gray | Progress (that is `BStatusBar`, from the left). A value the user drags (that is `BSlider`) | `BGameControllerMotionView` (Pitch, Roll, Yaw). The Game controllers page in Settings is the second user |
| `BCardStrip`, `BCardStripItem` | `<CardStrip.h>`, `<CardStripItem.h>` | A horizontal row of cards of which one is chosen: a picture (handed in), a title and one subtitle line per card. Mouse and arrow keys, one selection, a message with `"index"`, sideways scrolling when full, and a dashed card with a text and an optional button while it is empty. With `AddCard()` its cards are `BChoiceCard`s (`SetPictureBeside()`), looking the same | A list the user reads row by row (that is `BListView` or `BSidebar`). A card with its own controls (that is `BCard`). One card the user clicks (that is `BActionCard`) | The Game controllers page in Settings, one card per controller. The Wallpaper page (with `BChoiceCard`s, #4996). Possible second users: Bluetooth devices, Sound outputs |
| `BColorDots` | `<ColorDots.h>` | A choice among a few colours, as round dots in one row: an accent, a solid desktop colour | A colour of one's own (that is `BColorPicker`). One colour shown alone (Haiku's `BPrivate::BColorPreview`) | The Theme page (accent). The Wallpaper page (Solid color) is the second user |
| `BColorPicker` | `<ColorPicker.h>` | A colour of one's own: a saturation and brightness field, a hue bar, a preview and Hex, applied at once | A short list of colours (that is `BColorDots`). The 32 by 8 grid with sliders (Haiku's `BColorControl`) | "Custom color…" on the Wallpaper page |
| `BSegmentedControl` | `<SegmentedControl.h>` | Two to five choices seen together, in one well: Light and Dark, the four alignments, the tabs of a side panel | A long list (a `BMenuField`). Pages with their own headings (a `BSidebar`) | The Theme page (Mode, Arrows). Writan is the second user |
| `BToolButton` | `<ToolButton.h>` | A button in a toolbar: a line glyph or a short label, flat at rest, on glass too; a toggle (bold), a colour bar (text colour) | The main action of a window (a `BAccentButton`). A button with a frame in a form (a `BButton`) | Writan's toolbar; Sendan's toolbar, with a picture beside the label (`BControl::SetIcon()`) |
| `BSettingsWindow` | `<SettingsWindow.h>` | A program's own settings window in the frame of R5's Settings: list, heading, page, Revert and Defaults | A page of the Settings program (that is a module, `distro/settings/ModuleAPI.md`) | Aomi. Writan is the second user |
| `BAdminLockBar` | `<AdminLock.h>` | The lock of a window whose settings belong to the whole machine: a label and an Unlock button that opens the administrator prompt; the window's views are gray while it is locked | A setting of the person's own, such as Theme or Appearance. The bar does not make the change: the program sends it to Sign in, which checks the grant | Time, Screen, Network, Printers and the other machine preferences |
| `BAboutPanel` | `<AboutPanel.h>` | A program's About window in the look of About R5 | The About R5 page itself (Settings, `about`). Haiku's `BAboutWindow`, which keeps its look | Device Manager. Writan is the second user |
| `BSourceListView`, `BSourceListItem` | `<SourceListView.h>` | The left column of a program that shows sources: groups that fold (an account, a chat folder), rows with a small icon, a label and a count (a mail folder, a channel), and gray headings between sections | The pages of a settings window (that is `BSidebar`, with bigger rows and one open category) | Sendan, the accounts, folders and queries. A chat program is the next user |
| `BSummaryListView`, `BSummaryListItem`, `BSummaryTitleView` | `<SummaryListView.h>` | A list of messages, chats or contacts: two lines a row (title and time, then a subject or the last message) or one in the compact layout, bold when new, an icon, small marks and a count badge, buttons on the row under the mouse, conversations that fold; column titles that sort | A table with many columns the user resizes (Haiku's `BColumnListView`). A plain list of names (`BListView`) | Sendan's message list. A chat program is the next user |
| `BChromeView`, `BChromeMenuBar`, `BToolSeparator`, `set_chrome_glass()` | `<ChromeView.h>` | The menu bar, toolbar, side column and status line of a window that shows glass behind them: a group with a hairline on one edge, a menu bar that draws only its titles on glass, the line between toolbar groups | The content of the window (a list, a page, a text view stays opaque) | Tracker's menu bar. Sendan's menu bar and toolbar. Writan's menu bar, toolbar, side panel, status line and find bar |
| `BRichTextView` | `<RichTextView.h>` | Formatted text a person writes to send: a mail, a chat message. Bold, italic, underline, font, size, colour, highlight, links, lists, pictures in the text, one alignment for the whole text, the spelling line; `GetHTML()` and `GetPlainText()` for sending, `GetContent()` for a draft | A document with pages and styles (that is the Document Kit and Writan). Plain text (Haiku's `BTextView`) | Sendan's compose window. A chat program is the next user |
| `BFormatBar` | `<FormatBar.h>` | The row of formatting controls over a `BRichTextView`, which follows the look at the caret | Writan's toolbar, which works on a `BDocument` | Sendan's compose window. A chat program is the next user |
| `BOverlayScrollBar` | `<OverlayScrollBar.h>` | A thin bar that floats over a view's own content (a web page, a document page) and fades out when the scrolling stops; wider when pointed at, dragged, a click beside the knob pages, Shift and a click jumps. Not a view: the content view draws it and passes it the mouse | A list (that is `BOverlayScrollView`). A scroll bar beside a form or a text (that is `BScrollBar` in a `BScrollView`) | Aomi's page (#5428) |
| `BOverlayScrollView` | `<OverlayScrollView.h>` | A list in Settings, or in a program's own settings: a `BScrollView` whose bars float over the list and show only while it scrolls or while the pointer is at the edge. For a `BListView`, a `BOutlineListView`, a group of rows, and a `BColumnListView` (with `B_NO_BORDER`) | A text (`BTextView`): that is a `BScrollView`. The list of pages at the left of Settings | Every list in Settings, and the device table of Media (#5661) |

Cards and the sidebar follow the control look: with R5 Modern (any look that asks for the R5 style) a card has corners of 8 and the sidebar's open category and selection are round and inset; with Haiku's and R5's controls they are as before. Nothing moves. See `docs/LIBR5.md`, "Following the controls".

## Functions

Not every part of the kit is a class. These are free functions in `BAppearanceKit`, the way Haiku has `ui_color()` beside its classes.

| Header | Use it for | Do not use it for | First user |
|---|---|---|---|
| `<WindowEffects.h>` | The user's window effects (`window_effects()` / `set_window_effects()` with `B_WINDOW_SHADOW`, `B_WINDOW_FROSTED_GLASS`, `B_WINDOW_ANIMATIONS`; `window_effect_strength()` / `set_window_effect_strength()` with Quiet, Balanced, Glassy), a glass background behind a program's own window or view (`set_window_glass()`, `set_view_glass()`), and round corners for a program's own window without a title tab (`set_window_corner_radius()`). The calls and an example are in `docs/LIBR5.md`, "Window effects" | `B_TRANSPARENT_COLOR`, which keeps meaning "do not erase". A program setting the user's choice: only Settings and the Appearance program call the two setters | The "Window effects" box on Look and feel, in Settings and in the Appearance program |
| `<R5UI.h>` menu field height | `r5_menu_field_set_frame_height()` (12 Dec 2026, #5321, `docs/LIBR5.md`, "Menu field height"): a `BMenuField` beside a `BTextField` or `BPasswordControl` with the same box, the height taken from the field's `GetFrameInsets()` | Setting the menu field's explicit height: that moves the view, not the box the look draws. Working out the focus ring by hand | Sendan's search row. Recovery's sign in |
| `<R5UI.h>` a date for a list | `r5_recent_date_string()` (29 Dec 2026, `docs/LIBR5.md`, "A date for a list"): "Today, 9:12 AM", "Yesterday, 6:05 PM", "Dec 4" in the person's own format | A place where the exact time matters: use `BDateTimeFormat` | Tracker's Modified and Created columns |
| `<R5UI.h>` round fills | `r5_fill_round_rect()` and `r5_fill_ellipse()` (9 Dec 2026, `docs/LIBR5.md`, "Round fills"): a round shape in the high color whose antialiased edge blends with what is under it, on a panel and on glass | A shape with a pattern or a gradient (use `BView`). A control's own frame: that is `be_control_look` | The libr5ui cards, notes and sidebar, the Settings pages, Login, Recovery, Writan, Aomi |
| `<Themes.h>` | Themes (23 Nov 2026, `docs/design/THEMING.md`): a `theme_info` with the parts (decorator, control look, scroll bars, Deskbar style, mode and accent, effects) and `get_theme()`, `set_theme()`, `find_theme()`, `save_theme()`, `remove_theme()`, `get_theme_colors()`. `set_theme()` switches every running program live. A theme is a saved combination of parts, not a drawing engine. The calls are in `docs/LIBR5.md`, "Themes" | A program's own look: a program follows every theme by drawing with `be_control_look` and naming colours with `ui_color()` (R5Book, Theming). Only Settings and test tools choose a theme | The Theme page in Settings |

```cpp
#include <WindowEffects.h>

MyWindow::MyWindow()
	: BWindow(BRect(100, 100, 500, 400), "Glass", B_TITLED_WINDOW, 0)
{
	BAppearanceKit::set_window_glass(this, true);
}
```

## System fonts follow live

Since 12 Dec 2026 (#5284) a change of the plain, bold or fixed system font in Settings › Appearance › Fonts reaches every running program without a restart. This is `libbe` behaviour, not a new call:

- app_server sends `B_FONTS_UPDATED` to every program, once for a row of changes (Defaults and Revert set three fonts; the message goes 100 ms after the first).
- `BApplication` reads the system fonts again. `be_plain_font`, `be_bold_font` and `be_fixed_font` then point to new `BFont` objects; the old objects stay valid for the life of the team, so a copy or a pointer a thread still holds keeps working.
- Each window walks its views before they get the message. A view whose font has the old family, style and size of one of the three system fonts takes the new family, style and size; its face, flags and spacing stay, and its layout is asked again (`InvalidateLayout()`). The text of a `BTextView` follows the same rule, run by run. A menu follows the menu font (`B_MENU_INFO_UPDATED`). Since 24 Dec 2026 a menu that was given one of the three system fonts, as the bar of a `BMenuField` is, follows that font like any other view, the default item margins of a menu follow the plain font, and a menu that was closed takes the fonts when it opens.
- A font a program chose stays, with one exception: a program that chose exactly the system font (the same family, style and size) is treated as using it and follows. That is accepted.
- What does not follow: sizes a program computed from `be_plain_font->Size()` and kept (a fixed frame, an icon size), and windows laid out with fixed frames instead of the layout API. Such a program handles `B_FONTS_UPDATED` itself, as the Appearance Kit classes do (`docs/LIBR5.md`), or needs a restart. The easiest way is one function that sets those sizes, called by the constructor and again for `B_FONTS_UPDATED`: `be_plain_font` is the new font by then, also in the view's own `MessageReceived()`. A page of Settings leaves it to the window (`SettingsRemadePage`, `distro/settings/ModuleAPI.md`).

## Adding a class

- Add it only when a program needs it and a second program will use it (`AGENTS.md`, LibR5). Do not add a class that only renames a `libbe` class.
- In the same change: the class in `distro/ui`, a section in `docs/LIBR5.md`, and a row in the table above.
- The ABI is fixed from the first release: a private data pointer, `_Reserved<Class>1`–`4` and `uint32 _reserved[4]`. New calls go at the end. A shipped call does not change.
- `Archive()` and `Instantiate()` work, so a replicant can use the class.
- Test it in the first program, in light and dark, at font size 12 and 18.
