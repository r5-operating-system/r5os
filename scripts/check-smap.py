#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Find kernel code that touches user memory directly (an SMAP fault).

R5 runs with SMAP on x86_64: a kernel read or write of a page with user
access faults, unless it goes through user_memcpy(), user_memset() or
user_strlcpy(). On 12 Dec 2026 the Intel render backend wrote its rings
through the GTT aperture, which intel_gart maps with user access for the
accelerant, and the machine stopped in KDL (#5293). The rule is in
docs/GRAPHICS.md, "Kernel access to mapped VRAM and the aperture (SMAP)".

The check reads the kernel side of distro/ (add-ons/kernel, system/kernel,
headers/private/kernel, libs/compat) and, per directory, follows four
kinds of user address:

- area     the address of an area created with B_READ_AREA or
           B_WRITE_AREA (map_physical_memory, create_area, clone_area,
           vm_clone_area, AreaKeeper::Map, ...), and the calls in
           KNOWN_SOURCES whose address is such an area elsewhere (the
           intel_gart aperture behind intel_allocate_memory()).
- ioctl    the buffer of an ioctl or control hook (a function named
           *ioctl* or *control* with an op code and a void* buffer).
- syscall  the pointer arguments of a _user_*() system call.
- iovec    vecs[i].iov_base of an iovec parameter in a file system. The
           read_pages() and write_pages() hooks normally get pages of the
           file cache, but with O_NOCACHE, and for 64 KiB or more when
           memory is low, file_cache.cpp passes on the buffer of the
           program (exFAT, 24 Dec 2026).

The address is followed through assignments (a local, a struct field of
the same directory), through a function that returns it, and into a
function of the same directory it is passed to. A finding is a direct
access through it: p->x, p[i], *p, ((T*)p)->x, *(T*)(p + n), or p as an
argument of memcpy(), memset(), strcpy(), strlen() and the like. A local
that gets a kernel value again (leaf = stackLeaf) is clean after that
point. Not reported:

- user_*() calls, and code between arch_cpu_enable_user_access() (or
  set_ac()) and arch_cpu_disable_user_access() (or clear_ac());
- &p->x, which only computes an address;
- an ioctl or syscall pointer in a case that checks IS_KERNEL_ADDRESS() on
  it (Haiku's B_TRIM_DEVICE and ETHER_SEND_NET_BUFFER come from the
  kernel only), or in a function that copies it with a user_*() call and
  chooses by a test that names the user or the kernel (IS_USER_ADDRESS(),
  "if (userCopy)"): it has a user branch and a kernel branch;
- #if 0, PowerPC and 32-bit x86 blocks, and the code under add-ons/kernel
  that runs in a user process (smbfs, the userlandfs server).

Every area with user access that kernel code creates is listed too
(finding user-area): it needs a line in scripts/check-smap-allow.tsv that
says why the kernel never touches it. A false positive of the access
check also gets a line there, with its reason. A line that no longer
matches a finding fails, so the list stays true.

It is a heuristic over the text, not a compiler: it sees one directory at
a time, no macro expansion except #define bodies read as code, and no
pointer that goes through another call's out-argument. It is there to
catch the pattern of #5293 again, with few false positives.

Run: python3 scripts/check-smap.py            (the working tree)
     python3 scripts/check-smap.py --rev HEAD (git objects, as CI does)
scripts/build-locked.sh runs it on the working tree before jam;
scripts/check-pr-policy.py runs it on the pull request's HEAD (check
smap), through find_problems() with git objects instead of files.

Exit status: 0 when nothing is found, 1 when something is, 2 on an error.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import re
import subprocess
import sys
from dataclasses import dataclass
from typing import Callable

ROOT = pathlib.Path(__file__).resolve().parents[1]
ALLOW = "scripts/check-smap-allow.tsv"

# Read a file of the repository by its path relative to the root; None when
# it is missing.
Reader = Callable[[str], "str | None"]

SOURCE_EXTENSIONS = (".c", ".cpp", ".cc", ".h")

# The kernel side of distro/. The boot loader runs before SMAP is on and
# libroot is user code, so they are not read.
KERNEL_PARTS = ("/src/add-ons/kernel/", "/src/system/kernel/",
	"/headers/private/kernel/", "/src/libs/compat/")

# Code under add-ons/kernel that runs in a user process, not the kernel:
# FUSE file systems and the userlandfs server.
USER_SPACE_PARTS = ("/file_systems/smbfs/", "/file_systems/userlandfs/server/")

# Calls that create an area: name -> index of the argument that receives
# its address (Map and Create are AreaKeeper's).
AREA_CALLS = {"map_physical_memory": 5, "create_area": 1,
	"create_area_etc": 9, "clone_area": 1, "vm_clone_area": 2,
	"vm_map_physical_memory": 2, "vm_create_anonymous_area": 10,
	"Map": 5, "Create": 1}
USER_PROTECTION = re.compile(r"\bB_(READ|WRITE)_AREA\b")

