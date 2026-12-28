# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""What a package provides and requires, for channel.json.

Used by publish-release.py and x1-channel.py. The update service reads the
lines with BPackageResolvable::SetToString() and
BPackageResolvableExpression::SetTo().
"""
from __future__ import annotations

import re

# "package list -i" writes the compatible version in its own way.
COMPATIBLE = re.compile(r" \(compatible >= ([^)]+)\)$")
PROVIDES = "\tprovides: "
REQUIRES = "\trequires: "


def script(tool: str) -> str:
    """Shell lines that print the info of every package in the folder."""
    return f"""for f in *.hpkg; do
echo "info $f"
{tool} list -i "$f"
done"""


def read(lines: list[str]) -> dict[str, dict[str, list[str]]]:
    """The lists of each package file, from the output of script()."""
    links: dict[str, dict[str, list[str]]] = {}
    current = None
    for line in lines:
        if line.startswith("info "):
            current = {"provides": [], "requires": []}
            links[line[5:].strip()] = current
        elif current is not None and line.startswith(PROVIDES):
            current["provides"].append(COMPATIBLE.sub(r" compat >= \1",
                line[len(PROVIDES):].rstrip()))
        elif current is not None and line.startswith(REQUIRES):
            current["requires"].append(line[len(REQUIRES):].rstrip())
    return links


def as_text(packages: list[dict]) -> str:
    """One line per name, provides and requires, for
    test-update-requirements.sh --list."""
    return "".join(f"package {package['name']}\n"
        + "".join(f"provides {line}\n" for line in package["provides"])
        + "".join(f"requires {line}\n" for line in package["requires"])
        for package in packages)


def name_of(text: str) -> str:
    """The name a provides or requires line is about."""
    return re.split(r"[ =<>!]", text.strip(), maxsplit=1)[0].lower()


def unmet(packages: list[dict]) -> list[str]:
    """Requirements whose name no package of the list provides. Versions are
    compared by the update service."""
    provided = {name_of(line) for package in packages
        for line in package["provides"]}
    return [f"{package['name']} needs {line}" for package in packages
        for line in package["requires"] if name_of(line) not in provided]
