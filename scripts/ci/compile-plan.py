#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Which jam targets a pull request needs compiled (docs/design/CI-COMPILE.md).

  compile-plan.py classify <changed-files>
      Reads the pull request's changed paths (one per line, repository
      relative) and prints one word: "skip" (nothing that is compiled),
      "build" (source, headers or build rules) or "selftest" (only the
      compile check itself changed).

  compile-plan.py targets <changed-files> <repo root> <out.json>
      Runs after scripts/apply-overlay.sh has copied distro/ into haiku/.
      Finds the Haiku copy of every changed source file, the nearest Jamfile
      that builds it and the targets that Jamfile defines. Prints the jam
      targets, one per line, and writes <out.json>: the targets, the reason
      for each, and the map from Haiku paths back to distro/ paths (for the
      error annotations). When a change cannot be mapped (a public header,
      a build rule, an apply script, a file the apply rewrites), the broad
      set (BROAD) is used instead.

Python 3 standard library only.
"""

import json
import os
import re
import sys

# Built when a change cannot be mapped to its own targets: the system
# package (kernel, libraries, servers, applications, add-ons, drivers; the
# apply scripts add R5's own programs to it) and the boot loader package.
BROAD = ["haiku.hpkg", "haiku_loader.hpkg"]

# More targets than this from the mapping: build the broad set instead.
MAX_TARGETS = 40

SOURCE_EXT = {
	".c", ".cc", ".cpp", ".cxx", ".c++", ".S", ".s", ".asm", ".nasm",
	".rdef", ".y", ".l", ".ld", ".inc",
}
HEADER_EXT = {".h", ".hh", ".hpp", ".hxx", ".h++", ".def"}

# The check itself: a change here alone compiles the broad set, so a pull
# request that changes the check proves it.
SELF = (".github/workflows/compile-check.yml", "scripts/ci/")

# Any change here can change what every target is: build the broad set.
BROAD_PATHS = (
	"haiku/build/", "haiku/configure", "haiku/Jamrules", "haiku/Jamfile",
	"distro/UserBuildConfig", "distro/VERSION", "distro/BUILD",
	"distro/packages/", "scripts/apply-", "scripts/jam-r5-raw.sh",
	"scripts/pin-", "scripts/catalogs.py", "scripts/r5-packages.sh",
	"scripts/tree-owner.sh", "scripts/tree_owner_status.py",
	"scripts/generate_images_sans_tm.py",
)

# Tools for the build computer that the check cannot build: one of them needs
# FUSE. scripts/quality/host-tests.py builds and runs the same sources.
HOST_TESTED = (
	"haiku/src/tools/fs_shell/", "distro/kernel/src/tools/fs_shell/",
	"haiku/src/tools/bfs_shell/", "distro/kernel/src/tools/bfs_shell/",
)

# Rules whose first argument is a target that can be named on the jam
# command line.
TARGET_RULES = (
	"Application", "Addon", "Preference", "Server", "SharedLibrary",
	"StaticLibrary", "Translator", "ScreenSaver", "KernelAddon",
	"Executable", "KernelLd", "BinCommand", "MergeObject",
	"KernelMergeObject", "KernelStaticLibrary", "BootStaticLibrary",
	"BootMergeObject", "BuildPlatformMain", "BuildPlatformSharedLibrary",
	"BuildPlatformStaticLibrary", "SimpleTest", "UnitTestLib", "MakerDriver",
)
RULE_RE = re.compile(
	r"^\s*(%s)\s+(\[\s*MultiArchDefaultGristFiles\s+([^\s\]]+)\s*\]|[^\s:;]+)"
	% "|".join(TARGET_RULES), re.M)
LOCAL_RE = re.compile(
	r"^\s*local\s+(\w+)\s*=\s*(\[\s*MultiArchDefaultGristFiles\s+([^\s\]]+)"
	r"\s*\]|[^\s;\[]+)\s*;", re.M)
# The x86_64 values of the variables Jamfiles use in target names.
KNOWN_VARS = {
	"architecture": "x86_64", "TARGET_ARCH": "x86_64",
	"TARGET_PACKAGING_ARCH": "x86_64", "TARGET_KERNEL_ARCH": "x86_64",
	"TARGET_KERNEL_ARCH_DIR": "x86", "HAIKU_KERNEL_ARCH": "x86_64",
	"TARGET_BOOT_PLATFORM": "efi", "HAIKU_PACKAGING_ARCH": "x86_64",
}


def read_paths(listFile):
	with open(listFile, encoding="utf-8") as f:
		return [line.strip() for line in f if line.strip()]


def kind(path):
	if path.startswith(SELF):
		return "self"
	if path.startswith(BROAD_PATHS):
		return "broad"
	if not (path.startswith("haiku/") or path.startswith("distro/")):
		return "none"
	name = os.path.basename(path)
	ext = os.path.splitext(name)[1]
	if name in ("Jamfile",) or name.endswith("-Jamfile"):
		return "jamfile"
	if ext in SOURCE_EXT:
		return "source"
	if ext in HEADER_EXT:
		return "header"
	return "none"


def classify(paths):
	kinds = {kind(p) for p in paths}
	if kinds - {"self", "none"}:
		return "build"
	if "self" in kinds:
		return "selftest"
	return "skip"


def index_tree(haiku):
	byName = {}
	for top, dirs, files in os.walk(haiku):
		rel = os.path.relpath(top, haiku)
		if rel == "." :
			dirs[:] = [d for d in dirs
				if not d.startswith("generated") and d != ".git"]
		for name in files:
			byName.setdefault(name, []).append(os.path.join(top, name))
	return byName


def same_bytes(a, b):
	try:
		with open(a, "rb") as fa, open(b, "rb") as fb:
			return fa.read().replace(b"\r\n", b"\n") \
				== fb.read().replace(b"\r\n", b"\n")
	except OSError:
		return False


def haiku_copies(root, path, byName):
	"""The files in haiku/ that a changed path is (or became)."""
	haiku = os.path.join(root, "haiku")
	if path.startswith("haiku/"):
		return [os.path.join(root, path)]
	src = os.path.join(root, path)
	name = os.path.basename(path)
	if name.endswith("-Jamfile"):
		# distro keeps several Jamfiles apart by a prefix; the apply
		# copies them to a Jamfile. Their directory is found from the
		# sources next to them instead.
		return []
	candidates = byName.get(name, [])
	if os.path.exists(src):
		same = [c for c in candidates if same_bytes(src, c)]
		if same:
			return same
	# Only the name matches: a guess. Haiku's old test programs are left out of
	# it, because a new file can have the name of one (ScreenTest.cpp) and many
	# of them no longer compile.
	tests = os.path.join(haiku, "src", "tests") + os.sep
	guesses = [c for c in candidates
		if "/tests/" in path or not c.startswith(tests)]
	if len(guesses) == 1:
		return guesses
	return []


def resolve(token, localVars):
	m = re.match(r"\[\s*MultiArchDefaultGristFiles\s+([^\s\]]+)\s*\]", token)
	if m:
		token = m.group(1)
	m = re.fullmatch(r"\$\((\w+)\)", token)
	if m and m.group(1) in localVars:
		token = localVars[m.group(1)]

	def sub(match):
		return KNOWN_VARS.get(match.group(1), match.group(0))
	token = re.sub(r"\$\((\w+)\)", sub, token)
	if "$(" in token or "[" in token:
		return None
	return token


def merges_into_itself(text, match, target):
	"""A MergeObject of one source that has the name of that source's object
	(ctype_loc_global.o in libroot's locale). Its command would link the
	object into itself. Haiku's build never makes it: other Jamfiles take the
	object of the source."""
	if match.group(1) != "MergeObject":
		return False
	sources = text[match.end():].split(";", 1)[0].replace(":", " ").split()
	name = re.sub(r"^<[^>]*>", "", target)
	return len(sources) == 1 \
		and os.path.splitext(sources[0])[0] + ".o" == name


def jamfile_targets(jamfile):
	try:
		with open(jamfile, encoding="utf-8", errors="replace") as f:
			text = f.read()
	except OSError:
		return []
	text = re.sub(r"#[^\n]*", "", text)
	localVars = {}
	for m in LOCAL_RE.finditer(text):
		value = m.group(3) or m.group(2)
		localVars[m.group(1)] = value
	targets = []
	for m in RULE_RE.finditer(text):
		target = resolve(m.group(2), localVars)
		if target and target not in targets \
				and not merges_into_itself(text, m, target):
			targets.append(target)
	return targets


def targets_for_dir(haiku, directory):
	"""Targets of the nearest Jamfile at or above directory that has any."""
	directory = os.path.abspath(directory)
	haiku = os.path.abspath(haiku)
	while directory.startswith(haiku) and directory != haiku:
		jamfile = os.path.join(directory, "Jamfile")
		if os.path.isfile(jamfile):
			targets = jamfile_targets(jamfile)
			if targets:
				return targets, os.path.relpath(jamfile, haiku)
		directory = os.path.dirname(directory)
	return [], None


def plan(paths, root):
	haiku = os.path.join(root, "haiku")
	byName = index_tree(haiku)
	targets = []
	reasons = {}
	back = {}
	broad = []
	for path in paths:
		k = kind(path)
		if k in ("none", "self") or path.startswith(HOST_TESTED):
			continue
		if k == "broad":
			broad.append(path + " (build rules or apply step)")
			continue
		copies = haiku_copies(root, path, byName)
		if path.startswith("distro/"):
			for c in copies:
				back[os.path.relpath(c, root).replace(os.sep, "/")] = path
		if k == "header" and any(
				os.path.relpath(c, haiku).replace(os.sep, "/")
					.startswith("headers/") for c in copies):
			broad.append(path + " (shared header)")
			continue
		if not copies:
			if k == "jamfile" and path.startswith("haiku/"):
				copies = [os.path.join(root, path)]
			else:
				broad.append(path + " (no copy found in haiku/)")
				continue
		found = False
		for c in copies:
			found_here, jamfile = targets_for_dir(haiku, os.path.dirname(c))
			for t in found_here:
				found = True
				if t not in targets:
					targets.append(t)
				reasons.setdefault(t, []).append("%s (%s)" % (path, jamfile))
		if not found:
			broad.append(path + " (no Jamfile target found)")
	if broad or len(targets) > MAX_TARGETS:
		if len(targets) > MAX_TARGETS:
			broad.append("%d targets, more than %d" % (len(targets), MAX_TARGETS))
		for t in BROAD:
			reasons.setdefault(t, []).extend(broad)
		targets = BROAD + [t for t in targets if t not in BROAD] \
			if len(targets) <= MAX_TARGETS else list(BROAD)
	return {"targets": targets, "reasons": reasons, "back": back,
		"broad": broad}


def main(argv):
	if len(argv) >= 3 and argv[1] == "classify":
		print(classify(read_paths(argv[2])))
		return 0
	if len(argv) == 5 and argv[1] == "targets":
		paths = read_paths(argv[2])
		result = plan(paths, os.path.abspath(argv[3]))
		if not result["targets"]:
			result["targets"] = list(BROAD)
			for t in BROAD:
				result["reasons"][t] = ["nothing else to build for this change"]
		with open(argv[4], "w", encoding="utf-8") as f:
			json.dump(result, f, indent=1, sort_keys=True)
		for t in result["targets"]:
			print(t)
		return 0
	sys.stderr.write(__doc__)
	return 2


if __name__ == "__main__":
	sys.exit(main(sys.argv))