# Calls whose out-argument is a user-mapped address created outside
# distro/: function name -> (argument index, why).
KNOWN_SOURCES = {
	"intel_allocate_memory": (4, "an intel_allocate_memory() address is in "
		"the GTT aperture, which intel_gart (haiku/) maps with user access "
		"for the accelerant"),
	"allocate_memory": (4, "a GART allocate_memory() address is in the "
		"aperture, which the GART module maps with user access"),
}
# Struct fields that hold such an address: (directory, field) -> why. The
# directory is matched at the end of the file's directory.
KNOWN_FIELDS = {
	("drivers/graphics/intel_extreme", "graphics_memory"): "shared_info->"
		"graphics_memory is the GTT aperture, which intel_gart maps with user "
		"access for the accelerant",
	("bus_managers/agp_gart", "base"): "an aperture_memory's base is in the "
		"aperture, which the GART module maps with user access",
}

# Calls that read or write the memory their pointer arguments point to.
# The value is the index of the only pointer argument that counts, or None
# for all of them.
MEMORY_CALLS = {
	"memcpy": None, "memmove": None, "memset": None, "memcmp": None,
	"bcopy": None, "bzero": None, "strcpy": None, "strncpy": None,
	"strlcpy": None, "strcat": None, "strncat": None, "strlcat": None,
	"strlen": None, "strnlen": None, "strcmp": None, "strncmp": None,
	"strcasecmp": None, "strncasecmp": None, "strchr": None, "strrchr": None,
	"strstr": None, "strdup": None, "strndup": None, "sprintf": 0,
	"snprintf": 0, "vsprintf": 0, "vsnprintf": 0, "sscanf": 0,
}

KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "case",
	"else", "do", "goto", "new", "delete", "throw", "alignof", "typeof",
	"__typeof__", "offsetof", "defined", "decltype"}

IDENT = re.compile(r"[A-Za-z_]\w*")
FOLLOWED = re.compile(r"\s*(->|\.(?!\.)|\[|\()")
ARROW = re.compile(r"\s*(->\s*[A-Za-z_]\w*|\[)")
CAST_START = re.compile(r"\s*(\(|(static|reinterpret|const)_cast\b)")


@dataclass
class Finding:
	kind: str  # access, user-area
	path: str
	line: int
	name: str
	message: str
	function: str = ""  # access: the function it is in


@dataclass
class Function:
	path: str
	name: str
	params: list[tuple[str, str]]  # (type, name)
	start: int  # offset of the body's "{"
	end: int  # offset after the body's "}"
	define: bool = False  # a #define body


@dataclass
class Taint:
	why: str
	kind: str  # area, ioctl, syscall, iovec


@dataclass
class Source:
	path: str
	text: str  # comments and strings blanked, offsets kept
	functions: list[Function]

	def line(self, offset: int) -> int:
		return self.text.count("\n", 0, offset) + 1


# --- reading C ------------------------------------------------------------

def strip_code(text: str) -> str:
	"""Comments, strings and character literals become spaces; newlines and
	offsets stay."""
	out = []
	i = 0
	n = len(text)
	while i < n:
		c = text[i]
		if c == "/" and i + 1 < n and text[i + 1] == "/":
			j = text.find("\n", i)
			j = n if j < 0 else j
			out.append(" " * (j - i))
			i = j
		elif c == "/" and i + 1 < n and text[i + 1] == "*":
			j = text.find("*/", i + 2)
			j = n if j < 0 else j + 2
			out.append(re.sub(r"[^\n]", " ", text[i:j]))
			i = j
		elif c in "\"'":
			j = i + 1
			while j < n and text[j] != c and text[j] != "\n":
				j += 2 if text[j] == "\\" else 1
			j = min(j + 1, n)
			out.append(c + re.sub(r"[^\n]", " ", text[i + 1:j - 1]) + c
				if j - i >= 2 else text[i:j])
			i = j
		else:
			out.append(c)
			i += 1
	return "".join(out)


# Conditions of a block that is never built for an R5 target (x86_64,
# aarch64, riscv64): #if 0 and the PowerPC and 32-bit x86 branches.
DEAD_CONDITIONS = {"0", "__POWERPC__", "__powerpc__", "__i386__"}


def strip_dead(text: str) -> str:
	"""Blank the lines of #if blocks in DEAD_CONDITIONS (up to their #else,
	#elif or #endif); line numbers stay."""
	lines = text.split("\n")
	stack = []  # per open #if: True while its current branch is dead
	for number, line in enumerate(lines):
		match = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)",
			line)
		dead_before = any(stack)
		if match:
			word = match.group(1)
			condition = re.sub(r"[\s()]|defined", "", match.group(2))
			if word in ("if", "ifdef"):
				stack.append(condition in DEAD_CONDITIONS)
			elif word == "ifndef":
				stack.append(False)
			elif word == "elif" and stack:
				stack[-1] = condition in DEAD_CONDITIONS
			elif word == "else" and stack:
				# the other branch of a dead block is built; the other
				# branch of any other block may be built too
				stack[-1] = False
			elif word == "endif" and stack:
				stack.pop()
		if dead_before or any(stack):
			lines[number] = " " * len(line)
	return "\n".join(lines)


