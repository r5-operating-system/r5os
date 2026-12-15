#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
"""Check that every package R5 pins by sha256 can be installed from the
pinned HaikuPorts list.

Each "requires" of such a package must be met by a package in that list (in
the version the list has), by another pinned package, or by R5's own haiku
packages. Otherwise the image's package solver fails, and only an image
build would show it: openssl3 3.5.10-1 needed ca_root_certificates >=
2026_10_20 while the list had 2026_07_16 (#5557).

  check-package-requires.py <repo root> [--repo <HaikuPorts repository file>]

Pinned packages: the fetch_haikuports_pkg lines of
scripts/pin-mesa-packages.sh, the "image" lines of
distro/packages/packages.sha256, and distro/servo/r5servo.sha256. They are
fetched by hash with scripts/r5-packages.sh, into its cache
(R5_PACKAGE_CACHE, default ~/r5os/package-cache).

The list is haiku/build/jam/repositories/HaikuPorts/x86_64 after
scripts/pin-haikuports-list.sh, run on a copy. What a list package provides
comes from its own file when it is pinned. Otherwise it comes from the
HaikuPorts repository file of the unpinned list (fetched by the checksum of
the list, as scripts/ci/fetch-packages.sh does), when the versions agree. A
"lib:" or "cmd:" requirement with no known provider is printed as a note and
does not fail the check.

Exit 0 when every known requirement is met, 1 when one is not.
"""
import argparse
import hashlib
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request
import zlib

HAIKUPORTS = "https://eu.hpkg.haiku-os.org/haikuports/master"
LIST = "haiku/build/jam/repositories/HaikuPorts/x86_64"

# Pinned packages that the image does not install: they are pinned so the
# build repository has the same version as the other packages of their port.
# A requirement they miss is printed as a note. Remove a name here when the
# image starts to use the package.
BUILD_ONLY = {
	# Needs lib:liblz4 and liblzma 5.8.4; the list has neither.
	"zstd_bin": "not in the image (zstd and zstd_devel are)",
}

# Attribute IDs: haiku/headers/os/package/hpkg/PackageAttributes.h.
A_NAME = 15
A_MAJOR, A_MINOR, A_MICRO, A_REVISION = 22, 23, 24, 25
A_PROVIDES, A_REQUIRES = 28, 29
A_OPERATOR = 34
A_PRERELEASE = 36
A_PACKAGE = 54
# B_PACKAGE_RESOLVABLE_OP_*: haiku/headers/os/package/PackageResolvableOperator.h.
OPERATORS = {0: "<", 1: "<=", 2: "==", 3: "!=", 4: ">=", 5: ">"}


def zstd_decompress(data, size):
	try:
		from compression import zstd  # Python 3.14 and later
		return zstd.decompress(data)
	except ImportError:
		pass
	try:
		import zstandard
		return zstandard.ZstdDecompressor().decompress(data, max_output_size=size)
	except ImportError:
		pass
	return subprocess.run(["zstd", "-dcq"], input=data, capture_output=True,
		check=True).stdout


def read_heap(data, header_size, compression, chunk_size, size_compressed,
		size_uncompressed):
	"""The uncompressed heap (haiku/docs/develop/packages/FileFormat.rst)."""
	heap = data[header_size:header_size + size_compressed]
	if compression == 0:
		return heap[:size_uncompressed]
	count = (size_uncompressed + chunk_size - 1) // chunk_size
	table_length = 2 * (count - 1)
	table = heap[len(heap) - table_length:]
	sizes = [struct.unpack(">H", table[i * 2:i * 2 + 2])[0] + 1
		for i in range(count - 1)]
	chunks = heap[:len(heap) - table_length]
	out = bytearray()
	offset = 0
	for i in range(count):
		length = min(chunk_size, size_uncompressed - i * chunk_size)
		stored = sizes[i] if i < count - 1 else len(chunks) - offset
		chunk = chunks[offset:offset + stored]
		offset += stored
		if stored == length:
			out += chunk
		elif compression == 1:
			out += zlib.decompress(chunk)
		elif compression == 2:
			out += zstd_decompress(chunk, length)
		else:
			raise ValueError("unknown heap compression %d" % compression)
	return bytes(out)


def uleb(data, pos):
	value = shift = 0
	while True:
		byte = data[pos]
		pos += 1
		value |= (byte & 0x7f) << shift
		shift += 7
		if not byte & 0x80:
			return value, pos


