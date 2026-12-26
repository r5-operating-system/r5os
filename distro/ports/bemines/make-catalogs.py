#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The catalogs of BeMines for R5, and of Red Rocks.

  make-catalogs.py <en.catkeys> <BeMines' src/locales> <locales> <out>

<en.catkeys> has the texts of R5's version. A text that BeMines 1.2.1 has
too keeps the translation BeMines' translators made, whatever window it was
in. locales/<language>.tsv has R5's translations of the other texts, one
"English<tab>translation" per line, escaped as in a .catkeys file. A text
without one stays English. Writes <out>/<language>.catkeys. Red Rocks has only
translations of its own and gives - for BeMines' folder.
"""

import sys
from pathlib import Path

ELLIPSIS = "\u2026"
NAMES = {"de": "german", "fr": "french", "nl": "dutch; flemish"}


def lines(path):
    return path.read_text(encoding="utf-8").replace("\r", "").split("\n")


def main():
    english, upstream, own, out = (Path(p) for p in sys.argv[1:5])
    header, *rows = lines(english)
    signature, fingerprint = header.split("\t")[2:4]
    rows = [row.split("\t")[:3] for row in rows if row]

    names, texts = dict(NAMES), {}
    for path in sorted(upstream.glob("*.catkeys")):
        first, *entries = lines(path)
        language = path.stem.replace("-", "_")
        names[language] = first.split("\t")[1]
        table = texts.setdefault(language, {})
        for entry in entries:
            fields = entry.split("\t")
            if len(fields) == 4 and fields[3]:
                table.setdefault(fields[0], fields[3])
    for path in sorted(own.glob("*.tsv")):
        table = texts.setdefault(path.stem, {})
        for number, line in enumerate(lines(path), 1):
            if not line or line.startswith("#"):
                continue
            fields = line.split("\t")
            if len(fields) != 2 or not all(fields):
                raise SystemExit(f"{path}:{number}: expected two fields")
            if not any(row[0] == fields[0] for row in rows):
                raise SystemExit(f"{path}:{number}: the program has no text "
                    f"{fields[0]!r}")
            table[fields[0]] = fields[1]

    out.mkdir(parents=True, exist_ok=True)
    for language, table in sorted(texts.items()):
        result = []
        missing = 0
        for text, context, comment in rows:
            found = table.get(text)
            if found is None and text.endswith(ELLIPSIS):
                found = table.get(text[:-1])
                if found is not None:
                    found += ELLIPSIS
            if found is None:
                missing += 1
                continue
            result.append("\t".join((text, context, comment, found)))
        (out / f"{language}.catkeys").write_text("\n".join(
            ["\t".join(("1", names[language], signature, fingerprint))]
            + result) + "\n", encoding="utf-8", newline="\n")
        print(f"{language}: {len(result)} texts, {missing} in English")


if __name__ == "__main__":
    main()