def match_close(text: str, start: int) -> int:
	"""Offset after the bracket that closes the one at start, or -1."""
	pairs = {"(": ")", "[": "]", "{": "}"}
	stack = [pairs[text[start]]]
	i = start + 1
	while i < len(text):
		c = text[i]
		if c in pairs:
			stack.append(pairs[c])
		elif c in ")]}":
			if not stack or stack.pop() != c:
				return -1
			if not stack:
				return i + 1
		i += 1
	return -1


def split_args(text: str) -> list[str]:
	"""Top-level comma split of an argument list without its parentheses."""
	args, depth, last = [], 0, 0
	for i, c in enumerate(text):
		if c in "([{":
			depth += 1
		elif c in ")]}":
			depth -= 1
		elif c == "," and depth == 0:
			args.append(text[last:i])
			last = i + 1
	tail = text[last:]
	if tail.strip() or args:
		args.append(tail)
	return [a.strip() for a in args]


def parse_params(text: str) -> list[tuple[str, str]]:
	params = []
	for arg in split_args(text):
		arg = re.sub(r"=.*$", "", arg).strip()
		match = re.search(r"([A-Za-z_]\w*)\s*(\[[^\]]*\])?$", arg)
		if not match or arg in ("void", "..."):
			continue
		kind = arg[:match.start()].strip()
		if match.group(2):
			kind += "*"
		params.append((kind, match.group(1)))
	return params


def find_functions(path: str, text: str) -> list[Function]:
	"""Function bodies at file level (and inside namespace, extern "C",
	class and struct bodies), plus #define bodies."""
	functions = []
	i = 0
	n = len(text)
	while i < n:
		c = text[i]
		if c == "#" and (i == 0 or text[i - 1] == "\n"
				or text[text.rfind("\n", 0, i) + 1:i].strip() == ""):
			# a preprocessor line, with its continuations
			j = i
			while True:
				j = text.find("\n", j)
				if j < 0:
					j = n
					break
				if text[j - 1] != "\\":
					break
				j += 1
			match = re.match(r"#\s*define\s+([A-Za-z_]\w*)(\([^)]*\))?",
				text[i:j])
			if match:
				body = i + match.end()
				functions.append(Function(path, match.group(1),
					parse_params(match.group(2)[1:-1]) if match.group(2)
					else [], body, j, define=True))
			i = j
			continue
		if c == "{":
			head = text[max(0, i - 600):i]
			cut = max(head.rfind(";"), head.rfind("}"), head.rfind("{"),
				head.rfind("\n#"))
			head = head[cut + 1:]
			end = match_close(text, i)
			if end < 0:
				return functions
			stripped = re.sub(r"\s+", " ", head).strip()
			if re.search(r"\b(namespace|extern\s*\S*|class|struct|union)\b"
					r"[^()]*$", stripped):
				i += 1  # look inside
				continue
			signature = re.sub(r"(\b(const|override|final|noexcept|volatile)"
				r"\b|__attribute__\s*\(\(.*?\)\)|\s)+$", "", stripped)
			# a constructor's initialiser list
			signature = re.sub(r"\)\s*:\s*[^{}]*$", ")", signature)
			if signature.endswith(")"):
				open_at = signature_open(signature)
				name_match = re.search(r"([A-Za-z_~][\w:~]*)\s*$",
					signature[:open_at]) if open_at > 0 else None
				if name_match and name_match.group(1).split("::")[-1] \
						not in KEYWORDS:
					params = parse_params(signature[open_at + 1:-1])
					functions.append(Function(path,
						name_match.group(1).split("::")[-1], params, i, end))
			i = end
			continue
		i += 1
	return functions


def signature_open(signature: str) -> int:
	depth = 0
	for i in range(len(signature) - 1, -1, -1):
		if signature[i] == ")":
			depth += 1
		elif signature[i] == "(":
			depth -= 1
			if depth == 0:
				return i
	return -1


# --- following the address ------------------------------------------------

CAST = re.compile(r"^\(\s*(?:(?:const|volatile|struct|unsigned|signed)\s+)*"
	r"[A-Za-z_][\w:]*(?:\s*<[^<>()]*>)?(?:\s*(?:\*|const|volatile))*\s*\)")
CXX_CAST = re.compile(r"^(?:static|reinterpret|const)_cast\s*<[^<>]*(?:<[^<>]*>"
	r"[^<>]*)?>\s*(?=\()")


def strip_prefix(expr: str) -> str:
	"""Remove leading casts, & and opening parentheses."""
	while True:
		expr = expr.lstrip()
		match = CAST.match(expr) or CXX_CAST.match(expr)
		if match and not re.match(r"^\(\s*[A-Za-z_]\w*\s*\)\s*(?:[-+*/%&|^<>=!?:;,)\]]"
				r"|$)", expr):
			expr = expr[match.end():]
			continue
		if expr.startswith("(") or expr.startswith("&"):
			expr = expr[1:]
			continue
		return expr


