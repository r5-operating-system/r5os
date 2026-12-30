#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Put intel_gpu, R5's driver with Intel's own core, in the build of the system.

    apply-gpu-maker.py HAIKU_TREE

Linux's source is not in this repository. The first time this fetches the
pinned release from kernel.org, checks its SHA-256 and unpacks only the files
on docs/design/gpu-linux-core/i915-7.3.11.tsv, all under a free licence. They
stay in ~/src/linux-7.3.11 (or R5_LINUX_CORE), so the next build fetches
nothing. A source that cannot be had, or a wrong checksum, stops the apply.

Then it copies what R5 has of the driver to
src/add-ons/kernel/drivers/graphics/intel_gpu in the Haiku tree. The Jamfile
there builds the driver with check-linux-layer-haiku.sh, against the kernel of
the same build. The file "inputs" there has a checksum of everything that goes
into it, so jam builds the driver again when one of them changed.
"""
import hashlib
import os
import pathlib
import shutil
import subprocess
import sys
import urllib.request

VERSION = "7.3.11"
URL = "https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-%s.tar.xz" % VERSION
# as in kernel.org's sha256sums.asc
SHA256 = "8113b22d40f3b971283e134e5c666b3ad7f3874d9c1e9bbc0356ca3ff6cfc65e"

ROOT = pathlib.Path(__file__).resolve().parents[1]
NOTICES = "LICENSES/Linux-graphics-core-Intel.txt"
# files of others in R5's part
OTHERS = "distro/third_party/linux-layer"
LIST = "docs/design/gpu-linux-core/i915-%s.tsv" % VERSION
DRIVER = "src/add-ons/kernel/drivers/graphics/intel_gpu"
JAMFILE = "distro/graphics/" + DRIVER + "/Jamfile"
# what check-linux-layer-haiku.sh reads for Intel's core
INPUTS = (
	LIST,
	"distro/gpu-firmware/firmware.tsv",
	"distro/gpu-firmware/make-table.py",
	"distro/graphics/gpu-driver",
	"distro/graphics/gpu-shell",
	"distro/graphics/headers/private/graphics/intel_extreme",
	"distro/graphics/headers/private/r5gpu",
	"distro/graphics/linux-layer",
	"distro/third_party/linux-layer",
	"scripts/check-linux-layer-haiku.sh",
	"scripts/linux-core.py",
	"scripts/linux-layer-files.sh",
)
LEFT_OUT = ("distro/graphics/linux-layer/amdgpu/", "distro/graphics/linux-layer/xe/",
	"distro/graphics/gpu-driver/test/")
# The headers of the Haiku tree that a kernel add-on reads.
HEADERS = ("headers/os", "headers/posix", "headers/private/kernel",
	"headers/private/libroot", "headers/private/shared", "headers/private/system",
	"build/config_headers")
# written anew for each build number, and nothing here reads it
NOT_READ = "headers/private/system/r5_os_version.h"


def sha256(path):
	digest = hashlib.sha256()
	with open(path, "rb") as handle:
		for block in iter(lambda: handle.read(1 << 20), b""):
			digest.update(block)
	return digest.hexdigest()


def wanted_files():
	names = []
	for line in (ROOT / LIST).read_text(encoding="utf-8").splitlines():
		if line and not line.startswith("#"):
			use, _part, _lines, _licence, name = line.split("\t")
			if use == "take":
				names.append(name)
	return sorted(names)


def fetch_archive(archive):
	if archive.is_file() and sha256(archive) == SHA256:
		return
	archive.parent.mkdir(parents=True, exist_ok=True)
	part = archive.with_name(archive.name + ".part")
	print("fetching %s" % URL, flush=True)
	try:
		with urllib.request.urlopen(URL, timeout=60) as answer, open(part, "wb") as out:
			shutil.copyfileobj(answer, out, 1 << 20)
	except OSError as error:
		raise SystemExit("cannot fetch %s: %s" % (URL, error))
	found = sha256(part)
	if found != SHA256:
		raise SystemExit("%s has SHA-256 %s, not %s" % (part, found, SHA256))
	os.replace(part, archive)


def sums_of(tree, names):
	"""None when a file is not there."""
	try:
		return "".join("%s  %s\n" % (sha256(tree / name), name) for name in names)
	except FileNotFoundError:
		return None


def linux_source():
	"""The folder with the files of the list, unpacked once."""
	folder = pathlib.Path(os.environ.get("R5_LINUX_CORE",
		str(pathlib.Path.home() / "src" / ("linux-" + VERSION))))
	tree = folder / "i915"
	sums = folder / "i915.sha256"
	names = wanted_files()
	head = "# linux-%s.tar.xz %s\n" % (VERSION, SHA256)
	if sums.is_file():
		now = sums_of(tree, names)
		if now is not None and sums.read_text(encoding="utf-8") == head + now:
			print("Linux %s: %d files in %s" % (VERSION, len(names), tree))
			return tree, head + now

	archive = folder / ("linux-%s.tar.xz" % VERSION)
	fetch_archive(archive)
	new = folder / "i915.new"
	shutil.rmtree(new, ignore_errors=True)
	new.mkdir()
	print("unpacking %d files of Linux %s" % (len(names), VERSION), flush=True)
	subprocess.run(["tar", "-xJf", str(archive), "-C", str(new),
		"--strip-components=1", "-T", "-"], check=True, text=True,
		input="".join("linux-%s/%s\n" % (VERSION, name) for name in names))
	subprocess.run([sys.executable, str(ROOT / "scripts/linux-core.py"), "check",
		str(new), str(ROOT / LIST)], check=True)
	shutil.rmtree(tree, ignore_errors=True)
	os.replace(new, tree)
	text = head + sums_of(tree, names)
	sums.write_text(text, encoding="utf-8")
	return tree, text


def copy_inputs(destination):
	"""R5's files, with the paths that they have here. The checksum of each."""
	text = ""
	for name in INPUTS:
		source = ROOT / name
		if not source.exists():
			raise SystemExit("missing %s" % source)
		for path in sorted(source.rglob("*")) if source.is_dir() else [source]:
			relative = path.relative_to(ROOT).as_posix()
			if not path.is_file() or path.suffix == ".md" \
					or relative.startswith(LEFT_OUT):
				continue
			# a Windows checkout can have CRLF
			data = path.read_bytes().replace(b"\r\n", b"\n")
			target = destination / "root" / relative
			target.parent.mkdir(parents=True, exist_ok=True)
			target.write_bytes(data)
			text += "%s  %s\n" % (hashlib.sha256(data).hexdigest(), relative)
	return text


