#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the files Appsolutely fetches for R5's own apps.

HaikuDepot (and so Appsolutely) takes its app data as whole files from fixed
addresses on a depot server (docs/design/APPSOLUTELY.md, "What the store asks
of the depot server"). This script makes those files for R5's source from a
JSON list, so they can be served as plain files:

  __repository/all-en.json.gz            the R5 source
  __pkg/all-<sourceCode>-en.json.gz      title, summary, description, size,
                                         categories, screenshots
  __pkgicon/all.tar.gz                   hicn/<name>/icon.hvif
  __pkgscreenshot/<code>.png             the screenshots

The format follows haiku/src/apps/haikudepot/server/schema/dumpexport*.json:
{"info": {...}, "items": [...]}. Output is the same for the same input
(fixed timestamps, gzip and tar without dates).

The apps are those with the role "app" in distro/packages/packages.sha256; the
script stops when distro/appsolutely/apps.json has another list. Version and
size come from the package itself (--packages, checked against that sha256).

The screenshots show what the program draws, without its tab, window frame or
the desktop (docs/design/APPSOLUTELY.md, L10 and L27). "card" is the piece of
the first one that the store shows on a card, in a list and in the banner:
left, top, width and height in its pixels. With "whole" true the piece is shown
whole, such as the board of a game; false fills the place from the piece's top.
Without "card" the store takes the whole screenshot from its top.

An icon is an .hvif or .rdef file of this repository, "r5-apps:<path>": such a
file of the repository r5-apps, checked out at --apps DIR, or "archive:<name>":
the icon a port keeps from its upstream archive, which this repository does not
store. Its build script leaves it in WORK, and --icons DIR has it as
<name>.rdef.

Usage: scripts/appsolutely-pages.py --icons DIR [--apps DIR] [--packages DIR]
           [--input FILE] [--output DIR] [--check]
"""

import argparse
import datetime
import gzip
import hashlib
import io
import json
import pathlib
import re
import struct
import sys
import tarfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_INPUT = ROOT / "distro/appsolutely/apps.json"
DEFAULT_OUTPUT = ROOT / "generated/appsolutely-pages"
DEFAULT_PACKAGES = ROOT / "distro/packages/x86_64"
PINS = ROOT / "distro/packages/packages.sha256"
AGENT = "r5-appsolutely-pages"
AGENT_VERSION = "2"


def millis(iso):
	if len(iso) == 10:
		iso += "T12:00:00Z"
	when = datetime.datetime.fromisoformat(iso.replace("Z", "+00:00"))
	return int(when.timestamp() * 1000)


def iso_text(ms):
	when = datetime.datetime.fromtimestamp(ms / 1000, datetime.timezone.utc)
	return when.strftime("%Y-%m-%d %H:%M:%S")


def info(ms):
	return {
		"createTimestamp": ms,
		"createTimestampIso": iso_text(ms),
		"dataModifiedTimestamp": ms,
		"dataModifiedTimestampIso": iso_text(ms),
		"agentVersion": AGENT_VERSION,
		"agent": AGENT,
	}


def hvif_bytes(path):
	"""The HVIF icon of a .hvif file, or the vector_icon of an .rdef file."""
	data = path.read_bytes()
	if path.suffix == ".hvif":
		result = data
	else:
		text = data.decode("utf-8")
		match = re.search(r"resource\s+vector_icon\s*(?:array\s*)?\{(.*?)\}", text, re.S)
		if match is None:
			raise SystemExit(f"{path}: no vector_icon resource")
		result = bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]*)"', match.group(1))))
	if result[:4] != b"ncif":
		raise SystemExit(f"{path}: not an HVIF icon")
	return result


def png_size(data, path):
	if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
		raise SystemExit(f"{path}: not a PNG")
	return struct.unpack(">II", data[16:24])


def app_packages(folder):
	"""{name: (version, revision, size)} of every package with the role app."""
	result = {}
	for line in PINS.read_text(encoding="utf-8").splitlines():
		fields = line.split("\t")
		if line.startswith("#") or len(fields) != 3 or fields[2] != "app":
			continue
		name, version, revision, _ = fields[0].rsplit("-", 3)
		data = (folder / fields[0]).read_bytes()
		if hashlib.sha256(data).hexdigest() != fields[1]:
			raise SystemExit(f"{fields[0]}: not the package in {PINS.name}")
		result[name] = (version, int(revision), len(data))
	return result


def split_version(text):
	parts = text.split(".")
	result = {"major": parts[0]}
	if len(parts) > 1:
		result["minor"] = parts[1]
	if len(parts) > 2:
		result["micro"] = ".".join(parts[2:])
	return result


def gzip_json(value):
	raw = json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
	out = io.BytesIO()
	with gzip.GzipFile(fileobj=out, mode="wb", mtime=0, filename="") as stream:
		stream.write(raw)
	return out.getvalue()


def card_part(card, shot, name):
	"""The fields for the piece of the first screenshot that cards show."""
	left, top, width, height = (card[key] for key in ("left", "top", "width", "height"))
	if (left < 0 or top < 0 or width < 1 or height < 1
			or left + width > shot["width"] or top + height > shot["height"]):
		raise SystemExit(f"{name}: the card's piece is outside the screenshot")
	return {"partLeft": left, "partTop": top, "partWidth": width,
		"partHeight": height, "partWhole": card["whole"]}


def build(source, packages, icon_folder, apps_folder=None):
	"""Return {relative path: bytes} for every output file."""
	names = {app["name"] for app in source["apps"]}
	if names != set(packages):
		raise SystemExit("not the same apps as in packages.sha256: "
			+ ", ".join(sorted(names ^ set(packages))))
	repo = source["repository"]
	stamp = millis(source["timestamp"])
	files = {}

	files["__repository/all-en.json.gz"] = gzip_json({
		"info": info(stamp),
		"items": [{
			"code": repo["code"],
			"name": repo["name"],
			"description": repo["description"],
			"informationUrl": repo["informationUrl"],
			"repositorySources": [{
				"code": repo["sourceCode"],
				"identifier": repo["identifier"],
				"repoInfoUrl": repo["repoInfoUrl"],
				"architectureCode": repo["architectureCode"],
				"extraIdentifiers": [],
				"repositorySourceMirrors": [{
					"countryCode": "ZZ",
					"baseUrl": repo["baseUrl"],
					"description": repo["name"],
					"isPrimary": True,
				}],
			}],
		}],
	})

	items = []
	icons = {}
	for app in source["apps"]:
		name = app["name"]
		released = millis(app["released"])
		number, revision, size = packages[name]
		shots = []
		for index, shot in enumerate(app["screenshots"], 1):
			path = ROOT / shot
			data = path.read_bytes()
			width, height = png_size(data, path)
			# The name of the file, and not its place in the list: the store
			# keeps a picture under its code, so a changed one needs another.
			if re.fullmatch(re.escape(name) + r"-\d+", path.stem) is None:
				raise SystemExit(f"{path}: a screenshot of {name} is called "
					f"{name}-<number>.png")
			code = f"{repo['code']}-{path.stem}"
			files[f"__pkgscreenshot/{code}.png"] = data
			shots.append({"code": code, "length": len(data), "height": height,
				"width": width, "ordering": index})
		if "card" in app:
			shots[0].update(card_part(app["card"], shots[0], name))
		version = {
			"createTimestamp": released,
			"modifyTimestamp": released,
			**split_version(number),
			"revision": revision,
			"architectureCode": repo["architectureCode"],
			"title": app["title"],
			"summary": app["summary"],
			"description": app["description"],
			"payloadLength": size,
		}
		items.append({
			"name": name,
			"createTimestamp": released,
			"modifyTimestamp": released,
			"isDesktop": app["desktop"],
			"isNativeDesktop": app["desktop"],
			"prominenceOrdering": app["prominence"],
			"hasChangelog": False,
			"pkgScreenshots": shots,
			"pkgCategories": [{"code": code} for code in app["categories"]],
			"pkgVersions": [version],
		})
		icon = app["icon"]
		if icon.startswith("archive:"):
			icons[name] = hvif_bytes(icon_folder / (icon[8:] + ".rdef"))
		elif icon.startswith("r5-apps:"):
			if apps_folder is None:
				raise SystemExit(f"{name}: its icon is in r5-apps; give a "
					"checkout of it with --apps")
			icons[name] = hvif_bytes(apps_folder / icon[8:])
		else:
			icons[name] = hvif_bytes(ROOT / icon)

	files[f"__pkg/all-{repo['sourceCode']}-en.json.gz"] = gzip_json(
		{"info": info(stamp), "items": items})

	tar_data = io.BytesIO()
	with tarfile.open(fileobj=tar_data, mode="w", format=tarfile.USTAR_FORMAT) as tar:
		for name in sorted(icons):
			entry = tarfile.TarInfo(f"hicn/{name}/icon.hvif")
			entry.size = len(icons[name])
			entry.mtime = 0
			entry.mode = 0o644
			tar.addfile(entry, io.BytesIO(icons[name]))
	out = io.BytesIO()
	with gzip.GzipFile(fileobj=out, mode="wb", mtime=0, filename="") as stream:
		stream.write(tar_data.getvalue())
	files["__pkgicon/all.tar.gz"] = out.getvalue()
	return files


def main():
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--input", type=pathlib.Path, default=DEFAULT_INPUT)
	parser.add_argument("--output", type=pathlib.Path, default=DEFAULT_OUTPUT)
	parser.add_argument("--packages", type=pathlib.Path, default=DEFAULT_PACKAGES)
	parser.add_argument("--icons", type=pathlib.Path, required=True)
	parser.add_argument("--apps", type=pathlib.Path,
		help="a checkout of r5-operating-system/r5-apps")
	parser.add_argument("--check", action="store_true",
		help="build in memory and report, write nothing")
	args = parser.parse_args()

	source = json.loads(args.input.read_text(encoding="utf-8"))
	files = build(source, app_packages(args.packages), args.icons,
		args.apps)
	if args.check:
		for path in sorted(files):
			print(f"{len(files[path]):>9}  {path}")
		print(f"{len(source['apps'])} apps, {len(files)} files")
		return 0
	for path, data in files.items():
		target = args.output / path
		target.parent.mkdir(parents=True, exist_ok=True)
		target.write_bytes(data)
	print(f"wrote {len(files)} files for {len(source['apps'])} apps to {args.output}")
	return 0


if __name__ == "__main__":
	sys.exit(main())