@dataclass
class Chain:
	parts: list[tuple[str, str]]  # (separator, text): ("", name),
	# (".", f), ("->", f), ("[", "..."), ("(", "args")
	end: int  # offset after the chain in the text it was read from


def read_chain(text: str, start: int) -> Chain | None:
	match = IDENT.match(text, start)
	if not match:
		return None
	parts = [("", match.group(0))]
	i = match.end()
	while True:
		j = i
		while j < len(text) and text[j] in " \t\n":
			j += 1
		if text.startswith("->", j) or (text.startswith(".", j)
				and not text.startswith("...", j)):
			sep = "->" if text.startswith("->", j) else "."
			k = j + len(sep)
			while k < len(text) and text[k] in " \t\n":
				k += 1
			field = IDENT.match(text, k)
			if not field:
				break
			parts.append((sep, field.group(0)))
			i = field.end()
		elif j < len(text) and text[j] in "[(":
			end = match_close(text, j)
			if end < 0:
				break
			parts.append((text[j], text[j + 1:end - 1]))
			i = end
		else:
			break
	return Chain(parts, i)


class Directory:
	"""The taint state of one directory."""

	def __init__(self, sources: list[Source]):
		self.sources = sources
		self.fields: dict[str, Taint] = {}
		self.calls: dict[str, Taint] = {}
		self.locals: dict[tuple[str, int, str], Taint] = {}
		self.user_areas: list[Finding] = []
		# offsets in a function body where a tainted local gets a kernel
		# value again (leaf = stackLeaf): uses after it are not tainted
		self.kills: dict[tuple[str, int, str], list[int]] = {}
		self.changed = False
		self.by_name: dict[str, list[Function]] = {}
		for source in sources:
			for function in source.functions:
				if not function.define:
					self.by_name.setdefault(function.name, []).append(function)

	def local_key(self, function: Function, name: str):
		return (function.path, function.start, name)

	def mark_local(self, function: Function, name: str, taint: Taint):
		key = self.local_key(function, name)
		if key not in self.locals:
			self.locals[key] = taint
			self.changed = True

	def mark_field(self, name: str, taint: Taint):
		# A struct field is matched by its name in the whole directory, so
		# only the area addresses go through fields: an ioctl or syscall
		# pointer kept in a struct (debug_debugger_call::message) is passed
		# on as a user address on purpose.
		if taint.kind == "area" and name not in self.fields:
			self.fields[name] = taint
			self.changed = True

	def mark_call(self, name: str, taint: Taint):
		if name not in self.calls:
			self.calls[name] = taint
			self.changed = True

	def mark_param(self, name: str, index: int, taint: Taint):
		for function in self.by_name.get(name, []):
			if index < len(function.params):
				self.mark_local(function, function.params[index][1], taint)

	def chain_taint(self, function: Function, chain: Chain, upto: int,
			at: int | None = None):
		"""Taint of the value chain.parts[:upto] as a pointer, or None. at is
		the offset of the use in the function body."""
		parts = chain.parts[:upto]
		sep, last = parts[-1]
		if sep == "(" and len(parts) == 2:
			return self.calls.get(parts[0][1])
		if sep in (".", "->"):
			if last == "iov_base" and self.is_iovec_param(function,
					parts[0][1]):
				return Taint(f"the vecs of {function.name}() can be the "
					"memory of a program (O_NOCACHE, low memory)", "iovec")
			return self.fields.get(last)
		if len(parts) == 1 and not function.define:
			key = self.local_key(function, last)
			taint = self.locals.get(key)
			if taint is not None and at is not None and any(
					kill < at for kill in self.kills.get(key, ())):
				return None
			return taint
		return None

	@staticmethod
	def is_iovec_param(function: Function, name: str) -> bool:
		return "/add-ons/kernel/file_systems/" in function.path and any(
			param == name and re.search(r"\biovec\b.*\*$", kind)
			for kind, param in function.params)

	def expr_taint(self, function: Function, expr: str, at: int | None = None):
		"""Taint when expr is a tainted address, or that address plus an
		offset; None otherwise."""
		amp = expr.lstrip().startswith("&")
		rest = strip_prefix(expr)
		chain = read_chain(rest, 0)
		if chain is None:
			return None
		upto = len(chain.parts)
		if chain.parts[-1][0] == "[":
			if not amp:
				return None
			upto -= 1
		taint = self.chain_taint(function, chain, upto, at)
		if taint is None:
			return None
		after = rest[chain.end:].lstrip(" \t\n)")
		if after == "" or after.startswith("+") and not after.startswith("++"):
			return taint
		if after[0] in ",;":
			return taint
		return None


def body(source: Source, function: Function) -> str:
	return source.text[function.start:function.end]


ASSIGN = re.compile(r"(?<![=!<>+\-*/%&|^])=(?!=)")


