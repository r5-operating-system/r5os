#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the file types that only Tracker described (docs/ICONS.md, "Icons
of file types"; issue #5778).

Tracker writes these four types into an account when they have no icon or
description (TTracker::InitMimeTypes() in TrackerInitialState.cpp). They were
not in the system's file type database, so an account never got a new icon.
Each file in distro/mime_db has the same words as that function and the icon
from TrackerIcons.rdef. Run it again after a change to one of those icons.

    python scripts/generate-tracker-type-files.py           write the files
    python scripts/generate-tracker-type-files.py --check   compare, status 1 if one differs
"""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
ICONS = ROOT / "distro/desktop/src/kits/tracker/TrackerIcons.rdef"
MIME_DB = ROOT / "distro/mime_db/application"

HAIKU = "Haiku, Inc."
BE = "1991-2000 Be Incorporated"
R5 = "2026 R5 Operating System Contributors"
OPEN_TRACKER = "LicenseRef-OpenTracker"
TRACKER = "application/x-vnd.Be-TRAK"
PRINTERS = "application/x-vnd.Be-PRNT"

# type, icon, short and long description, preferred application, copyright
# holders and license of the icon
TYPES = (
	("application/octet-stream", "R_FileIcon", "Generic file",
		"Generic document file.", TRACKER, (BE, HAIKU), OPEN_TRACKER),
	("application/x-vnd.Be-root", "R_RootIcon", "Be Root", "File system root.",
		TRACKER, (R5, HAIKU), "MIT"),
	("application/x-vnd.Be.printer", "R_GenericPrinterIcon", "Printer",
		"Printer queue.", TRACKER, (R5,), "MIT"),
	("application/x-vnd.Be.printer-spool", "R_SpoolFileIcon", "Printer spool",
		"Printer spool file.", PRINTERS, (BE, HAIKU), OPEN_TRACKER),
)

# type: the columns Tracker shows (ExtraAttributeLazyInstaller in the same
# function): name, public name, type, editable, width, alignment
B_ALIGN_LEFT, B_ALIGN_RIGHT = 0, 1
COLUMNS = {
	"application/x-vnd.Be.printer-spool": (
		("_spool/Page Count", "Page count", "LONG", False, 40, B_ALIGN_RIGHT),
		("_spool/Description", "Description", "TEXT", True, 100, B_ALIGN_LEFT),
		("_spool/Printer", "Printer name", "TEXT", False, 80, B_ALIGN_LEFT),
		("_spool/MimeType", "Job creator type", "TEXT", False, 60, B_ALIGN_LEFT),
	),
}


def column_resource(mime: str) -> str:
	columns = COLUMNS.get(mime)
	if columns is None:
		return ""
	rows = [f'"attr:name" = "{column[0]}"' for column in columns]
	rows += [f'"attr:public_name" = "{column[1]}"' for column in columns]
	rows += [f"\"attr:type\" = '{column[2]}'" for column in columns]
	rows += ['"attr:viewable" = true' for column in columns]
	rows += [f'"attr:editable" = {str(column[3]).lower()}' for column in columns]
	rows += [f'"attr:width" = {column[4]}' for column in columns]
	rows += [f'"attr:alignment" = {column[5]}' for column in columns]
	rows.append(f'"type" = "{mime}"')
	return ('\nresource(6, "META:ATTR_INFO") message(233) {\n\t'
		+ ",\n\t".join(rows) + "\n};\n")


def icon_rows(name: str) -> str:
	text = ICONS.read_text(encoding="utf-8")
	found = re.search(r"^resource\(%s\) #'VICN' array \{\n(.*?)^\};" % name, text, re.S | re.M)
	if found is None:
		raise SystemExit(f"{ICONS.name}: no {name}")
	return found.group(1)


def wanted_text(mime, icon, short, long, application, holders, license) -> str:
	holder_lines = "".join(f"// SPDX-FileCopyrightText: {holder}\n" for holder in holders)
	return f"""{holder_lines}// SPDX-License-Identifier: {license}
//
// {mime}, as Tracker installs it, with {icon}.
// Written by scripts/generate-tracker-type-files.py; do not edit by hand.

resource(0, "BEOS:TYPE") #'MIMS' "application/x-vnd.Be-meta-mime";

resource(1, "META:TYPE") "{mime}";

resource(2, "META:S:DESC") #'MSDC' "{short}";

resource(3, "META:L:DESC") #'MLDC' "{long}";

resource(4, "META:PREF_APP") #'MSIG' "{application}";

resource(5, "META:ICON") #'VICN' array {{
{icon_rows(icon)}}};
{column_resource(mime)}"""


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for entry in TYPES:
		# the database has its file names in lower case
		path = MIME_DB / entry[0].split("/")[1].lower()
		text = wanted_text(*entry)
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{path.name}: " + ("current" if live == text
				else "differs; run scripts/generate-tracker-type-files.py"))
			status |= live != text
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{path.name}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