def read_strings(data, count):
	strings = []
	pos = 0
	for _ in range(count):
		end = data.index(b"\0", pos)
		strings.append(data[pos:end].decode("utf-8"))
		pos = end + 1
	return strings


def read_attributes(data, pos, strings):
	"""A 0-terminated list of (id, value, children) (FileFormat.rst, Main TOC)."""
	result = []
	while True:
		tag, pos = uleb(data, pos)
		if tag == 0:
			return result, pos
		tag -= 1
		attribute = tag & 0x7f
		kind = (tag >> 7) & 0x7
		has_children = (tag >> 10) & 1
		encoding = tag >> 11
		if kind in (1, 2):
			width = 1 << encoding
			value = int.from_bytes(data[pos:pos + width], "big", signed=kind == 1)
			pos += width
		elif kind == 3:
			if encoding == 0:
				end = data.index(b"\0", pos)
				value = data[pos:end].decode("utf-8")
				pos = end + 1
			else:
				index, pos = uleb(data, pos)
				value = strings[index]
		elif kind == 4:
			length, pos = uleb(data, pos)
			if encoding == 0:
				pos += length
			else:
				_, pos = uleb(data, pos)
			value = None
		else:
			raise ValueError("bad attribute type %d" % kind)
		children = []
		if has_children:
			children, pos = read_attributes(data, pos, strings)
		result.append((attribute, value, children))


def packages_in(path):
	"""The package attribute trees of an .hpkg (one) or a repository file."""
	data = pathlib.Path(path).read_bytes()
	magic = data[:4]
	header_size, = struct.unpack(">H", data[4:6])
	compression, chunk_size, size_compressed, size_uncompressed = \
		struct.unpack(">HIQQ", data[18:40])
	heap = read_heap(data, header_size, compression, chunk_size,
		size_compressed, size_uncompressed)
	if magic == b"hpkg":
		length, strings_length, strings_count = struct.unpack(">III", data[40:52])
		section = heap[len(heap) - length:]
		strings = read_strings(section, strings_count)
		attributes, _ = read_attributes(section, strings_length, strings)
		return [attributes]
	if magic == b"hpkr":
		info_length, = struct.unpack(">I", data[40:44])
		length, strings_length, strings_count = struct.unpack(">QQQ", data[48:72])
		# The repository info comes first, the package attributes last.
		section = heap[len(heap) - length:]
		strings = read_strings(section, strings_count)
		attributes, _ = read_attributes(section, strings_length, strings)
		return [children for attribute, _, children in attributes
			if attribute == A_PACKAGE]
	raise ValueError("%s is not a package or repository file" % path)


class Version:
	"""BPackageVersion: major.minor.micro~prerelease-revision."""

	def __init__(self, major, minor="", micro="", prerelease="", revision=0):
		self.parts = (major, minor, micro)
		self.prerelease = prerelease
		self.revision = revision

	@classmethod
	def parse(cls, text):
		revision = 0
		match = re.fullmatch(r"(.*)-(\d+)", text)
		if match:
			text, revision = match.group(1), int(match.group(2))
		text, _, prerelease = text.partition("~")
		parts = text.split(".", 2) + ["", ""]
		return cls(parts[0], parts[1], parts[2], prerelease, revision)

	@classmethod
	def from_attributes(cls, items):
		values = {}

		def walk(items):
			for attribute, value, children in items:
				if attribute in (A_MAJOR, A_MINOR, A_MICRO, A_PRERELEASE, A_REVISION):
					values[attribute] = value
				walk(children)

		walk(items)
		if A_MAJOR not in values:
			return None
		return cls(values[A_MAJOR], values.get(A_MINOR, ""),
			values.get(A_MICRO, ""), values.get(A_PRERELEASE, ""),
			values.get(A_REVISION, 0))

	def __str__(self):
		text = ".".join(part for part in self.parts if part)
		if self.prerelease:
			text += "~" + self.prerelease
		if self.revision:
			text += "-%d" % self.revision
		return text


def natural_compare(a, b):
	"""BPrivate::NaturalCompare: digit runs by value, the rest without case."""
	ta = re.findall(r"\d+|\D+", a)
	tb = re.findall(r"\d+|\D+", b)
	for x, y in zip(ta, tb):
		if x.isdigit() and y.isdigit():
			if int(x) != int(y):
				return -1 if int(x) < int(y) else 1
		elif x.lower() != y.lower():
			return -1 if x.lower() < y.lower() else 1
	return (len(ta) > len(tb)) - (len(ta) < len(tb))