def statements(text: str):
	"""(offset, statement) for each ; { } separated piece."""
	last = 0
	for match in re.finditer(r"[;{}]", text):
		yield last, text[last:match.start()]
		last = match.end()
	yield last, text[last:]


def seed(directory: Directory) -> None:
	for source in directory.sources:
		text = source.text
		for function in source.functions:
			# ioctl and control hooks
			if not function.define and re.search(r"(?i)ioctl|control",
					function.name):
				# the op code is not the first parameter: a hook has a
				# cookie first (usb_ioctl() of the USB module, called by
				# drivers only, has none)
				for k in range(2, len(function.params)):
					kind, name = function.params[k]
					previous = function.params[k - 1][0]
					if (re.search(r"\bvoid\s*\*$", kind)
							and re.search(r"\b(u?int(32)?|uint32_t|u_?long|"
								r"unsigned|int32_t)\b", previous)
							and "*" not in previous):
						directory.mark_local(function, name, Taint(
							f"the ioctl buffer of {function.name}()", "ioctl"))
						break
			if not function.define and function.name.startswith("_user_"):
				for kind, name in function.params:
					if "*" in kind:
						directory.mark_local(function, name, Taint(
							f"a user pointer of the system call "
							f"{function.name}()", "syscall"))
		# areas with user access, and the known sources
		for match in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", text):
			name = match.group(1)
			if name not in AREA_CALLS and name not in KNOWN_SOURCES:
				continue
			open_at = match.end() - 1
			end = match_close(text, open_at)
			if end < 0:
				continue
			args = split_args(text[open_at + 1:end - 1])
			function = enclosing(source, match.start())
			if name in KNOWN_SOURCES:
				index, why = KNOWN_SOURCES[name]
				if name == "allocate_memory" and not re.search(
						r"->\s*$", text[max(0, match.start() - 4):match.start()]):
					continue
				if index < len(args) and function is not None \
						and not function.define:
					mark_target(directory, function, args[index],
						Taint(why, "area"))
				continue
			if not any(USER_PROTECTION.search(a) for a in args):
				continue
			if name in ("Map", "Create") and not re.search(r"[.>]\s*$",
					text[max(0, match.start() - 4):match.start()]):
				continue
			index = AREA_CALLS[name]
			target = args[index] if index < len(args) else ""
			line = source.line(match.start())
			label = target_name(target) or "?"
			directory.user_areas.append(Finding("user-area", source.path,
				line, label, f"{name}() creates an area with user access "
				f"({label}); the kernel must never read or write through it"))
			if target and function is not None and not function.define:
				mark_target(directory, function, target, Taint(
					f"the area of {name}() at {source.path}:{line} has user "
					"access", "area"))
	folder = os.path.dirname(directory.sources[0].path)
	for (where, field), why in KNOWN_FIELDS.items():
		if folder.endswith("/" + where):
			directory.fields.setdefault(field, Taint(why, "area"))


def target_name(expr: str) -> str | None:
	expr = re.sub(r"^\(\s*void\s*\*\*\s*\)\s*", "", expr.strip())
	expr = expr.lstrip("&").strip()
	match = re.search(r"([A-Za-z_]\w*)\s*$", expr)
	return match.group(1) if match else None


def mark_target(directory: Directory, function: Function, expr: str,
		taint: Taint) -> None:
	expr = re.sub(r"^\(\s*\w+\s*\*\*?\s*\)\s*", "", expr.strip())
	if not expr.startswith("&"):
		# a pointer parameter passed on: its caller's variable
		return
	chain = read_chain(expr[1:].strip(), 0)
	if chain is None or chain.parts[-1][0] in ("[", "("):
		return
	if len(chain.parts) == 1:
		directory.mark_local(function, chain.parts[0][1], taint)
	else:
		directory.mark_field(chain.parts[-1][1], taint)


def enclosing(source: Source, offset: int) -> Function | None:
	for function in source.functions:
		if function.start <= offset < function.end:
			return function
	return None


def update_kills(directory: Directory, source: Source, function: Function,
		text: str) -> None:
	"""Record where a tainted local gets a value that is not tainted."""
	for offset, statement in statements(text):
		match = re.match(r"\s*([A-Za-z_]\w*)\s*=(?!=)(.*)$", statement, re.S)
		if not match:
			continue
		key = directory.local_key(function, match.group(1))
		if key not in directory.locals:
			continue
		at = offset + match.start(2)
		if directory.expr_taint(function, match.group(2), None) is None:
			kills = directory.kills.setdefault(key, [])
			if at not in kills:
				kills.append(at)


CASE = re.compile(r"\b(?:case\b[^:;]*[^:]|default\s*):(?!:)")


def clause(text: str, at: int) -> str:
	"""The case clause of a switch that holds offset at, or the whole
	function when it is not in one."""
	starts = [m.start() for m in CASE.finditer(text)]
	before = [s for s in starts if s <= at]
	if not before:
		return text
	after = [s for s in starts if s > at]
	return text[before[-1]:after[0] if after else len(text)]


