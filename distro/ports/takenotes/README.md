<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# TakeNotes for R5

TakeNotes by Ilio Catallo, Stefano Celentano, Eleonora Ciceri and HaikuArchives, enhanced for R5 Operating System. The program is written again: no code of TakeNotes 1.5 is in it. The name, the idea and the icons come from TakeNotes.

| File | What it is |
|---|---|
| `takenotes.ref` | the source archive with its sha256, and the HaikuPorts recipe that the package takes the place of |
| `src/NoteRules.cpp` | file names, addresses in a text, and the old list of links; plain C++ |
| `src/NoteFile.cpp` | reads and writes a note, and moves it to the Trash |
| `src/NoteIndex.cpp` | the settings, and which notes have an alarm or belong to a program |
| `src/NoteWindow.cpp`, `NoteText.cpp`, `PaperViews.cpp` | the sticky note |
| `src/SideWindows.cpp` | the windows for the alarm, the tags, a link and the color |
| `src/NoteView.cpp` | a note on the desktop; Tracker loads it from the program |
| `src/DeskbarItem.cpp` | the item in the Deskbar, which watches the alarms; Deskbar loads it from the program |
| `../../apps/sendan/DateTimeView.cpp` | the calendar with the time, shared with Sendan |
| `tests/run.sh` | tests `NoteRules.cpp` on the build computer |
| `locales/` | the translations |
| `build-takenotes.sh` | builds the package, in WSL, after a Haiku build |

## Where things are kept

A note is a file in the folder Notes in your Documents, or wherever you save it. It is a flattened `BMessage` with the text as `BRichTextView::GetContent()` gives it, and the color. The tags, the alarm and the place of the window are attributes, with the names TakeNotes already used. Notes of TakeNotes 1.5 open, and become the new format when you change them. After that, 1.5 cannot read them.

The settings are in `~/config/settings/TakeNotes`: `settings`, and `index` with the alarms and the programs. The index is needed because an alarm has to ring while the note is closed.

## When a note is saved

One second after a change, and when the window loses the focus or closes. An empty new note makes no file. The file gets the name of the first line and follows it while that first window is open, until somebody gives it another name.

A save never replaces a file that is not this note. When another file has the name, the note gets a number behind its name. When the file is gone, the next change makes it again. When a save fails, the note says "Not saved", tries again every 30 seconds, and asks before it closes.

## Alarms

The item in the Deskbar looks every 10 seconds. When the time has come it starts TakeNotes, which shows a notification and opens the note without taking the keyboard. Setting an alarm puts the item in the Deskbar. Without the item no alarm rings, so removing it warns first. An alarm that passed while the computer was off rings when the Deskbar starts.

## Indexes

Tracker can only search for a tag when the disk has an index for it, and only root can make one. The package has a post-install script that makes `TAKENOTES:tagone`, `tagtwo` and `tagthree` on the start disk (`mkindex -d /boot`). A note that already had tags before the package was installed is not in the index until its tags are written again.
