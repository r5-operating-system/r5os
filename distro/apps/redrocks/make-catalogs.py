#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The catalogs of Red Rocks' package.

  make-catalogs.py <repo root> <en.catkeys> <out>

Turns locales/<language>.po beside this script into <out>/<language>.catkeys,
with the readers of scripts/catalogs.py. The image build does not do this,
because Red Rocks is not on the image. A text without a translation stays
English and is counted; a translation of a text that is gone stops the build.
"""

import sys
from pathlib import Path


def main():
    root, english, out = (Path(p) for p in sys.argv[1:4])
    sys.path.insert(0, str(root / "scripts"))
    import catalogs

    header, entries = catalogs.read_catkeys(english)
    texts = catalogs.po_texts(entries)
    known = {(context, source) for context, source, _ in texts}
    out.mkdir(parents=True, exist_ok=True)
    for path in sorted((Path(__file__).parent / "locales").glob("*.po")):
        _, translations = catalogs.read_po(path)
        gone = sorted(set(translations) - known)
        if gone:
            raise SystemExit(f"{path}: not in the program: {gone}")
        result = [fields[:3] + [catalogs.catkeys_escape(
                translations[(context, source)][0])]
            for (context, source, _), fields in zip(texts, entries)
            if catalogs.is_done(translations, context, source)]
        catalogs.write_catkeys(out / f"{path.stem}.catkeys",
            ["1", catalogs.LANGUAGE_NAMES[path.stem], header[2], header[3]],
            result)
        print(f"{path.stem}: {len(result)} texts, "
            f"{len(texts) - len(result)} in English")


if __name__ == "__main__":
    main()