def kernel_buffer(text: str, at: int, name: str, taint: Taint) -> bool:
	"""An ioctl or syscall pointer that this case of the hook (the whole
	function when it has no switch) takes from kernel callers only: it
	checks IS_KERNEL_ADDRESS() on it (Haiku's B_TRIM_DEVICE,
	ETHER_SEND_NET_BUFFER), or it copies it with a user_*() call in one
	branch and uses it directly in the other, chosen by a test that names
	the user or the kernel (copy_port_message)."""
	if taint.kind == "area":
		return False
	word = re.escape(name)
	part = clause(text, at)
	if re.search(r"\bIS_KERNEL_ADDRESS\s*\(\s*(\([^()]*\)\s*)?" + word
			+ r"\b", part):
		return True
	# if (... || IS_USER_ADDRESS(buffer) ...) return ...: refuses a user
	# address, so what follows has a kernel one (not !IS_USER_ADDRESS(),
	# which checks for a user address and needs user_memcpy() after it)
	for match in re.finditer(r"\bif\s*\(", part):
		end = match_close(part, match.end() - 1)
		if end < 0 or not re.match(r"\s*return\b", part[end:end + 40]):
			continue
		if re.search(r"(?<![!\w])\s*IS_USER_ADDRESS\s*\(\s*(\([^()]*\)\s*)?"
				+ word + r"\b", part[match.end():end]) and not re.search(
				r"!\s*IS_USER_ADDRESS\s*\(\s*(\([^()]*\)\s*)?" + word
				+ r"\b", part[match.end():end]):
			return True
	copies = re.search(r"\buser_\w+\s*\([^;]*\b" + word + r"\b", part)
	choice = re.search(r"\bif\s*\([^;{]*(IS_USER_ADDRESS|IS_KERNEL_ADDRESS|"
		r"\b\w*(?i:user|kernel)\w*\b)", part)
	return bool(copies and choice)


def propagate(directory: Directory) -> None:
	# a kill found while an address was not known yet may be wrong now
	directory.kills = {}
	for source in directory.sources:
		for function in source.functions:
			if function.define:
				continue
			text = body(source, function)
			update_kills(directory, source, function, text)
			for offset, statement in statements(text):
				match = ASSIGN.search(statement)
				if not match:
					continue
				lhs = statement[:match.start()].rstrip()
				rhs = statement[match.end():]
				at = offset + match.end()
				taint = directory.expr_taint(function, rhs, at)
				if taint is None or lhs.endswith("]"):
					continue
				target = re.search(r"([A-Za-z_]\w*(?:\s*(?:\.|->)\s*"
					r"[A-Za-z_]\w*)*)\s*$", lhs)
				if not target or re.fullmatch(r"[\s(]*\*[\s(*]*",
						lhs[:target.start()]):
					# *out = address stores the address, the pointer out
					# itself stays what it was
					continue
				parts = re.split(r"\s*(?:\.|->)\s*", target.group(1))
				if len(parts) == 1:
					directory.mark_local(function, parts[0], taint)
				else:
					directory.mark_field(parts[-1], taint)
			# a function that returns the address
			for match in re.finditer(r"\breturn\b([^;]*);", text):
				taint = directory.expr_taint(function, match.group(1),
					match.start(1))
				if taint is not None:
					directory.mark_call(function.name, taint)
			# an argument passed to a function of this directory
			for match in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", text):
				name = match.group(1)
				if name not in directory.by_name or name in KEYWORDS:
					continue
				end = match_close(text, match.end() - 1)
				if end < 0:
					continue
				for index, arg in enumerate(split_args(
						text[match.end():end - 1])):
					taint = directory.expr_taint(function, arg, match.start())
					if taint is None:
						continue
					chain = read_chain(strip_prefix(arg), 0)
					if chain and kernel_buffer(text, match.start(),
							chain.parts[-1][1], taint):
						continue
					directory.mark_param(name, index, taint)


def unary_star(text: str, at: int) -> bool:
	j = at - 1
	while j >= 0 and text[j] in " \t\n":
		j -= 1
	if j < 0 or text[j] in "=(,;{}!&|?:+-~<>[*%/^":
		return True
	word = re.search(r"([A-Za-z_]\w*)$", text[max(0, j - 40):j + 1])
	return bool(word) and word.group(1) in ("return", "case", "sizeof")


def address_of(text: str, at: int) -> bool:
	"""The expression at offset at is the operand of a unary &: its address
	is taken, nothing is read (&((touchpad_read*)buffer)->timeout)."""
	j = at - 1
	while j >= 0 and text[j] in " \t\n(":
		j -= 1
	return j >= 0 and text[j] == "&" and unary_star(text, j)