def compare(a, b, with_revision):
	"""BPackageVersion::Compare. A requirement without a revision matches
	every revision."""
	for x, y in zip(a.parts, b.parts):
		result = natural_compare(x, y)
		if result:
			return result
	if a.prerelease != b.prerelease:
		if not a.prerelease:
			return 1
		if not b.prerelease:
			return -1
		result = natural_compare(a.prerelease, b.prerelease)
		if result:
			return result
	if with_revision and a.revision != b.revision:
		return -1 if a.revision < b.revision else 1
	return 0


def satisfies(provided, operator, wanted):
	if operator is None or wanted is None:
		return True
	if provided is None:
		return False
	result = compare(provided, wanted, wanted.revision != 0)
	return {"<": result < 0, "<=": result <= 0, "==": result == 0,
		"!=": result != 0, ">=": result >= 0, ">": result > 0}[operator]


class Package:
	def __init__(self, attributes, origin):
		self.origin = origin
		self.name = None
		self.version = None
		self.provides = []   # (name, Version or None)
		self.requires = []   # (name, operator or None, Version or None)
		for attribute, value, children in attributes:
			if attribute == A_NAME:
				self.name = value
			elif attribute == A_MAJOR:
				self.version = Version.from_attributes([(attribute, value, children)])
			elif attribute == A_PROVIDES:
				self.provides.append((value, Version.from_attributes(children)))
			elif attribute == A_REQUIRES:
				operator = next((OPERATORS.get(v) for a, v, _ in children
					if a == A_OPERATOR), None)
				self.requires.append((value, operator,
					Version.from_attributes(children)))
		# A package provides its own name, in its own version (with the
		# revision, which its own "provides" line leaves out).
		self.provides = [(n, v) for n, v in self.provides if n != self.name]
		self.provides.append((self.name, self.version))


def pinned_files(root):
	"""(file, sha256, url or None) of every package R5 pins by hash."""
	pins = []
	text = (root / "scripts/pin-mesa-packages.sh").read_text(encoding="utf-8")
	for name, sha in re.findall(
			r"^\s*fetch_haikuports_pkg\s+(\S+\.hpkg)\s+([0-9a-f]{64})", text, re.M):
		pins.append((name, sha,
			"%s/x86_64/current/packages/%s" % (HAIKUPORTS, name)))
	text = (root / "distro/packages/packages.sha256").read_text(encoding="utf-8")
	for line in text.splitlines():
		fields = line.strip().split("\t")
		if (not line.startswith("#") and len(fields) >= 3
				and fields[2] == "image" and fields[0].endswith(".hpkg")):
			pins.append((fields[0], fields[1], None))
	text = (root / "distro/servo/r5servo.sha256").read_text(encoding="utf-8")
	servo = dict(re.findall(r"^(R5SERVO_\w+)=(\S+)", text, re.M))
	pins.append((servo["R5SERVO_PKG"], servo["R5SERVO_SHA256"],
		servo["R5SERVO_URL"]))
	return pins


def bash():
	"""bash from PATH by its full path (on Windows a bare "bash" can start
	System32's WSL launcher)."""
	path = shutil.which("bash")
	if not path:
		sys.exit("check-package-requires: bash not found")
	return path


def fetch(root, name, sha, url):
	script = '. "$1/scripts/r5-packages.sh" && r5_pkg_fetch "$2" "$3" "$4"'
	result = subprocess.run([bash(), "-c", script, "fetch", root.as_posix(),
		name, sha, url or ""], capture_output=True, text=True)
	if result.returncode != 0:
		sys.stderr.write(result.stderr)
		sys.exit("check-package-requires: cannot fetch %s" % name)
	return result.stdout.strip().splitlines()[-1]


def pinned_list(root):
	"""name -> Version of the list after pin-haikuports-list.sh."""
	work = pathlib.Path(tempfile.mkdtemp())
	try:
		target = work / "build/jam/repositories/HaikuPorts"
		target.mkdir(parents=True)
		shutil.copyfile(root / LIST, target / "x86_64")
		subprocess.run([bash(), (root / "scripts/pin-haikuports-list.sh").as_posix(),
			work.as_posix()], check=True, stdout=subprocess.DEVNULL)
		text = (target / "x86_64").read_text(encoding="utf-8")
	finally:
		shutil.rmtree(work, ignore_errors=True)
	versions = {}
	for line in text.splitlines():
		match = re.fullmatch(r"\s+([^\s-]+)-(\S+)", line)
		if match:
			versions[match.group(1)] = Version.parse(match.group(2))
	return versions


