<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Mr. Peeps for R5

Mr. Peeps! by Jon Yoder (DarkWyrm), enhanced for R5 Operating System. The program is written again: no code or picture of Mr. Peeps! 1.2 is in it. The name, the idea and the names of the fields in the files come from Mr. Peeps!.

| File | What it is |
|---|---|
| `mrpeeps.ref` | where Mr. Peeps! is, and the HaikuPorts recipe that the package takes the place of |
| `src/PersonFields.cpp` | the fields, groups, names, addresses and the vCard; plain C++ |
| `src/PersonFile.cpp` | reads and writes the file of a person, and the picture in it |
| `src/PersonPicture.cpp` | the round picture and the rows of the list |
| `src/PersonPane.cpp` | the card and the form |
| `src/PeepsWindow.cpp` | the window |
| `tests/run.sh` | tests `PersonFields.cpp` on the build computer |
| `locales/` | the translations |
| `build-mrpeeps.sh` | builds the package, in WSL, after a Haiku build |

## The files

A person is a file in `people` in the person's home, of the type `application/x-person`. Haiku's People and Sendan use the same files. Every field is an attribute, and the picture is the content of the file, as in People. A file that was opened from another folder stays there.

People writes a mobile number as `META:mphone` and Mr. Peeps! as `META:cell`. This version reads both and writes the first. When a file has `META:cell` too, it gets the same number.

The type itself is not changed. People and Tracker show the fields that the type names, so a birthday is in the file, but there is no column for it in Tracker.

The file has the name of the person and goes along when that name changes, unless somebody gave the file another name.

## Saving

There is no Save. What is typed in the form is written one second after the last letter, and with Done, another person or closing the window. A new person has a file from the first letter on; without one there is no file.

A picture is saved as JPEG, at most 512 pixels wide or high.

## What is different

- What is typed stays as it is. Mr. Peeps! made American phone numbers and dates of it.
- The four services that no longer exist (ICQ, MSN, Yahoo, AIM) are only shown for a person who has them filled in.
- A mail opens in the mail program and a website in the browser that the system uses. The addresses go there as data. Mr. Peeps! put them in a shell command, so an address in a file from somebody else could run a program.
- vCard 3.0, for one person or for the list that is shown. A vCard cannot be read back in.