def operand_after(text: str, start: int) -> str:
	"""The operand that starts at start, up to an operator at depth 0."""
	depth = 0
	i = start
	while i < len(text):
		c = text[i]
		if c in "([":
			depth += 1
		elif c in ")]":
			if depth == 0:
				break
			depth -= 1
		elif depth == 0 and (c in ";,?:{}" or (c == "=" and text[i + 1:i + 2]
				!= "=") or text.startswith(("==", "!=", "&&", "||", "<", ">"),
				i) and not text.startswith("->", i - 1)):
			break
		i += 1
	return text[start:i]


def chain_name(expr: str) -> str:
	chain = read_chain(strip_prefix(expr), 0)
	if chain is None:
		return "?"
	if chain.parts[-1][0] == "(":
		return chain.parts[0][1] + "()"
	if chain.parts[-1][0] == "[":
		return chain.parts[-2][1]
	return chain.parts[-1][1]


def user_access_windows(text: str) -> list[tuple[int, int]]:
	"""Stretches between arch_cpu_enable_user_access() (or set_ac()) and
	arch_cpu_disable_user_access() (or clear_ac()): the kernel opened user
	access there on purpose, as user_memcpy() does."""
	windows = []
	for match in re.finditer(r"\b(arch_cpu_enable_user_access|set_ac)\s*\(",
			text):
		end = re.compile(r"\b(arch_cpu_disable_user_access|clear_ac)\s*\(") \
			.search(text, match.end())
		windows.append((match.end(), end.start() if end else len(text)))
	return windows


def find_access(directory: Directory) -> list[Finding]:
	findings = []
	seen = set()

	windows: list[tuple[int, int]] = []
	directory.kills = {}

	def report(source, function, offset, name, taint, how):
		if any(start <= offset < end for start, end in windows):
			return
		line = source.line(function.start + offset)
		key = (source.path, line, name)
		if key in seen:
			return
		seen.add(key)
		findings.append(Finding("access", source.path, line, name,
			f"{how} {name} in {function.name}(): {taint.why}; use a "
			"kernel-only mapping or user_memcpy()/user_memset()",
			function.name))

	for source in directory.sources:
		for function in source.functions:
			text = body(source, function)
			if not function.define:
				update_kills(directory, source, function, text)
			windows[:] = user_access_windows(text)

			def skip(name, taint, at):
				return kernel_buffer(text, at, name.rstrip("()"), taint)

			# p->x, p[i], f()[i], s->field[i], s->field->x
			for match in re.finditer(r"(?<![\w.>:])[A-Za-z_]\w*", text):
				if match.start() >= 2 and text[match.start() - 2:
						match.start()] == "->":
					continue
				if not FOLLOWED.match(text, match.end()):
					continue
				chain = read_chain(text, match.start())
				if chain is None or len(chain.parts) < 2:
					continue
				for k in range(1, len(chain.parts)):
					sep = chain.parts[k][0]
					if sep not in ("->", "["):
						continue
					if chain.parts[k - 1][0] == "(" and k - 1 != 1:
						continue
					taint = directory.chain_taint(function, chain, k,
						match.start())
					if taint is None:
						continue
					name = chain.parts[k - 1][1] if chain.parts[k - 1][0] \
						!= "(" else chain.parts[0][1] + "()"
					if skip(name, taint, match.start()) or (
							k == len(chain.parts) - 1 and sep == "->"
							and address_of(text, match.start())):
						break
					report(source, function, match.start(), name, taint,
						"reads or writes through")
					break
			# *p, *(T*)(p + n)
			for match in re.finditer(r"\*", text):
				if not unary_star(text, match.start()):
					continue
				operand = operand_after(text, match.end())
				taint = directory.expr_taint(function, operand, match.start())
				if taint is None:
					continue
				name = chain_name(operand)
				if skip(name, taint, match.start()):
					continue
				report(source, function, match.start(), name, taint,
					"dereferences")
			# ((T*)p)->x, ((T*)p)[i]
			for match in re.finditer(r"\(", text):
				if re.search(r"[\w\])]\s*$",
						text[max(0, match.start() - 80):match.start()]):
					continue  # a call or a cast's own parentheses
				if not CAST_START.match(text, match.start() + 1):
					continue
				end = match_close(text, match.start())
				if end < 0:
					continue
				arrow = ARROW.match(text, end)
				if not arrow:
					continue
				inner = text[match.start() + 1:end - 1]
				if not CAST.match(inner.lstrip()) and not CXX_CAST.match(
						inner.lstrip()):
					continue
				taint = directory.expr_taint(function, inner, match.start())
				if taint is None:
					continue
				name = chain_name(inner)
				if skip(name, taint, match.start()):
					continue
				after = arrow.end()
				if arrow.group(1).startswith("->") and address_of(text,
						match.start()) and not FOLLOWED.match(text, after):
					continue
				report(source, function, match.start(), name, taint,
					"reads or writes through")
			# memcpy(p, ...), strlen(p), ...
			for match in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", text):
				call = match.group(1)
				if call not in MEMORY_CALLS:
					continue
				if text[max(0, match.start() - 5):match.start()].endswith(
						("user_", "->", ".")):
					continue
				end = match_close(text, match.end() - 1)
				if end < 0:
					continue
				args = split_args(text[match.end():end - 1])
				only = MEMORY_CALLS[call]
				for index, arg in enumerate(args):
					if only is not None and index != only:
						continue
					taint = directory.expr_taint(function, arg, match.start())
					if taint is None:
						continue
					name = chain_name(arg)
					if skip(name, taint, match.start()):
						continue
					report(source, function, match.start(), name, taint,
						f"{call}() on")
	return findings


