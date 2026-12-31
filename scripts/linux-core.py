#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The Linux files of an R5 graphics driver: which, and under which licence.

For the proof in docs/design/GPU-LINUX-CORE.md. Only files under a free
licence that is not the GPL may come into such a driver. A file without a
licence text counts as GPL-2.0, as Linux's own COPYING says.

  linux-core.py list LINUX OUT.tsv [--driver amdgpu | --screen]
                                        the files the i915 core needs, or the
                                        amdgpu core; for i915 also with Linux's
                                        screen code
  linux-core.py check LINUX LIST.tsv    refuse a listed file that is not free
  linux-core.py deps DIR... [--toolchain DIR] [--haiku DIR]
                                        the same for every file the compiler
                                        really read (its .d files, -MMD or -M)
  linux-core.py headers LINUX LIST.tsv OUT
                                        copies the listed headers of Linux's
                                        include folder; refuses one that is not
                                        free, and then copies none
  linux-core.py tree LINUX LIST.tsv OUT
                                        the same for all listed files, in their
                                        own folders, so that a build can not
                                        meet a file that is not on the list
  linux-core.py selftest                shows that a planted GPL file fails

"list" follows Linux's own Makefiles, the names that EXPORT_SYMBOL gives out
and the #include lines. Of a GPL file it reads the licence, the exported
names and nothing else. It is a list by name: only the build says whether
it is complete, and "deps" is the check that counts.
"""

import argparse
import collections
import os
import re
import shutil
import sys
import tempfile

FREE = {"MIT", "X11", "ISC", "BSD-2-Clause", "BSD-3-Clause", "BSD-2-Clause-Patent",
	"0BSD", "Zlib", "CC0-1.0"}

CONFIG = {"X86", "X86_64", "64BIT", "PCI", "ACPI", "DRM", "DRM_TTM", "DRM_EXEC",
	"DRM_BUDDY", "GPU_BUDDY", "DMA_SHARED_BUFFER", "SYNC_FILE"}

# Parts of i915 that R5 leaves out: the screen (intel_extreme's), guests in a
# virtual machine, Linux's own doors (sysfs, hwmon, debugfs, 32 bit), and the
# way to the memory of cards from before 2010, which needs Linux's AGP code.
CUT_CORE = re.compile(r"i915/display/|i915/gvt/|/intel_gvt|/i915_(overlay|"
	r"initial_plane|fb_pin|dpt|dsb_buffer|hdcp_gsc|display_pc8|switcheroo|bo|"
	r"vgpu|sysfs|hwmon|ioc32|debugfs\w*|trace_points)\.c$|"
	r"frontbuffer\.c$|/intel_uncore_trace\.c$|"
	r"/intel_ggtt_gmch\.c$")

# Parts of amdgpu that R5 leaves out: the screen, in all three generations of its
# code; compute for programs through /dev/kfd; sound; the camera; methods of the
# firmware; and the files in which Linux shows and sets power (amdgpu_pm.c).
AMD = "drivers/gpu/drm/amd/"
CUT_AMD = re.compile(r"amd/(display|amdkfd|acp)/|/dce_v\w+\.c$|"
	r"/atombios_(crtc|dp|encoders)\.c$|"
	r"/amdgpu_(acpi|atpx_handler|connectors|display|pm|encoders|i2c|afmt|pll|vkms|isp|trace_points|"
	r"amdkfd_\w+|ioc32|pmu)\.c$")

# Shared files that are drawn in. The rest of drivers/gpu/drm is the screen
# half; the names wanted from it are printed, so that nothing goes unseen.
SHARED = re.compile(r"drivers/dma-buf/dma-resv\.c$|drivers/gpu/drm/ttm/|"
	r"drivers/gpu/(buddy|drm/drm_(drv|file|ioctl|print|cache|mm|syncobj|gem|"
	r"prime|auth|vma_manager|buddy|exec|gpuvm|suballoc|timeout|managed))\.c$|"
	r"drivers/gpu/drm/scheduler/|"
	r"drivers/dma-buf/(dma-buf|dma-fence\S*|sync_file)\.c$")

# With the screen the display half comes along, and all shared files count. Left
# out are protected films (HDCP), panels on DSI, which tablets have, and the sound
# of cards that R5 does not start. i915_screen/r5_i915_left_out.c answers for them.
SCREEN_CONFIG = {"DRM_KMS_HELPER", "DRM_DISPLAY_HELPER", "DRM_DISPLAY_DP_HELPER",
	"DRM_DISPLAY_DSC_HELPER", "DRM_DISPLAY_HDCP_HELPER", "DRM_DISPLAY_HDMI_HELPER",
	"DRM_PANEL", "DRM_MIPI_DSI", "HDMI"}
CUT_SCREEN = re.compile(r"i915/gvt/|/intel_gvt|/i915_(vgpu|sysfs|hwmon|ioc32|"
	r"debugfs\w*|trace_points|hdcp_gsc)\.c$|/intel_(uncore|display)_trace\.c$|"
	r"/intel_ggtt_gmch\.c$|/display/(intel_(hdcp\w*|dp_hdcp|dsi\w*|lpe_audio)|"
	r"(icl|vlv)_dsi\w*)\.c$")

# The same for amdgpu with its Display Core. The screen code of before that, a
# screen that is not real, and what is left out without the screen stay out. So
# do dmub_abm_cacp.c, which has no licence text, and dc_fpu.c, which counts per
# processor. R5 answers for both.
CUT_AMD_SCREEN = re.compile(r"amd/(amdkfd|acp)/|/dce_v\w+\.c$|"
	r"/atombios_(crtc|dp|encoders)\.c$|"
	r"/amdgpu_(acpi|atpx_handler|connectors|pm|encoders|i2c|afmt|pll|vkms|isp|"
	r"trace_points|amdkfd_\w+|ioc32|pmu)\.c$|/dmub_abm_cacp\.c$|"
	r"/amdgpu_dm/dc_fpu\.c$|/amdgpu_dm_(wb|debugfs)\.c$")
# r5_amdgpu_config.h has the same names, for the compiler. DCE is the screen of every
# card of before 2018.
AMD_SCREEN_CONFIG = {"DRM_AMD_DC", "DRM_AMD_DC_FP", "DRM_AMD_DC_DCE",
	"DRM_AMD_DC_SI"}

# Names that a file only gets through a macro of a header, and where they are.
MACROS = {"DRM_PLANE_NON_ATOMIC_FUNCS": "drivers/gpu/drm/drm_plane_helper.c"}
# Parts of xe that R5 leaves out: its screen code (CUT_XE only), its tests, and the
# GPL files. R5 has its own walker and empty trace macros (linux-layer/xe/);
# xe_vsec and xe_amc are for sensors outside the graphics chip, and xe_heci_gsc and
# xe_nvm give the security processor and the flash memory of a card to two other
# drivers of Linux. Guests in a virtual
# machine, hwmon and performance counters are off by configuration. The layer has
# ttm_range_manager for every core (src/r5_ttm_range.c).
XE = "drivers/gpu/drm/xe/"
CUT_XE = re.compile(r"xe/(display|tests)/|/xe_(trace\w*|pt_walk|vsec|amc|heci_gsc|nvm)\.c$|"
	r"/ttm_range_manager\.c$")
CUT_XE_SCREEN = re.compile(r"xe/(display/)?tests/|/xe_(trace\w*|pt_walk|vsec|amc|heci_gsc|nvm)\.c$|"
	r"/intel_(uncore|display)_trace\.c$|/ttm_range_manager\.c$")

INCLUDE_DIRS = ("include", "include/uapi", "arch/x86/include",
	"arch/x86/include/uapi")

# the folders of the -I in display/Makefile and the Makefiles below it
AMD_SCREEN_DIRS = (
	"dc/inc", "dc/inc/hw", "dc/clk_mgr", "dc/hwss", "dc/resource", "dc/dsc", "dc/optc",
	"dc/dpp", "dc/hubbub", "dc/dccg", "dc/hubp", "dc/dio", "dc/dwb", "dc/hpo",
	"dc/mmhubbub", "dc/mpc", "dc/opp", "dc/pg", "dc/soc_and_ip_translator",
	"modules/freesync", "modules/color", "modules/info_packet", "modules/power",
	"dmub/inc", "modules/hdcp", "dc/dml2_0", "dc/dml2_0/dml21/src/dml2_core",
	"dc/dml2_0/dml21/src/dml2_mcg", "dc/dml2_0/dml21/src/dml2_dpmm",
	"dc/dml2_0/dml21/src/dml2_pmo", "dc/dml2_0/dml21/src/dml2_standalone_libraries",
	"dc/dml2_0/dml21/src/inc", "dc/dml2_0/dml21/inc", "dc/dml2_0/dml21",
	"dc/dml2_0/dml21/inc/bounding_boxes", "dc/dml2_0/dml21/src/dml2_utm_soc_bb",
	"dc/dml2_0/dml21/src/dml2_cga")


class Driver:
	def __init__(self, makefile, module, configs, cut, includes, cut_screen,
			screen_configs=frozenset()):
		self.makefile = makefile
		self.module = module
		self.configs = configs
		self.cut = cut
		self.includes = includes
		self.cut_screen = cut_screen
		self.screen_configs = screen_configs


DRIVERS = {
	"i915": Driver("drivers/gpu/drm/i915/Makefile", "i915", {"DRM_I915"}, CUT_CORE,
		("drivers/gpu/drm/i915",), CUT_SCREEN),
	# the folders of the -I in amdgpu's Makefile and in pm/Makefile
	"amdgpu": Driver(AMD + "amdgpu/Makefile", "amdgpu", {"DRM_AMDGPU", "DRM_SCHED",
		"DRM_AMDGPU_SI", "DRM_AMDGPU_CIK"},
		CUT_AMD, tuple(AMD + folder for folder in ("include/asic_reg", "include",
			"amdgpu", "pm/inc", "acp/include", "display", "display/include",
			"display/modules/inc", "display/dc", "display/amdgpu_dm", "amdkfd",
			"ras/ras_mgr", "pm/swsmu",
			"pm/swsmu/inc", "pm/swsmu/inc/pmfw_if", "pm/swsmu/smu11",
			"pm/swsmu/smu12", "pm/swsmu/smu13", "pm/swsmu/smu14", "pm/swsmu/smu15",
			"pm/powerplay/inc", "pm/powerplay/smumgr", "pm/powerplay/hwmgr",
			"pm/legacy-dpm", "ras/core")) + tuple(
			AMD + "display/" + folder for folder in AMD_SCREEN_DIRS), CUT_AMD_SCREEN,
		AMD_SCREEN_CONFIG),
	"xe": Driver(XE + "Makefile", "xe", {"DRM_XE", "DRM_SCHED", "DRM_GPUVM"}, CUT_XE,
		(XE[:-1], XE + "compat-i915-headers", "drivers/gpu/drm/i915",
			"drivers/gpu/drm/i915/display"), CUT_XE_SCREEN, {"DRM_XE_DISPLAY"}),
}


def read(path):
	with open(path, encoding="utf-8", errors="replace") as handle:
		return handle.read()


def spdx_is_free(expression):
	"""True when one side of every OR is free. "WITH" keeps the licence."""
	tokens = re.findall(r"\(|\)|[^\s()]+", expression)
	at = 0

	def term():
		nonlocal at
		if at >= len(tokens):
			return False
		if tokens[at] == "(":
			at += 1
			value = either()
			at += 1
			return value
		value = tokens[at] in FREE
		at += 1
		if at < len(tokens) and tokens[at].upper() == "WITH":
			at += 2
		return value

	def both():
		nonlocal at
		value = term()
		while at < len(tokens) and tokens[at].upper() == "AND":
			at += 1
			value = term() and value
		return value

	def either():
		nonlocal at
		value = both()
		while at < len(tokens) and tokens[at].upper() == "OR":
			at += 1
			value = both() or value
		return value

	value = either()
	return value and at == len(tokens)


def licence(path):
	"""(is it free, what the file says)"""
	head = read(path)[:8000]
	found = re.search(r"SPDX-License-Identifier:[ \t]*([^\n]*)", head)
	if found:
		expression = found.group(1).split("*/")[0].strip()
		return spdx_is_free(expression), expression
	if re.search(r"GNU (Lesser |Library )?General\s+Public", re.sub(r"\n[ \t*/#]*", " ", head)):
		return False, "GPL text"
	if "Permission is hereby granted, free of charge" in re.sub(r"\n[ \t*/#]*", " ", head):
		return True, "MIT text"
	if "Permission to use, copy, modify" in re.sub(r"\n[ \t*/#]*", " ", head):
		return True, "ISC text"
	if "Redistribution and use in source and binary forms" in re.sub(r"\n[ \t*/#]*", " ", head):
		return True, "BSD text"
	# The line of Haiku's own files, on a line of its own in the opening comment.
	opening = re.match(r"\s*/\*.*?\*/", head, re.S)
	if opening and re.search(r"^[ \t*]*Distributed under the terms of the MIT License\.[ \t]*$",
			opening.group(), re.M):
		return True, "MIT line"
	if re.match(r"\s*/\*\s*Public domain\.?\s*\*/", head):
		return True, "public domain"
	return False, "no licence text"


# the name of a function at the start of a line, unless it is only for that file
FUNCTION = r"^(?!static\b)(?:[A-Za-z_][\w \t*]*[ \t*\n])?([a-z_]\w+)\([^;{]*\)\s*\{"


class Linux:
	def __init__(self, root):
		self.root = root
		self.texts = {}
		if not self.has("drivers/gpu/drm/Makefile"):
			raise SystemExit("%s: no Linux tree with graphics drivers" % root)

	def path(self, name):
		return os.path.join(self.root, name)

	def has(self, name):
		return os.path.isfile(self.path(name))

	def text(self, name):
		if name not in self.texts:
			self.texts[name] = read(self.path(name))
		return self.texts[name]

	def code(self, name):
		text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", self.text(name), flags=re.S)
		return re.sub(r'"(\\.|[^"\\\n])*"', '""', text)

	def objects(self, makefile, modules=None):
		"""The .c files of a Makefile and of those it includes. It knows what the
		Makefiles of the graphics drivers use: variables, addprefix, addsuffix,
		and lists that end in -y or -$(CONFIG_...)."""
		folder = os.path.dirname(makefile)
		values = {"src": folder}

		def expand(text):
			# from the inside out
			while True:
				inner = re.search(r"\$\(([^$()]*)\)", text)
				if not inner:
					return text
				word, _, rest = inner.group(1).partition(" ")
				if word in ("addprefix", "addsuffix"):
					fix, _, names = rest.partition(",")
					value = " ".join(fix.strip() + name if word == "addprefix"
						else name + fix.strip() for name in names.split())
				elif word.startswith("CONFIG_"):
					value = "y" if word[len("CONFIG_"):] in CONFIG else ""
				else:
					value = values.get(word, "")
				text = text[:inner.start()] + value + text[inner.end():]

		def follow(path):
			on = [True]
			text = re.sub(r"#.*", "", self.text(path)).replace("\\\n", " ")
			for line in text.split("\n"):
				word = re.match(r"\s*(ifdef|ifndef|ifeq|ifneq|else|endif)\b", line)
				if word:
					if word.group(1) == "endif":
						on.pop()
					elif word.group(1) == "else":
						on[-1] = not on[-1]
					else:
						names = re.findall(r"CONFIG_(\w+)", line)
						value = bool(names) and names[0] in CONFIG
						# "ifneq (x,)": it has a value
						wants = word.group(1) == "ifdef" \
							or (word.group(1) == "ifeq") != (",)" in line)
						on.append(value == wants)
					continue
				if not all(on):
					continue
				more = re.match(r"\s*include\s+(.*)", line)
				if more:
					for name in expand(more.group(1)).split():
						name = os.path.normpath(name).replace("\\", "/")
						if self.has(name):
							follow(name)
					continue
				rule = re.match(r"\s*([\w-]+(?:\$\(CONFIG_\w+\))?)\s*([+:]?=)\s*(.*)",
					line)
				if rule:
					name = expand(rule.group(1))
					value = expand(rule.group(3))
					if rule.group(2) == "+=":
						value = values.get(name, "") + " " + value
					values[name] = value

		follow(makefile)
		files = []

		def add(name):
			for ending in ("-y", "-objs"):
				for item in values.get(name + ending, "").split():
					if not item.endswith(".o"):
						continue
					stem = item[:-2]
					if stem != name and (stem + "-y" in values
							or stem + "-objs" in values):
						add(stem)
					else:
						# xe builds the screen code of i915, and calls it that way
						stem = re.sub(r"^i915-(soc|display)/", r"../i915/\1/", stem)
						file = os.path.normpath(os.path.join(folder, stem + ".c"))
						files.append(file.replace("\\", "/"))

		for name in modules or [name.rpartition("-")[0] for name in values
				if name.endswith(("-y", "-objs"))]:
			add(name)
		return [name for name in dict.fromkeys(files) if self.has(name)]


def list_files(root, out, driver, screen):
	linux = Linux(root)
	# drm_pci.c only names the card for an ioctl, and no ioctl comes here; panels
	# on DSI are left out
	cut, shared = (driver.cut_screen, re.compile(r"(?!.*/drm_(pci|mipi_dsi)\.c$)")) \
		if screen else (driver.cut, SHARED)
	CONFIG.update(driver.configs)
	if screen:
		CONFIG.update(SCREEN_CONFIG | driver.screen_configs)
	core = [name for name in linux.objects(driver.makefile, [driver.module])
		if not cut.search(name)]
	exported = {}
	inside_module = {}
	for makefile in ("drivers/gpu/drm/Makefile", "drivers/gpu/drm/ttm/Makefile",
			"drivers/gpu/drm/display/Makefile", "drivers/gpu/drm/scheduler/Makefile",
			"drivers/dma-buf/Makefile", "drivers/gpu/Makefile",
			"drivers/video/Makefile"):
		if not linux.has(makefile):
			continue
		for name in linux.objects(makefile):
			for symbol in re.findall(r"EXPORT_SYMBOL\w*\(\s*(\w+)", linux.text(name)):
				exported[symbol] = name
			# files of one module also call each other without that
			if licence(linux.path(name))[0]:
				for symbol in re.findall(FUNCTION, linux.code(name), re.M):
					inside_module[os.path.dirname(name), symbol] = name

	files = dict.fromkeys(core, "core")
	free = {}
	wanted = collections.defaultdict(set)
	todo = list(core)
	while todo:
		name = todo.pop()
		free[name] = licence(linux.path(name))
		if not free[name][0]:
			continue
		# a GPL include stands for a file the layer answers: not followed
		for include in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]',
				linux.text(name), re.M):
			if "selftest" in include and not include.endswith("i915_selftest.h"):
				continue
			for folder in (os.path.dirname(name),) + INCLUDE_DIRS \
					+ driver.includes:
				found = os.path.normpath(folder + "/" + include).replace("\\", "/")
				if linux.has(found):
					if found not in files:
						files[found] = "header"
						todo.append(found)
					break
		if not name.endswith(".c"):
			continue
		for symbol in set(re.findall(r"\b[A-Za-z_]\w+\b", linux.code(name))):
			other = MACROS.get(symbol) or exported.get(symbol,
				inside_module.get((os.path.dirname(name), symbol)))
			if (other is None or other == name or other in files
					or cut.search(other)):
				continue
			if shared.match(other):
				files[other] = "shared"
				todo.append(other)
			else:
				wanted[other].add(symbol)

	order = {"core": 0, "shared": 1, "header": 2}
	count = collections.Counter()
	lines = collections.Counter()
	with open(out, "w", encoding="utf-8", newline="\n") as handle:
		handle.write("# Written by scripts/linux-core.py list. Take: the file is used as it is.\n"
			"# Replace: not free, so R5's layer answers for it.\n"
			"# use\tpart\tlines\tlicence\tfile\n")
		for name in sorted(files, key=lambda n: (not free[n][0], order[files[n]], n)):
			use = "take" if free[name][0] else "replace"
			length = linux.text(name).count("\n")
			count[use, files[name]] += 1
			lines[use, files[name]] += length
			handle.write("%s\t%s\t%d\t%s\t%s\n" % (use, files[name], length,
				free[name][1], name))
	for key in sorted(count):
		print("%-8s %-7s %4d files %7d lines" % (key + (count[key], lines[key])))
	for other in sorted(wanted):
		print("left out, but asked for: %s: %s" % (other, " ".join(sorted(wanted[other]))))


def report(bad, seen):
	for name, says in sorted(bad):
		print("FAIL not free: %s (%s)" % (name, says))
	print("%d files checked, %d refused" % (seen, len(bad)))
	return 1 if bad or not seen else 0


def check_list(root, path):
	bad = []
	seen = 0
	for line in read(path).splitlines():
		if not line or line.startswith("#"):
			continue
		use, _part, _lines, _says, name = line.split("\t")
		if use == "replace":
			continue
		seen += 1
		full = os.path.join(root, name)
		if not os.path.isfile(full):
			bad.append((name, "not in this Linux"))
			continue
		free, says = licence(full)
		if not free:
			bad.append((name, says))
	return report(bad, seen)


def copy_files(root, path, out, prefix):
	bad = check_list(root, path)
	if bad:
		return bad
	for line in read(path).splitlines():
		if not line or line.startswith("#"):
			continue
		use, _part, _lines, _says, name = line.split("\t")
		if use != "take" or not name.startswith(prefix):
			continue
		target = os.path.join(out, name[len(prefix):])
		os.makedirs(os.path.dirname(target), exist_ok=True)
		shutil.copyfile(os.path.join(root, name), target)
	return 0


# From a list of registers of AMD's umr to the header that amdgpu wants of it. A
# line without a tab is a register, and a line with one a part of it: its name, its
# first bit and its last.
def write_registers(path, out):
	register = None
	with open(out, "w", encoding="utf-8", newline="\n") as handle:
		handle.write("/*\n * SPDX-License-Identifier: MIT\n"
			" * Copyright 2017 Advanced Micro Devices, Inc.\n *\n"
			" * Written by scripts/linux-core.py registers from umr's %s.\n */\n"
			% os.path.basename(path))
		for line in read(path).splitlines():
			words = line.split()
			if not line.startswith("\t"):
				register = re.sub(r"^(reg|mm|ix|smn)", "", words[0])
				continue
			first, last = int(words[1]), int(words[2])
			name = register + "__" + words[0]
			handle.write("#define %s__SHIFT 0x%x\n#define %s_MASK 0x%08XL\n" % (name,
				first, name, ((1 << (last - first + 1)) - 1) << first))
	return 0


# the last words of the licence texts, and how a notice of copyright starts
TEXT = re.compile(r"(Permission is hereby granted|Permission to use, copy|"
	r"Redistribution and use in source).*?"
	r"(DEALINGS\s+IN\s+THE\s+SOFTWARE|PERFORMANCE\s+OF\s+THIS\s+SOFTWARE|"
	r"SUCH\s+DAMAGE)\s*\.", re.S)
NOTICE = re.compile(r"(portions )?(\(c\)|©)?\s*copyright\s*(\(c\)|©|\d)", re.I)


def notices_of(path):
	"""The notices of copyright and the licence texts in the opening of a file."""
	if os.path.basename(path) == "LICENSE":
		comments = [read(path)]
	else:
		comments = re.findall(r"/\*.*?\*/|(?:^//[^\n]*\n)+", read(path)[:8000],
			re.S | re.M)
	holders = []
	texts = []
	for comment in comments:
		lines = [re.sub(r"^\s*(/\*+|\*+/|\*|//)?[ \t]?", "", line).replace("*/", "").rstrip()
			for line in comment.split("\n")]
		holders += [re.sub(r"^SPDX-\w+: *", "", line.strip()) for line in lines
			if NOTICE.match(re.sub(r"^SPDX-\w+: *", "", line.strip()))]
		texts += [found.group() for found in TEXT.finditer("\n".join(lines))]
	return holders, texts


# What has to go with a driver: every notice of copyright once, and every text of a
# licence once, the one that most files have first.
def write_notices(root, path, folders, out, check):
	files = []
	for line in read(path).splitlines():
		if line and not line.startswith("#"):
			use, _part, _lines, _says, name = line.split("\t")
			if use == "take":
				files.append(os.path.join(root, name))
	taken = len(files)
	for folder in folders:
		for where, _folders, names in sorted(os.walk(folder)):
			files += [os.path.join(where, name) for name in sorted(names)
				if name == "LICENSE" or name.endswith((".c", ".h", ".cpp"))]
	holders = set()
	texts = {}
	for name in files:
		free, says = licence(name)
		if not free:
			print("FAIL not free: %s (%s)" % (name, says))
			return 1
		some, found = notices_of(name)
		holders.update(some)
		for text in found:
			key = re.sub(r"\W+", " ", text).lower()
			count, first = texts.get(key, (0, text))
			texts[key] = (count + 1, first)
	ordered = sorted(texts.values(), key=lambda item: (-item[0], item[1]))
	text = ("Written by scripts/linux-core.py notices. Do not edit.\n\n"
		"The notices of copyright and the licence texts of the files that this driver\n"
		"is built from: %d files of Linux (%s) and the files\n"
		"of others in R5's layer for them. Every notice and every text is here once.\n"
		"A file of Linux that names two licences is used under the free one. A file\n"
		"that says only \"MIT\" is under the first text.\n\n" % (taken, os.path.basename(path)))
	text += "\n".join(sorted(holders)) + "\n"
	for _count, licence_text in ordered:
		text += "\n" + "-" * 78 + "\n\n" + licence_text + "\n"
	if check:
		if not os.path.isfile(out) or read(out) != text:
			print("FAIL %s is not what the files say. Write it again:\n"
				"scripts/linux-core.py notices LINUX %s %s %s" % (out, path, out,
				" ".join(folders)))
			return 1
		return 0
	with open(out, "w", encoding="utf-8", newline="\n") as handle:
		handle.write(text)
	print("%s: %d notices, %d texts" % (out, len(holders), len(texts)))
	return 0


def inside(path, folders):
	return any(path == folder or path.startswith(folder + os.sep) for folder in folders)


def check_deps(folders, toolchain, haiku):
	names_read = set()
	bad = []
	for folder in folders:
		found = 0
		for where, _folders, names in os.walk(folder):
			for name in names:
				if not name.endswith(".d"):
					continue
				found += 1
				text = read(os.path.join(where, name)).replace("\\\n", " ")
				for rule in text.split("\n"):
					# "C:/x.o: ..." has a colon of its own
					parts = re.split(r":(?=\s|$)", rule, maxsplit=1)
					if len(parts) == 2:
						for item in re.findall(r"(?:\\ |\S)+", parts[1]):
							names_read.add(item.replace("\\ ", " "))
		if not found:
			bad.append((folder, "no .d files: build with -MMD"))
	files = {os.path.realpath(name) for name in names_read}
	toolchain = [os.path.realpath(folder) for folder in toolchain]
	haiku = [os.path.realpath(folder) for folder in haiku]
	seen = 0
	for path in files:
		if inside(path, toolchain):
			continue
		seen += 1
		if not os.path.isfile(path):
			bad.append((path, "read by the build, gone now"))
			continue
		free, says = licence(path)
		# Haiku's kernel headers often name the licence without its text
		if not free and says == "no licence text" and inside(path, haiku):
			continue
		if not free:
			bad.append((path, says))
	return report(bad, seen)


def selftest():
	cases = (
		("/* SPDX-License-Identifier: MIT */\n", True),
		("// SPDX-License-Identifier: GPL-2.0-only\n", False),
		("/* SPDX-License-Identifier: GPL-2.0 OR MIT */\n", True),
		("/* SPDX-License-Identifier: (GPL-2.0 AND MIT) */\n", False),
		("/* SPDX-License-Identifier: ((GPL-2.0 WITH Linux-syscall-note) OR MIT) */\n", True),
		("/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */\n", False),
		("/*\n * under the terms of the GNU General\n * Public License\n */\n", False),
		("/*\n * Permission is hereby granted, free of\n * charge, to any person\n */\n", True),
		("/*\n * Permission to use, copy, modify, distribute, and sell this\n */\n", True),
		("/* Public domain. */\n", True),
		("int gNoLicence;\n", False),
		("/* The table comes from a project under the MIT License. */\n", False),
		("/*\n * Copyright 2026, air/OS.\n * Distributed under the terms of the MIT License.\n */\n", True),
		("/*\n * The table was\n * Distributed under the terms of the MIT License. Not this.\n */\n", False),
		("/* A table. */\n/*\n * Distributed under the terms of the MIT License.\n */\n", False),
	)
	failed = 0
	quiet = open(os.devnull, "w")
	with tempfile.TemporaryDirectory() as folder:
		for index, (text, wanted) in enumerate(cases):
			path = os.path.join(folder, "case%d.c" % index)
			with open(path, "w") as handle:
				handle.write(text)
			if licence(path)[0] != wanted:
				failed += 1
				print("FAIL %r" % text)
		free, planted = (os.path.join(folder, "case%d.c" % n).replace("\\", "/")
			for n in (0, 1))

		def deps(body, haiku=()):
			with open(os.path.join(folder, "a.d"), "w") as handle:
				handle.write(body)
			saved, sys.stdout = sys.stdout, quiet
			try:
				return check_deps([folder], [], list(haiku))
			finally:
				sys.stdout = saved

		none = os.path.join(folder, "case%d.c" % (len(cases) - 1)).replace("\\", "/")
		for body, haiku, wanted in (
				("a.o: %s\n" % free, (), 0),
				("a.o: %s \\\n  %s\n" % (free, planted), (), 1),
				("a.o: %s %s\n" % (free, planted), (folder,), 1),
				("a.o: %s %s\n" % (free, none), (), 1),
				("a.o: %s %s\n" % (free, none), (folder,), 0),
				("a.o: %s %s/gone.h\n" % (free, folder.replace("\\", "/")), (), 1),
				("", (), 1)):
			if deps(body, haiku) != wanted:
				failed += 1
				print("FAIL deps %r" % body)
	print("selftest: %d failed" % failed)
	return 1 if failed else 0


def main():
	parser = argparse.ArgumentParser(description="The Linux files of an R5 graphics driver.")
	commands = parser.add_subparsers(dest="command", required=True)
	for name in ("list", "check"):
		command = commands.add_parser(name)
		command.add_argument("linux")
		command.add_argument("tsv")
		if name == "list":
			command.add_argument("--driver", choices=sorted(DRIVERS), default="i915")
			command.add_argument("--screen", action="store_true",
				help="with Linux's own screen code")
	for name in ("headers", "tree"):
		command = commands.add_parser(name)
		command.add_argument("linux")
		command.add_argument("tsv")
		command.add_argument("out")
	command = commands.add_parser("deps")
	command.add_argument("folders", nargs="+")
	command.add_argument("--toolchain", action="append", default=[],
		help="the compiler's own headers, not looked at")
	command.add_argument("--haiku", action="append", default=[],
		help="Haiku's headers: a file without a licence text passes")
	command = commands.add_parser("includes")
	command.add_argument("driver", choices=sorted(DRIVERS))
	command = commands.add_parser("registers")
	command.add_argument("list")
	command.add_argument("out")
	command = commands.add_parser("notices",
		help="the notices and licence texts that go with a driver")
	command.add_argument("linux")
	command.add_argument("tsv")
	command.add_argument("out")
	command.add_argument("folders", nargs="*", help="files of others in R5")
	command.add_argument("--check", action="store_true")
	commands.add_parser("selftest")
	args = parser.parse_args()
	if args.command == "list":
		return list_files(args.linux, args.tsv, DRIVERS[args.driver], args.screen)
	if args.command == "check":
		return check_list(args.linux, args.tsv)
	if args.command == "headers":
		# OUT/uapi is a second place to look, as in Linux's own build
		return copy_files(args.linux, args.tsv, args.out, "include/")
	if args.command == "tree":
		return copy_files(args.linux, args.tsv, args.out, "")
	if args.command == "includes":
		print("\n".join(DRIVERS[args.driver].includes))
		return 0
	if args.command == "registers":
		return write_registers(args.list, args.out)
	if args.command == "notices":
		return write_notices(args.linux, args.tsv, args.folders, args.out, args.check)
	if args.command == "deps":
		return check_deps(args.folders, args.toolchain, args.haiku)
	return selftest()


if __name__ == "__main__":
	sys.exit(main())
