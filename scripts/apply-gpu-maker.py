#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Put R5's drivers with the makers' own core, intel_gpu, intel_gpu_screen and amd_gpu,
in the build of the system.

    apply-gpu-maker.py HAIKU_TREE

Linux's source is not in this repository. The first time this fetches the
pinned release from kernel.org, checks its SHA-256 and unpacks only the files
on the lists in docs/design/gpu-linux-core, all under a free licence. They stay
in ~/src/linux-7.3.11 (or R5_LINUX_CORE), a folder for each driver, so the next
build fetches nothing. A source that cannot be had, or a wrong checksum, stops the apply.

Then it copies what R5 has of each driver to
src/add-ons/kernel/drivers/graphics/<driver> in the Haiku tree. The Jamfile there
builds it with check-linux-layer-haiku.sh (MakerDriver.jam). The file "inputs"
there has a checksum of everything that is compiled, so jam compiles the driver
again when one of them changed. It links it again when the kernel changed.

It also checks that r5_gpu_cards.h, by which every driver knows for which cards these
are, is what this release of Linux says (gpu-cards.py).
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
GRAPHICS = "src/add-ons/kernel/drivers/graphics"
RULE = "distro/graphics/" + GRAPHICS + "/MakerDriver.jam"


def list_of(core):
	if core == "i915_screen":
		return "docs/design/gpu-linux-core/i915-%s-screen.tsv" % VERSION
	return "docs/design/gpu-linux-core/%s-%s.tsv" % (core, VERSION)


class Driver:
	def __init__(self, name, core, notices, others, left_out, notices_of=None):
		self.name = name
		self.core = core
		self.list = list_of(core)
		self.notices = notices
		# The text has the files of this list. The driver's own list is in it.
		self.notices_of = notices_of or core
		# files of others in R5's part
		self.others = others
		self.left_out = left_out
		self.folder = GRAPHICS + "/" + name


DRIVERS = (
	Driver("intel_gpu", "i915", "LICENSES/Linux-graphics-core-Intel.txt",
		("distro/third_party/linux-layer",),
		("distro/graphics/linux-layer/amdgpu/", "distro/graphics/linux-layer/xe/",
			"distro/third_party/umr/", "distro/graphics/gpu-driver/Amd.cpp",
			"distro/graphics/gpu-driver/IntelScreen.cpp",
			"distro/graphics/gpu-driver/IntelSound.",
			"distro/graphics/gpu-driver/Screen.", "distro/graphics/linux-layer/i915_screen/",
			list_of("amdgpu"), list_of("i915_screen")), "i915_screen"),
	Driver("intel_gpu_screen", "i915_screen", "LICENSES/Linux-graphics-core-Intel.txt",
		("distro/third_party/linux-layer",),
		("distro/graphics/linux-layer/amdgpu/", "distro/graphics/linux-layer/xe/",
			"distro/third_party/umr/", "distro/graphics/gpu-driver/Amd.cpp",
			"distro/graphics/gpu-driver/Intel.cpp", list_of("amdgpu"))),
	Driver("amd_gpu", "amdgpu", "LICENSES/Linux-graphics-core-AMD.txt",
		("distro/third_party/linux-layer", "distro/third_party/umr"),
		("distro/graphics/linux-layer/i915/", "distro/graphics/linux-layer/xe/",
			"distro/graphics/linux-layer/i915_screen/",
			"distro/graphics/gpu-driver/Intel.cpp",
			"distro/graphics/gpu-driver/IntelScreen.cpp",
			"distro/graphics/gpu-driver/IntelSound.", list_of("i915_screen"))),
)
# what check-linux-layer-haiku.sh reads for them
INPUTS = (
	# amd_gpu too: which files of Linux are in the layer is on Intel's list
	list_of("i915"),
	list_of("i915_screen"),
	list_of("amdgpu"),
	"distro/gpu-firmware/firmware.tsv",
	"distro/gpu-firmware/make-table.py",
	"distro/graphics/gpu-driver",
	"distro/graphics/gpu-shell",
	"distro/graphics/headers/private/graphics/intel_extreme",
	"distro/graphics/headers/private/r5gpu",
	"distro/graphics/linux-layer",
	"distro/third_party/linux-layer",
	"distro/third_party/umr",
	"scripts/check-linux-layer-haiku.sh",
	"scripts/linux-core.py",
	"scripts/linux-layer-files.sh",
)
LEFT_OUT = ("distro/graphics/gpu-driver/test/", "distro/graphics/gpu-driver/Xe.cpp",
	# only in the intel_gpu_screen of a test stick
	"distro/graphics/gpu-driver/ScreenTest.")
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


def wanted_files(driver):
	names = []
	for line in (ROOT / driver.list).read_text(encoding="utf-8").splitlines():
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