# --- running --------------------------------------------------------------

def kernel_file(path: str) -> bool:
	return (path.startswith("distro/") and path.endswith(SOURCE_EXTENSIONS)
		and any(part in "/" + path for part in KERNEL_PARTS)
		and not path.startswith("distro/third_party/")
		and not any(part in path for part in USER_SPACE_PARTS))


@dataclass
class AllowLine:
	kind: str
	path: str
	name: str
	reason: str
	line: int
	used: bool = False


def read_allow(read: Reader) -> tuple[list[AllowLine], list[str]]:
	text = read(ALLOW)
	if text is None:
		return [], [f"{ALLOW} is missing"]
	lines, errors = [], []
	for number, raw in enumerate(text.splitlines(), 1):
		if not raw.strip() or raw.lstrip().startswith("#"):
			continue
		fields = raw.split("\t")
		if len(fields) != 4 or not fields[3].strip():
			errors.append(f"{ALLOW}:{number}: needs four tab-separated "
				"fields: kind, path, name, reason")
			continue
		if fields[0] not in ("access", "user-area"):
			errors.append(f"{ALLOW}:{number}: kind is access or user-area, "
				f"not {fields[0]}")
			continue
		lines.append(AllowLine(fields[0], fields[1], fields[2],
			fields[3].strip(), number))
	return lines, errors


def find_problems(read: Reader, paths: list[str]
		) -> tuple[list[Finding], list[str], int]:
	"""(findings not allowed, errors, files read). paths is every file of
	the repository; the kernel files among them are read."""
	groups: dict[str, list[Source]] = {}
	count = 0
	for path in sorted(p for p in paths if kernel_file(p)):
		text = read(path)
		if text is None:
			continue
		count += 1
		stripped = strip_dead(strip_code(text))
		groups.setdefault(os.path.dirname(path), []).append(
			Source(path, stripped, find_functions(path, stripped)))
	findings = []
	for _, sources in sorted(groups.items()):
		directory = Directory(sources)
		seed(directory)
		for _ in range(8):
			directory.changed = False
			propagate(directory)
			if not directory.changed:
				break
		findings.extend(directory.user_areas)
		findings.extend(find_access(directory))
	allow, errors = read_allow(read)
	left = []
	for finding in findings:
		match = [a for a in allow if a.kind == finding.kind
			and a.path == finding.path and a.name in (finding.name,
				f"{finding.function}():{finding.name}")]
		for entry in match:
			entry.used = True
		if not match:
			left.append(finding)
	for entry in allow:
		if not entry.used:
			errors.append(f"{ALLOW}:{entry.line}: {entry.kind} {entry.path} "
				f"{entry.name} matches no finding any more; remove the line")
	return left, errors, count


def working_tree_paths() -> list[str]:
	paths = []
	for folder, dirs, files in os.walk(ROOT / "distro"):
		dirs.sort()
		for name in files:
			paths.append(os.path.relpath(os.path.join(folder, name), ROOT)
				.replace(os.sep, "/"))
	return paths


def main() -> int:
	parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
	parser.add_argument("--rev", help="read the files of this git revision "
		"instead of the working tree")
	args = parser.parse_args()

	if args.rev:
		try:
			listing = subprocess.run(["git", "-C", str(ROOT), "ls-tree", "-r",
				"--name-only", args.rev, "--", "distro", ALLOW],
				check=True, stdout=subprocess.PIPE).stdout.decode()
		except subprocess.CalledProcessError as error:
			print(f"error: {error}", file=sys.stderr)
			return 2
		paths = listing.splitlines()

		def read(path: str) -> str | None:
			result = subprocess.run(["git", "-C", str(ROOT), "show",
				f"{args.rev}:{path}"], stdout=subprocess.PIPE,
				stderr=subprocess.DEVNULL)
			if result.returncode != 0:
				return None
			return result.stdout.decode("utf-8", "replace")
	else:
		paths = working_tree_paths()

		def read(path: str) -> str | None:
			try:
				return (ROOT / path).read_text("utf-8", "replace")
			except OSError:
				return None

	findings, errors, count = find_problems(read, paths)
	for finding in findings:
		print(f"FAIL smap {finding.kind} {finding.path}:{finding.line}: "
			f"{finding.message}")
	for error in errors:
		print(f"FAIL smap {error}")
	problems = len(findings) + len(errors)
	print(f"{'FAIL' if problems else 'PASS'} smap: {count} kernel files "
		f"checked, {problems} problems")
	return 1 if problems else 0


if __name__ == "__main__":
	sys.exit(main())