def headers_of(haiku):
	digest = hashlib.sha256()
	for folder in HEADERS:
		for path in sorted((haiku / folder).rglob("*.h")):
			name = path.relative_to(haiku).as_posix()
			if name != NOT_READ and path.is_file():
				digest.update(("%s  %s\n" % (sha256(path), name)).encode())
	return "%s  the headers of the Haiku tree\n" % digest.hexdigest()


def hook_jam(haiku):
	path = haiku / pathlib.PurePosixPath(DRIVER).parent / "Jamfile"
	text = path.read_text(encoding="utf-8")
	anchor = "SubInclude HAIKU_TOP src add-ons kernel drivers graphics intel_extreme ;\n"
	line = "SubInclude HAIKU_TOP src add-ons kernel drivers graphics intel_gpu ;\n"
	if line in text:
		return
	if text.count(anchor) != 1:
		raise SystemExit("pattern not found in %s" % path)
	path.write_text(text.replace(anchor, anchor + line), encoding="utf-8")


def main():
	if len(sys.argv) != 2:
		raise SystemExit("usage: apply-gpu-maker.py HAIKU_TREE")
	haiku = pathlib.Path(sys.argv[1]).resolve()
	tree, inputs = linux_source()
	# the licence texts go with the driver
	subprocess.run([sys.executable, "scripts/linux-core.py", "notices", "--check",
		str(tree), LIST, NOTICES, OTHERS], check=True, cwd=ROOT)
	destination = haiku / DRIVER
	shutil.rmtree(destination, ignore_errors=True)
	destination.mkdir(parents=True)
	inputs += copy_inputs(destination) + headers_of(haiku)
	(destination / "inputs").write_text(inputs, encoding="utf-8")
	(destination / "linux.jam").write_text(
		"# Written by scripts/apply-gpu-maker.py; do not edit.\n"
		"R5_LINUX_CORE = %s ;\n" % tree, encoding="utf-8")
	(destination / "Jamfile").write_bytes(
		(ROOT / JAMFILE).read_bytes().replace(b"\r\n", b"\n"))
	hook_jam(haiku)
	print("intel_gpu: %d inputs in %s" % (inputs.count("\n"), DRIVER))


if __name__ == "__main__":
	main()
