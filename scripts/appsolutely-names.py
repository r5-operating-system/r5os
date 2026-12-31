#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the names that an app from another maker cannot take.

The check of the repository appsolutely-apps (check/check.py) runs without this
repository and without the network, so it has the names in a file, one per
line: check/names.txt. They come from

  the packages of HaikuPorts: the names and what they provide (app:, cmd:,
	lib:), from the repository file of HaikuPorts;
  the apps of R5's own source: distro/appsolutely/apps.json;
  the programs and libraries of R5 itself: the names of the source folders and
	the libraries that the Jamfiles build.

Run it again before a round of new apps, and commit the file there.

Usage: scripts/appsolutely-names.py OUTPUT [--repo FILE]

--repo is a HaikuPorts repository file that is on this computer already.
"""

import argparse
import importlib.util
import json
import pathlib
import re
import subprocess
import tempfile
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
CURRENT = "https://eu.hpkg.haiku-os.org/haikuports/master/x86_64/current/repo"
PROGRAMS = ("haiku/src/apps/", "haiku/src/preferences/", "haiku/src/servers/",
	"distro/apps/", "distro/games/")
KINDS = ("app:", "cmd:", "lib:")


def reader():
	"""The reader of package files that R5 has already."""
	path = ROOT / "scripts/check-package-requires.py"
	spec = importlib.util.spec_from_file_location("check_package_requires", path)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


def git(*arguments):
	return subprocess.run(["git", "-C", str(ROOT), *arguments], check=True,
		capture_output=True, text=True, encoding="utf-8").stdout


def haikuports_names(path):
	packages = reader()
	for attributes in packages.packages_in(path):
		package = packages.Package(attributes, "HaikuPorts")
		for name, _ in package.provides:
			# devel: names follow the libraries.
			if ":" not in name or name.startswith(KINDS):
				yield name


def r5_names():
	source = json.loads((ROOT / "distro/appsolutely/apps.json").read_text(
		encoding="utf-8"))
	for app in source["apps"]:
		yield app["name"]
		yield "app:" + app["title"]
	for folder in PROGRAMS:
		for entry in git("ls-tree", "-d", "--name-only", "HEAD",
				folder).splitlines():
			yield "app:" + entry.rsplit("/", 1)[1]
	jamfiles = git("grep", "-h", "-o", "-E", r"\blib[a-z0-9_+]+\.so\b", "HEAD",
		"--", "haiku/src/kits", "haiku/src/libs", "haiku/src/system/libroot",
		"haiku/src/system/libnetwork", "distro/**/Jamfile")
	for library in jamfiles.splitlines():
		yield "lib:" + library.removesuffix(".so")


def main():
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("output", type=pathlib.Path)
	parser.add_argument("--repo", type=pathlib.Path)
	args = parser.parse_args()

	with tempfile.TemporaryDirectory() as work:
		repo = args.repo
		if repo is None:
			repo = pathlib.Path(work) / "haikuports.repo"
			with urllib.request.urlopen(CURRENT, timeout=60) as response:
				repo.write_bytes(response.read())
		names = set(haikuports_names(repo)) | set(r5_names())

	names = sorted({re.sub(r"\s+", "_", name.strip().lower()) for name in names})
	header = ("# Names that are taken: packages, programs (app:), commands (cmd:)\n"
		"# and libraries (lib:) of R5 Operating System and HaikuPorts.\n"
		"# Written by scripts/appsolutely-names.py in r5os. Do not edit by hand.\n")
	args.output.write_bytes((header + "\n".join(names) + "\n").encode("utf-8"))
	print(f"wrote {len(names)} names to {args.output}")


if __name__ == "__main__":
	main()
