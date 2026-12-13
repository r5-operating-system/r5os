# Settings: Tracker (13 Dec 2026)

The mockup the owner approved for the Settings page Tracker and the file name extension setting (#4984). The page itself is described in `docs/SETTINGS.md`, "Tracker".

| File | What it shows |
|---|---|
| `tracker.html` | The page, with buttons for light or dark, glass (GPU) or no GPU, and the tab |
| `windows-light-glass.png` | Windows tab, light, glass |
| `windows-dark-flat.png` | Windows tab, dark, without a GPU |
| `disks-light-flat.png` | Volume icons and Disk mount, shown side by side only to save a picture; on the page they are two tabs |

The owner's choices (13 Dec 2026):

1. A hidden extension stays hidden while renaming: the person types the name, the extension is added back.
2. A file whose name looks like another type (`photo.jpg.exe`) always shows its whole name.
3. Extensions are hidden by default.
4. The page is Personalization › Tracker, "Choose how files and folders are shown".
5. Tracker's own Settings… items open this page. The empty-tab fault of Settings pages is fixed in `BTabView`.
6. After a check of the shared libraries: the tabs are libr5ui's `BSegmentedControl` over a card layout (as Writan's side panel), not the Haiku tabs of the picture, and the colours use libr5ui's `BColorPicker`.

The Desktop tab in the picture shows check boxes; the page keeps Tracker's own two choices (Show Disks icon or Show volumes on Desktop) as radio buttons.
