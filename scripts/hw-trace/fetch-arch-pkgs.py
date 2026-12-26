#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Downloads Arch Linux packages for an offline live system.

	fetch-arch-pkgs.py --iso archlinux-YYYY.MM.DD-x86_64.iso --out DIR PKG...

Takes the repositories of the ISO's date from archive.archlinux.org (core
and extra), resolves the dependencies, leaves out what the ISO already has
(its arch/pkglist.x86_64.txt), and downloads each package with its .sig,
checking the SHA-256 the repository lists. The live system checks the
signatures with pacman-key before it installs anything (capture-laptop.sh).
"""

import argparse
import hashlib
import io
import os
import re
import struct
import sys
import tarfile
import urllib.request

ARCHIVE = "https://archive.archlinux.org/repos/%s/%s/os/x86_64/"
REPOS = ("core", "extra")


def norm(name):
	"""ISO 9660 names are upper case and may have their dots mangled."""
	return re.sub(r"[^a-z0-9]", "", name.lower())


def iso_file(iso, wanted):
	"""Reads one file from an ISO 9660 image (plain names, no Rock Ridge)."""
	with open(iso, "rb") as f:
		def sector(n, count=1):
			f.seek(n * 2048)
			return f.read(2048 * count)

		pvd = sector(16)
		if pvd[1:6] != b"CD001":
			return None
		root = pvd[156:190]
		loc, size = struct.unpack_from("<I", root, 2)[0], \
			struct.unpack_from("<I", root, 10)[0]
		for part in wanted.split("/"):
			data = sector(loc, (size + 2047) // 2048)
			found = None
			off = 0
			while off < len(data):
				n = data[off]
				if n == 0:
					off = (off // 2048 + 1) * 2048
					continue
				rec = data[off:off + n]
				name = rec[33:33 + rec[32]].decode("ascii", "replace")
				if norm(name.split(";")[0]) == norm(part):
					found = (struct.unpack_from("<I", rec, 2)[0],
						struct.unpack_from("<I", rec, 10)[0])
					break
				off += n
			if not found:
				return None
			loc, size = found
		f.seek(loc * 2048)
		return f.read(size)


def iso_installed(iso):
	for path in ("arch/pkglist.x86_64.txt", "arch/pkglist_x86_64.txt",
			"arch/pkglist.txt"):
		data = iso_file(iso, path)
		if data:
			names = set()
			for line in data.decode().splitlines():
				if line.strip():
					names.add(line.split()[0])
			return names
	return None


def fetch(url):
	req = urllib.request.Request(url, headers={"User-Agent": "r5-trace-stick"})
	with urllib.request.urlopen(req, timeout=120) as r:
		return r.read()


def read_db(date, repo):
	"""name -> {filename, sha256, depends, provides} of one repository."""
	base = ARCHIVE % (date, repo)
	data = fetch(base + repo + ".db")
	pkgs = {}
	with tarfile.open(fileobj=io.BytesIO(data)) as tar:
		for m in tar.getmembers():
			if not m.name.endswith("/desc"):
				continue
			fields = {}
			key = None
			for line in tar.extractfile(m).read().decode().splitlines():
				if line.startswith("%") and line.endswith("%"):
					key = line.strip("%")
					fields[key] = []
				elif line and key:
					fields[key].append(line)
			name = fields["NAME"][0]
			pkgs[name] = {
				"repo": repo, "base": base,
				"filename": fields["FILENAME"][0],
				"sha256": fields.get("SHA256SUM", [""])[0],
				"depends": fields.get("DEPENDS", []),
				"provides": fields.get("PROVIDES", []),
			}
	return pkgs


def bare(dep):
	return re.split(r"[<>=]", dep, maxsplit=1)[0]


def main():
	p = argparse.ArgumentParser()
	p.add_argument("--iso", required=True)
	p.add_argument("--out", required=True)
	p.add_argument("--dry-run", action="store_true",
		help="only list what would be downloaded")
	p.add_argument("packages", nargs="+")
	a = p.parse_args()
	m = re.search(r"archlinux-(\d{4})\.(\d{2})\.(\d{2})", os.path.basename(a.iso))
	if not m:
		sys.exit("the ISO name has no date (archlinux-YYYY.MM.DD-x86_64.iso)")
	date = "/".join(m.groups())
	have = iso_installed(a.iso)
	if have is None:
		sys.exit("no arch/pkglist.x86_64.txt in the ISO")
	print("ISO has %d packages; repositories of %s" % (len(have), date))
	db = {}
	for repo in REPOS:
		db.update({k: v for k, v in read_db(date, repo).items() if k not in db})
	provides = {}
	for name, info in db.items():
		for prov in info["provides"]:
			provides.setdefault(bare(prov), name)
	have_provides = set(have)
	for name in have:
		if name in db:
			have_provides.update(bare(x) for x in db[name]["provides"])
	want = []
	todo = list(a.packages)
	seen = set()
	while todo:
		dep = bare(todo.pop())
		if dep in seen or dep in have_provides:
			continue
		seen.add(dep)
		name = dep if dep in db else provides.get(dep)
		if not name:
			sys.exit("cannot resolve %s" % dep)
		if name in have or name in want:
			continue
		want.append(name)
		todo.extend(db[name]["depends"])
	if a.dry_run:
		print("would download: %s" % " ".join(sorted(want)))
		return
	os.makedirs(a.out, exist_ok=True)
	total = 0
	for name in sorted(want):
		info = db[name]
		fn = info["filename"]
		data = fetch(info["base"] + fn)
		if info["sha256"] and hashlib.sha256(data).hexdigest() != info["sha256"]:
			sys.exit("SHA-256 mismatch: %s" % fn)
		with open(os.path.join(a.out, fn), "wb") as f:
			f.write(data)
		with open(os.path.join(a.out, fn + ".sig"), "wb") as f:
			f.write(fetch(info["base"] + fn + ".sig"))
		total += len(data)
		print("%-8s %s" % (info["repo"], fn))
	print("%d packages, %.1f MB, in %s" % (len(want), total / 1e6, a.out))


if __name__ == "__main__":
	main()