def repository_file(root, given):
	if given:
		return pathlib.Path(given)
	original = subprocess.run(["git", "-C", str(root), "show", "HEAD:" + LIST],
		capture_output=True, check=True).stdout
	checksum = hashlib.sha256(original).hexdigest()
	cache = pathlib.Path(os.environ.get("R5_PACKAGE_CACHE",
		pathlib.Path.home() / "r5os/package-cache"))
	cache.mkdir(parents=True, exist_ok=True)
	path = cache / ("haikuports-%s.repo" % checksum)
	if not path.exists():
		url = "%s/build-packages/%s/repo" % (HAIKUPORTS, checksum)
		with urllib.request.urlopen(url) as response:
			path.write_bytes(response.read())
	return path


def r5_haiku_version(root):
	"""The version of R5's own haiku packages (AGENTS.md, Versioning)."""
	build = (root / "distro/BUILD").read_text().strip()
	version = (root / "distro/VERSION").read_text().strip()
	return Version.parse("r1~beta6_r5_%s_%s-1" % (build, version))


def main():
	parser = argparse.ArgumentParser(
		description="Check the requires of R5's hash-pinned packages.")
	parser.add_argument("root")
	parser.add_argument("--repo", help="the HaikuPorts repository file to use")
	args = parser.parse_args()
	root = pathlib.Path(args.root).resolve()

	listed = pinned_list(root)
	pinned = [Package(packages_in(fetch(root, name, sha, url))[0], name)
		for name, sha, url in pinned_files(root)]
	pinned_names = {package.name for package in pinned}

	# What the image's world provides: the pinned packages, and every list
	# package whose repository entry has the version the list has.
	providers = {}

	def add(package):
		for name, version in package.provides:
			providers.setdefault(name, []).append((package.name, version))

	for package in pinned:
		add(package)
	other_versions = []
	for attributes in packages_in(repository_file(root, args.repo)):
		package = Package(attributes, "repository")
		if package.name in pinned_names or package.name not in listed:
			continue
		if compare(package.version, listed[package.name], True) == 0:
			add(package)
		else:
			# Its other provides are not known, its own name is.
			providers.setdefault(package.name, []).append(
				(package.name, listed[package.name]))
			other_versions.append(package.name)
	haiku = r5_haiku_version(root)

	failures = []
	notes = []
	for package in pinned:
		problems = notes if package.name in BUILD_ONLY else failures
		for name, operator, wanted in package.requires:
			want = "%s %s %s" % (name, operator, wanted) if operator else name
			found = providers.get(name)
			if not found and name.split(":")[0].startswith("haiku"):
				if not satisfies(haiku, operator, wanted):
					problems.append("%s needs %s, and R5's haiku is %s"
						% (package.origin, want, haiku))
			elif not found and ":" in name:
				notes.append("%s needs %s: no provider known (Haiku's own?)"
					% (package.origin, want))
			elif not found:
				problems.append("%s needs %s, which is not in the list"
					% (package.origin, want))
			elif not any(satisfies(version, operator, wanted)
					for _, version in found):
				have = ", ".join(sorted(set("%s %s" % (provider, version)
					for provider, version in found)))
				problems.append("%s needs %s, and the list has %s"
					% (package.origin, want, have))

	print("check-package-requires: %d pinned packages, %d list packages"
		% (len(pinned), len(listed)))
	for line in notes:
		print("note: " + line)
	for name, reason in sorted(BUILD_ONLY.items()):
		print("note: %s is checked but does not fail the check: %s" % (name, reason))
	if other_versions:
		print("note: only the name is known of %d list packages pinned to "
			"another version than the repository file has: %s"
			% (len(other_versions), " ".join(sorted(other_versions))))
	for line in failures:
		print("FAIL " + line)
	if failures:
		print("check-package-requires: %d requirements are not met. Pin a newer "
			"package in scripts/pin-haikuports-list.sh." % len(failures))
		return 1
	print("check-package-requires: every requirement is met")
	return 0


if __name__ == "__main__":
	sys.exit(main())