def linux_source(driver):
	"""The folder with the files of the driver's list, unpacked once."""
	folder = pathlib.Path(os.environ.get("R5_LINUX_CORE",
		str(pathlib.Path.home() / "src" / ("linux-" + VERSION))))
	tree = folder / driver.core
	sums = folder / (driver.core + ".sha256")
	names = wanted_files(driver)
	head = "# linux-%s.tar.xz %s\n" % (VERSION, SHA256)
	if sums.is_file():
		now = sums_of(tree, names)
		if now is not None and sums.read_text(encoding="utf-8") == head + now:
			print("Linux %s: %d files in %s" % (VERSION, len(names), tree))
			return tree, head + now

	archive = folder / ("linux-%s.tar.xz" % VERSION)
	fetch_archive(archive)
	new = folder / (driver.core + ".new")
	shutil.rmtree(new, ignore_errors=True)
	new.mkdir()
	print("unpacking %d files of Linux %s" % (len(names), VERSION), flush=True)
	subprocess.run(["tar", "-xJf", str(archive), "-C", str(new),
		"--strip-components=1", "-T", "-"], check=True, text=True,
		input="".join("linux-%s/%s\n" % (VERSION, name) for name in names))
	subprocess.run([sys.executable, str(ROOT / "scripts/linux-core.py"), "check",
		str(new), str(ROOT / driver.list)], check=True)
	shutil.rmtree(tree, ignore_errors=True)
	os.replace(new, tree)
	text = head + sums_of(tree, names)
	sums.write_text(text, encoding="utf-8")
	return tree, text


def copy_inputs(driver, destination):
	"""R5's files, with the paths that they have here. The checksum of each."""
	text = ""
	for name in INPUTS:
		source = ROOT / name
		if not source.exists():
			raise SystemExit("missing %s" % source)
		for path in sorted(source.rglob("*")) if source.is_dir() else [source]:
			relative = path.relative_to(ROOT).as_posix()
			if not path.is_file() or path.suffix == ".md" \
					or relative.startswith(LEFT_OUT + driver.left_out):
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


def hook_jam(haiku, driver):
	path = haiku / GRAPHICS / "Jamfile"
	text = path.read_text(encoding="utf-8")
	anchor = "SubInclude HAIKU_TOP src add-ons kernel drivers graphics intel_extreme ;\n"
	line = "SubInclude HAIKU_TOP src add-ons kernel drivers graphics %s ;\n" % driver.name
	if line in text:
		return
	if text.count(anchor) != 1:
		raise SystemExit("pattern not found in %s" % path)
	path.write_text(text.replace(anchor, anchor + line), encoding="utf-8")


def check_notices(driver, trees):
	"""The licence texts go with the driver."""
	covering = next(one for one in DRIVERS if one.core == driver.notices_of)
	missing = set(wanted_files(driver)) - set(wanted_files(covering))
	if missing:
		raise SystemExit("%s has files that %s is not about: %s" % (driver.name,
			driver.notices, sorted(missing)))
	if covering is driver:
		subprocess.run([sys.executable, "scripts/linux-core.py", "notices", "--check",
			str(trees[driver.core]), driver.list, driver.notices, *driver.others],
			check=True, cwd=ROOT)


def put_in(haiku, driver, headers):
	tree, inputs = linux_source(driver)
	destination = haiku / driver.folder
	listed = destination / "inputs"
	before = (listed.read_text(encoding="utf-8"), listed.stat().st_mtime_ns) \
		if listed.is_file() else ("", 0)
	shutil.rmtree(destination, ignore_errors=True)
	destination.mkdir(parents=True)
	inputs += copy_inputs(driver, destination) + headers
	listed.write_text(inputs, encoding="utf-8")
	# jam looks at the time: with the same inputs it compiles nothing again
	if before[0] == inputs:
		os.utime(listed, ns=(before[1], before[1]))
	(destination / "linux.jam").write_text(
		"# Written by scripts/apply-gpu-maker.py; do not edit.\n"
		"R5_LINUX_CORE = %s ;\n" % tree, encoding="utf-8")
	for name in ("distro/graphics/" + driver.folder + "/Jamfile", RULE):
		path = ROOT / name
		(destination / path.name).write_bytes(
			path.read_bytes().replace(b"\r\n", b"\n"))
	hook_jam(haiku, driver)
	print("%s: %d inputs in %s" % (driver.name, inputs.count("\n"), driver.folder))
	return tree


def main():
	if len(sys.argv) != 2:
		raise SystemExit("usage: apply-gpu-maker.py HAIKU_TREE")
	haiku = pathlib.Path(sys.argv[1]).resolve()
	headers = headers_of(haiku)
	trees = {driver.core: put_in(haiku, driver, headers) for driver in DRIVERS}
	for driver in DRIVERS:
		check_notices(driver, trees)
	subprocess.run([sys.executable, str(ROOT / "scripts/gpu-cards.py"), "check",
		str(trees["amdgpu"]), str(trees["i915"])], check=True)


if __name__ == "__main__":
	main()
