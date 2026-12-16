#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""See what other Haiku-based projects change in code that came from R5.

Read-only report, so R5 can take their fixes back (docs/LICENSING.md,
"Taking fixes back from other forks"). It never pushes, comments or opens
issues.

Usage (Windows Python from the checkout; never run git from WSL here):
	py scripts/track-forks.py                     # the last 7 days, Markdown
	py scripts/track-forks.py --since 2026-12-01  # from that day until now
	py scripts/track-forks.py --json              # for the weekly task
	py scripts/track-forks.py --issue             # ready GitHub issue texts
	py scripts/track-forks.py --source renkuos --r5-ref origin/pr-branch

Options:
	--since DATE     first day (YYYY-MM-DD, UTC); default: 7 days ago.
	--until DATE     last day, inclusive; default: today.
	--source NAME    renkuos, airos or haiku; repeat for more. Default: all.
	--r5-ref REF     the R5 revision to compare with; default origin/main
	                 (fetched first, unless --no-fetch).
	--no-fetch       use the cached clones and refs as they are.
	--max-lines N    diff lines shown per file in Markdown (default 30).

Sources (fetch-only, shallow, --filter=blob:none, kept in
<git common dir>/track-forks/<name>.git, outside every worktree):
	renkuos  https://github.com/RenkuOS/Source, branch main, and its open
	         pull requests (gh api).
	airos    https://github.com/airos-works/haiku, branch master, and its
	         open pull requests.
	haiku    https://github.com/haiku/haiku (the GitHub mirror of the
	         upstream remote: review.haiku-os.org serves neither
	         --filter nor --shallow-since).

What counts as R5 code, read from the R5 revision:
	- a file under distro/ whose header names "R5 Operating System
	  Contributors" or "R5OS Contributors": all its lines;
	- the SPDX-Snippet blocks with that copyright inside other distro/ files;
	- a file in the other project whose own header names R5 or R5OS (a fork
	  often drops our snippet tags and adds a copyright line instead).
	A distro/ file sits at distro/<tree>/<path> and is copied to <path> in
	the Haiku tree (scripts/apply-overlay.sh and the apply-*.py it runs,
	for example apply-rest-native.py). A file of theirs matches when its
	path is <path>, or ends in the same directory and name (two path parts,
	three for common names such as Jamfile), like check-pr-policy.py's
	HaikuTree.candidate().

What it reports, per source, for commits in the date range:
	1. commits that touch R5 code, with the changed lines (only R5's own
	   files and our snippet blocks; for other lines of a file R5 keeps a
	   copy of only the counts) and the pull request, if any;
	2. commits whose message names R5 (R5 Operating System, R5OS,
	   r5-operating-system, a Ported-from: line);
	3. open pull requests that touch R5 code or name R5.
	Each hit says whether R5 has the same code, line by line with the
	whitespace folded: "yes" (R5 still has at least 80 % of the lines they
	removed, or for a pure addition the lines around it: R5 is affected),
	"already" (at least 60 % of their new lines are in R5), "changed since"
	(neither: R5 rewrote that code, or fixed it another way), or "unknown"
	(no R5 file). Verdicts: "act" (yes), "already", "noise" (changed since
	or unknown), "copy" (only Haiku's lines in a file R5 keeps a copy of,
	outside our snippets; counted and listed in one line each).
	A pull request is listed when its patch touches an R5 file or a line
	of our snippets; a commit in several stacked pull requests is shown
	under the first.

Needs git and an authenticated gh (GitHub API, read-only calls).
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import pathlib
import re
import subprocess
import sys
from dataclasses import asdict, dataclass, field

SOURCES = {
	"renkuos": {
		"title": "RenkuOS",
		"url": "https://github.com/RenkuOS/Source.git",
		"github": "RenkuOS/Source",
		"branch": "main",
		"license": "Haiku's License.md (MIT) for the repository; files keep "
			"their own licence (check the header)",
	},
	"airos": {
		"title": "air/OS",
		"url": "https://github.com/airos-works/haiku.git",
		"github": "airos-works/haiku",
		"branch": "master",
		"license": "MIT headers on new files in airos-works/haiku; the AMD "
			"driver (airos-works/linux-drm) is GPL-2.0-only and the "
			"applications state no licence (docs/ROADMAP.md)",
	},
	"haiku": {
		"title": "Haiku",
		"url": "https://github.com/haiku/haiku.git",
		"github": None,
		"branch": "master",
		"license": "MIT for most of Haiku; check the file header",
	},
}

R5_RE = re.compile(r"R5OS|R5 Operating System", re.IGNORECASE)
MENTION_RE = re.compile(
	r"R5 Operating System|\bR5OS\b|r5-operating-system|Ported-from:[^\n]*\br5",
	re.IGNORECASE)
COPYRIGHT_RE = re.compile(r"copyright|SPDX-FileCopyrightText|\(c\)|©",
	re.IGNORECASE)
LICENSE_RE = re.compile(r"SPDX-License-Identifier:\s*(\S+)")
SNIPPET_BEGIN = "SPDX-SnippetBegin"
SNIPPET_END = "SPDX-SnippetEnd"
HEADER_LINES = 40
TEXT_SKIP = (".png", ".jpg", ".jpeg", ".gif", ".ico", ".hvif", ".icns",
	".ttf", ".otf", ".woff", ".woff2", ".bin", ".zip", ".gz", ".bz2", ".xz",
	".tar", ".pdf", ".wav", ".ogg", ".mp3", ".svgz", ".bgr", ".hpkg",
	".catkeys")
SKIP_TREES = ("distro/third_party/", "distro/fonts/", "distro/firmware/",
	"distro/catalogs/", "distro/artwork/")
COMMON_NAMES = {"Jamfile", "Makefile", "README", "README.md", "main.cpp",
	"main.c", "Jamrules", "CMakeLists.txt", "LICENSE", "meson.build",
	"Info.plist"}
TRIVIAL = {"", "{", "}", "};", "})", "{}", "*/", "/*", "*", "//", "#",
	"else", "} else {", "break;", "return;", "#endif"}


def log(message: str) -> None:
	print(message, file=sys.stderr, flush=True)


# --- git ---------------------------------------------------------------------

def git(repo: str | None, *args: str, check: bool = True,
		data: bytes | None = None, env: dict | None = None) -> bytes:
	command = ["git"] + (["-C", repo] if repo else []) + list(args)
	result = subprocess.run(command, input=data, stdout=subprocess.PIPE,
		stderr=subprocess.PIPE,
		env={**os.environ, **env} if env else None)
	if check and result.returncode != 0:
		raise SystemExit(f"git {' '.join(args)}: "
			+ result.stderr.decode("utf-8", "replace").strip())
	return result.stdout


def text(data: bytes | None) -> str:
	if data is None:
		return ""
	return data.decode("utf-8", "replace").replace("\r\n", "\n")


class Blobs:
	"""Reads objects of one repository through git cat-file --batch."""

	def __init__(self, repo: str | None):
		self.repo = repo
		command = ["git"] + (["-C", repo] if repo else []) + [
			"cat-file", "--batch"]
		self.process = subprocess.Popen(command, stdin=subprocess.PIPE,
			stdout=subprocess.PIPE)
		self.cache: dict[str, bytes | None] = {}

	def get(self, spec: str) -> bytes | None:
		if spec in self.cache:
			return self.cache[spec]
		self.process.stdin.write(spec.encode("utf-8", "surrogateescape")
			+ b"\n")
		self.process.stdin.flush()
		header = self.process.stdout.readline().split()
		data = None
		if len(header) == 3:
			body = self.process.stdout.read(int(header[2]))
			self.process.stdout.read(1)
			if header[1] == b"blob":
				data = body
		self.cache[spec] = data
		return data

	def close(self) -> None:
		self.process.stdin.close()
		self.process.wait()


def missing(repo: str | None, object_ids: list[str]) -> list[str]:
	if not object_ids:
		return []
	# Without GIT_NO_LAZY_FETCH, git fetches every missing blob on its own.
	out = git(repo, "cat-file", "--batch-check", check=False,
		data="".join(o + "\n" for o in object_ids).encode(),
		env={"GIT_NO_LAZY_FETCH": "1"})
	return [line.split()[0] for line in text(out).splitlines()
		if line.endswith(" missing")]


def prefetch(repo: str | None, remote: str, object_ids: list[str]) -> None:
	"""Fetch the missing blobs of a partial clone in one request."""
	wanted = missing(repo, sorted(set(o for o in object_ids
		if o and set(o) != {"0"})))
	for start in range(0, len(wanted), 2000):
		git(repo, "-c", "fetch.negotiationAlgorithm=noop", "fetch", remote,
			"--no-tags", "--no-write-fetch-head", "--recurse-submodules=no",
			"--filter=blob:none", "--stdin", check=False,
			data="".join(o + "\n" for o in wanted[start:start + 2000])
				.encode())


def gh_json(path: str, jq: str | None = None) -> list:
	"""gh api GET, paginated; each --jq result line parsed as JSON."""
	command = ["gh", "api", "--paginate", path]
	if jq:
		command += ["--jq", jq]
	result = subprocess.run(command, stdout=subprocess.PIPE,
		stderr=subprocess.PIPE)
	if result.returncode != 0:
		log(f"gh api {path}: "
			+ result.stderr.decode("utf-8", "replace").strip())
		return []
	return [json.loads(line) for line in text(result.stdout).splitlines()
		if line.strip()]


# --- R5 code -----------------------------------------------------------------

def snippet_cover(lines: list[str]) -> list[bool]:
	"""Lines inside an SPDX-Snippet block whose copyright is R5's."""
	covered = [False] * len(lines)
	start = None
	for number, line in enumerate(lines):
		if SNIPPET_BEGIN in line and start is None:
			start = number
		if SNIPPET_END in line and start is not None:
			block = lines[start:number + 1]
			if any(R5_RE.search(item) for item in block[:4]):
				for index in range(start, number + 1):
					covered[index] = True
			start = None
	return covered


def r5_header(lines: list[str]) -> bool:
	"""The file's own header names R5 as a copyright holder."""
	for line in lines[:HEADER_LINES]:
		if "SPDX-Snippet" in line:
			continue
		if R5_RE.search(line) and COPYRIGHT_RE.search(line):
			return True
	return False


def license_of(lines: list[str]) -> str:
	for line in lines[:HEADER_LINES]:
		match = LICENSE_RE.search(line)
		if match and "Snippet" not in line:
			return match.group(1).rstrip("*/ ")
	header = " ".join(lines[:HEADER_LINES])
	if "MIT License" in header or "MIT license" in header:
		return "MIT (header text)"
	if "GNU General Public License" in header:
		return "GPL (header text, check the version)"
	return ""


@dataclass
class R5File:
	path: str        # distro/... in R5
	haiku_path: str  # where it lands in a Haiku tree
	kind: str        # "file" (R5's own) or "snippets"


class R5Index:
	def __init__(self, ref: str):
		self.ref = ref
		self.blobs = Blobs(None)
		self.by_name: dict[str, list[R5File]] = {}
		self.by_haiku: dict[str, R5File] = {}
		self.snippets: dict[str, set[str]] = {}
		entries = []
		out = text(git(None, "ls-tree", "-r", "-z", "--full-tree", ref,
			"distro/"))
		for entry in out.split("\0"):
			if not entry:
				continue
			info, path = entry.split("\t", 1)
			if path.startswith(SKIP_TREES) or path.lower().endswith(
					TEXT_SKIP) or info.split()[1] != "blob":
				continue
			entries.append((path, info.split()[2]))
		prefetch(None, "origin", [oid for _, oid in entries])
		for path, oid in entries:
			data = self.blobs.get(oid)
			if data is None or b"\0" in data[:4096]:
				continue
			body = text(data)
			if not R5_RE.search(body):
				continue
			lines = body.split("\n")
			if r5_header(lines):
				kind = "file"
			elif any(snippet_cover(lines)):
				kind = "snippets"
			else:
				continue
			parts = path.split("/")
			item = R5File(path, "/".join(parts[2:]), kind)
			self.by_name.setdefault(parts[-1], []).append(item)
			self.by_haiku[item.haiku_path] = item
		log(f"R5 code at {ref}: {sum(len(v) for v in self.by_name.values())}"
			" files")

	def match(self, path: str) -> R5File | None:
		if path in self.by_haiku:
			return self.by_haiku[path]
		parts = path.split("/")
		need = 3 if parts[-1] in COMMON_NAMES else 2
		best, best_tail = None, 0
		for item in self.by_name.get(parts[-1], []):
			other = item.path.split("/")[2:]
			tail = 0
			while (tail < min(len(other), len(parts))
					and other[-1 - tail] == parts[-1 - tail]):
				tail += 1
			if tail > best_tail:
				best, best_tail = item, tail
		return best if best_tail >= need else None

	def lines(self, item: R5File) -> list[str]:
		return text(self.blobs.get(f"{self.ref}:{item.path}")).split("\n")

	def snippet_lines(self, item: R5File) -> set[str]:
		"""Lines (folded, 20 characters or more) inside our snippets."""
		if item.path not in self.snippets:
			lines = self.lines(item)
			self.snippets[item.path] = {line for line in norm(
				[l for l, inside in zip(lines, snippet_cover(lines))
				if inside]) if len(line) >= 20}
		return self.snippets[item.path]

	def touches(self, path: str, patch: str) -> bool:
		"""A pull request's patch of path touches R5 code (or may)."""
		item = self.match(path)
		if item is None:
			return False
		if item.kind == "file":
			return True
		ours = self.snippet_lines(item)
		return any(line in ours for hunk in parse_hunks(patch)
			for line in norm(hunk.side(" -")))


# --- diffs -------------------------------------------------------------------

@dataclass
class Hunk:
	old_start: int
	new_start: int
	lines: list[tuple[str, str]]  # (" ", "-", "+"), text

	def side(self, tags: str) -> list[str]:
		return [t for tag, t in self.lines if tag in tags]


def parse_hunks(diff: str) -> list[Hunk]:
	hunks = []
	for line in diff.split("\n"):
		if line.startswith("@@"):
			match = re.match(r"@@ -(\d+)(?:,\d+)? \+(\d+)", line)
			if match:
				hunks.append(Hunk(int(match.group(1)), int(match.group(2)),
					[]))
			continue
		if hunks and line[:1] in (" ", "-", "+") and not line.startswith(
				("--- ", "+++ ")):
			hunks[-1].lines.append((line[0], line[1:]))
		elif hunks and line.startswith("\\"):
			continue
	return hunks


def norm(lines: list[str]) -> list[str]:
	result = []
	for line in lines:
		line = " ".join(line.split())
		if line not in TRIVIAL:
			result.append(line)
	return result


def share(lines: list[str], ours: set[str]) -> float | None:
	"""Which part of these (folded, non-trivial) lines R5's file has."""
	if not lines:
		return None
	return sum(line in ours for line in lines) / len(lines)


def file_status(hunks: list[Hunk], ours: set[str]) -> str:
	"""Compare the lines of their change with R5's file, line by line.

	already: most of their new lines are in R5. yes: R5 still has the
	lines they removed (or, for a pure addition, the lines around it and
	not the new ones). changed since: neither; R5's code differs here.
	"""
	added = norm([line for h in hunks for line in h.side("+")])
	removed = norm([line for h in hunks for line in h.side("-")])
	context = norm([line for h in hunks for line in h.side(" ")])
	added_share = share(added, ours)
	if added_share is not None and added_share >= 0.6:
		return "already"
	removed_share = share(removed, ours)
	if removed_share is not None:
		if removed_share >= 0.8:
			return "yes"
		if removed_share <= 0.2 and (share(context, ours) or 0) >= 0.8:
			return "already"
		return "changed since"
	if (share(context, ours) or 0) >= 0.8:
		return "yes"
	return "changed since"


def combine(statuses: list[str]) -> str:
	if not statuses:
		return "unknown"
	if "yes" in statuses:
		return "yes"
	if all(s == "already" for s in statuses):
		return "already"
	if "already" in statuses:
		return "partly already"
	if all(s == "unknown" for s in statuses):
		return "unknown"
	return "changed since"


# --- hits --------------------------------------------------------------------

@dataclass
class FileHit:
	path: str
	r5_path: str | None
	scope: str         # file, snippets, copy, mention
	added: int
	removed: int
	status: str
	license: str
	diff: list[str] = field(default_factory=list)


@dataclass
class Hit:
	source: str
	sha: str
	date: str
	author: str
	subject: str
	message: str
	mentions_r5: bool
	link: str
	pulls: list[str] = field(default_factory=list)
	open_pr: int | None = None
	files: list[FileHit] = field(default_factory=list)
	status: str = "unknown"
	verdict: str = "noise"  # act, already, noise, copy


@dataclass
class OpenPR:
	number: int
	title: str
	url: str
	author: str
	updated: str
	draft: bool
	mentions_r5: bool
	paths: list[str]
	commits: list[str] = field(default_factory=list)


class Source:
	def __init__(self, name: str, cache: pathlib.Path, since: str, until: str,
			fetch: bool, suffix: str = ""):
		self.name = name
		self.info = SOURCES[name]
		self.cache = cache
		# Pull request heads go to <name>-pulls.git: a --depth fetch of
		# one would cut the shallow history of the branch beside it.
		self.repo = str(cache / f"{name}{suffix}.git")
		self.since = since
		self.until = until
		self.blobs: Blobs | None = None
		self.diffs: dict[tuple[str, str], str] = {}
		if not pathlib.Path(self.repo).is_dir():
			git(None, "init", "-q", "--bare", self.repo)
		for key, value in (("url", self.info["url"]), ("pushurl", "DISABLED"),
				("promisor", "true"), ("partialclonefilter", "blob:none")):
			git(self.repo, "config", f"remote.origin.{key}", value)
		self.ref = f"refs/heads/{self.info['branch']}"
		if fetch and not suffix:
			margin = (dt.date.fromisoformat(since) - dt.timedelta(days=21))
			log(f"{name}: fetching {self.info['branch']} since {margin}")
			git(self.repo, "fetch", "-q", "--no-tags", "--filter=blob:none",
				f"--shallow-since={margin.isoformat()}", "origin",
				f"+{self.ref}:{self.ref}")
		self.blobs = Blobs(self.repo)

	def link(self, sha: str, message: str) -> str:
		if self.info["github"]:
			return f"https://github.com/{self.info['github']}/commit/{sha}"
		change = re.search(r"^Change-Id: (I[0-9a-f]+)", message, re.M)
		if change:
			return f"https://review.haiku-os.org/q/{change.group(1)}"
		return f"https://git.haiku-os.org/haiku/commit/?id={sha}"

	def commits(self, revs: list[str], no_walk: bool) -> list[dict]:
		"""Commits with their changed files and blob ids."""
		args = ["-c", "core.quotePath=false", "log", "--no-merges", "--raw", "-M", "--no-abbrev",
			"--format=%x01%H%x00%aI%x00%an%x00%B%x02"]
		if no_walk:
			args.append("--no-walk=unsorted")
		else:
			args += [f"--since={self.since}T00:00:00Z",
				f"--until={self.until}T23:59:59Z"]
		out = text(git(self.repo, *args, *revs))
		result = []
		for chunk in out.split("\x01")[1:]:
			head, _, raw = chunk.partition("\x02")
			sha, date, author, message = head.split("\0", 3)
			files = []
			for line in raw.strip().split("\n"):
				if not line.startswith(":"):
					continue
				meta, *paths = line.split("\t")
				fields = meta.split()
				files.append({"old": fields[2], "new": fields[3],
					"status": fields[4], "old_path": paths[0],
					"path": paths[-1]})
			result.append({"sha": sha, "date": date, "author": author,
				"message": message.strip(), "files": files})
		return result

	def blob_lines(self, oid: str) -> list[str]:
		if not oid or set(oid) == {"0"}:
			return []
		return text(self.blobs.get(oid)).split("\n")

	def analyse(self, commit: dict, index: R5Index, max_lines: int
			) -> Hit | None:
		mentions = bool(MENTION_RE.search(commit["message"]))
		hit = Hit(self.name, commit["sha"], commit["date"][:10],
			commit["author"], commit["message"].split("\n")[0],
			commit["message"], mentions,
			self.link(commit["sha"], commit["message"]))
		for change in commit["files"]:
			r5 = index.match(change["path"]) or index.match(
				change["old_path"])
			if r5 is None and not mentions:
				continue
			old = self.blob_lines(change["old"])
			new = self.blob_lines(change["new"])
			marked = r5_header(old) or r5_header(new)
			if r5 is None and not marked:
				continue
			diff = self.diffs.get((commit["sha"], change["path"]))
			if diff is not None:
				pass
			elif set(change["old"]) == {"0"} or set(change["new"]) == {"0"}:
				diff = text(git(self.repo, "show", "--format=", "-U3",
					"--no-color", "--no-ext-diff", commit["sha"], "--",
					change["path"], check=False))
			else:
				diff = text(git(self.repo, "diff", "-U3", "--no-color",
					"--no-ext-diff", change["old"], change["new"],
					check=False))
			hunks = parse_hunks(diff)
			r5_lines = index.lines(r5) if r5 else []
			r5_set = set(norm(r5_lines))
			if marked or (r5 and r5.kind == "file"):
				scope = "file"
				shown = hunks
			else:
				scope = "copy"
				shown = []
				old_cover = snippet_cover(old)
				new_cover = snippet_cover(new)
				r5_snippet = index.snippet_lines(r5) if r5 else set()
				for hunk in hunks:
					inside = False
					o, n = hunk.old_start - 1, hunk.new_start - 1
					for tag, line in hunk.lines:
						if tag == "-" and 0 <= o < len(old_cover) \
								and old_cover[o]:
							inside = True
						if tag == "+" and 0 <= n < len(new_cover) \
								and new_cover[n]:
							inside = True
						key = norm([line])
						if tag == "-" and key and len(key[0]) >= 20 \
								and key[0] in r5_snippet:
							inside = True
						if tag in " -":
							o += 1
						if tag in " +":
							n += 1
					if inside:
						shown.append(hunk)
				if shown:
					scope = "snippets"
			judged = shown if shown else hunks
			if r5:
				status = file_status(judged, r5_set)
			else:
				status = "unknown"
			diff_lines = []
			for hunk in shown:
				diff_lines.append(f"@@ -{hunk.old_start} +{hunk.new_start} @@")
				diff_lines += [tag + line for tag, line in hunk.lines]
			hit.files.append(FileHit(change["path"], r5.path if r5 else None,
				scope,
				sum(1 for h in hunks for tag, _ in h.lines if tag == "+"),
				sum(1 for h in hunks for tag, _ in h.lines if tag == "-"),
				status, license_of(new or old), diff_lines))
		if not hit.files and not mentions:
			return None
		ours = [f for f in hit.files if f.scope != "copy"]
		judged = ours or hit.files
		hit.status = combine([f.status for f in judged]) if judged \
			else "unknown"
		if not ours and hit.files and not mentions:
			# Only lines of a file R5 keeps a copy of, outside our snippets:
			# their change to Haiku's code, not to R5's.
			hit.verdict = "copy"
		elif any(f.status == "yes" for f in ours):
			hit.verdict = "act"
		elif ours and all(f.status in ("already", "partly already")
				for f in ours):
			hit.verdict = "already"
		else:
			hit.verdict = "noise"
		return hit

	def github_details(self, hit: Hit) -> None:
		repo = self.info["github"]
		if not repo:
			return
		login = gh_json(f"repos/{repo}/commits/{hit.sha}",
			".author.login // empty | tojson")
		if login:
			hit.author = "@" + login[0]
		if hit.open_pr is None:
			hit.pulls = [p for p in gh_json(f"repos/{repo}/commits/"
				f"{hit.sha}/pulls", ".[].html_url | tojson")]

	def scan_branch(self, index: R5Index, max_lines: int) -> tuple[int,
			list[Hit]]:
		commits = self.commits([self.ref], no_walk=False)
		hits = self.scan(commits, index, max_lines)
		return len(commits), hits

	def load_diffs(self, shas: list[str]) -> None:
		"""The patches of these commits, from one git diff-tree."""
		if not shas:
			return
		out = text(git(self.repo, "-c", "core.quotePath=false", "diff-tree", "-r", "-p", "-M", "-U3",
			"--no-color", "--no-ext-diff", "--stdin", check=False,
			data="".join(sha + "\n" for sha in shas).encode()))
		sha, path, chunk = None, None, []

		def flush():
			if sha and path:
				self.diffs[(sha, path)] = "\n".join(chunk)

		for line in out.split("\n"):
			if re.fullmatch(r"[0-9a-f]{40}", line):
				flush()
				sha, path, chunk = line, None, []
			elif line.startswith("diff --git "):
				flush()
				path, chunk = None, [line]
			else:
				chunk.append(line)
				if line.startswith("--- a/") and path is None:
					path = line[6:]
				elif line.startswith("+++ b/"):
					path = line[6:]
		flush()

	def scan(self, commits: list[dict], index: R5Index, max_lines: int
			) -> list[Hit]:
		wanted, shas = [], []
		for commit in commits:
			mentions = bool(MENTION_RE.search(commit["message"]))
			for change in commit["files"]:
				if mentions or index.match(change["path"]) or index.match(
						change["old_path"]):
					wanted += [change["old"], change["new"]]
					if commit["sha"] not in shas:
						shas.append(commit["sha"])
		prefetch(self.repo, "origin", wanted)
		self.load_diffs(shas)
		hits = []
		for commit in commits:
			hit = self.analyse(commit, index, max_lines)
			if hit:
				hits.append(hit)
		return hits

	def open_prs(self, index: R5Index, max_lines: int) -> tuple[
			list[OpenPR], list[Hit]]:
		repo = self.info["github"]
		if not repo:
			return [], []
		pulls = gh_json(f"repos/{repo}/pulls?state=open&per_page=100",
			".[] | {number, title, body, updated_at, html_url, draft, "
			"user: .user.login} | tojson")
		found, hits, seen = [], [], set()
		heads = Source(self.name, self.cache, self.since, self.until, False,
			"-pulls")
		# Oldest first: a commit of a stacked pull request is shown once,
		# under the first pull request that has it.
		for pull in sorted(pulls, key=lambda item: item["number"]):
			if pull["updated_at"][:10] < self.since:
				continue
			files = gh_json(f"repos/{repo}/pulls/{pull['number']}/files"
				"?per_page=100", ".[] | {filename, patch} | tojson")
			# Only a patch that touches R5's own file or a line of our
			# snippets: most pull requests change Haiku lines R5 also has.
			matched = [f["filename"] for f in files if index.touches(
				f["filename"], f.get("patch") or "")]
			mentions = bool(MENTION_RE.search(
				f"{pull['title']}\n{pull['body'] or ''}"))
			if not matched and not mentions:
				continue
			item = OpenPR(pull["number"], pull["title"], pull["html_url"],
				"@" + (pull["user"] or "?"), pull["updated_at"][:10],
				bool(pull["draft"]), mentions, matched)
			commits = gh_json(f"repos/{repo}/pulls/{pull['number']}/commits"
				"?per_page=100", ".[].sha | tojson")
			ref = f"refs/pr/{pull['number']}"
			git(heads.repo, "fetch", "-q", "--no-tags", "--filter=blob:none",
				f"--depth={len(commits) + 5}", "origin",
				f"+refs/pull/{pull['number']}/head:{ref}", check=False)
			item.commits = [c[:10] for c in commits]
			found.append(item)
			fresh = [sha for sha in commits if sha not in seen]
			seen.update(commits)
			details = heads.commits(fresh, no_walk=True) if fresh else []
			for hit in heads.scan(details, index, max_lines):
				if hit.verdict == "copy":
					continue
				hit.open_pr = pull["number"]
				hit.pulls = [pull["html_url"]]
				hits.append(hit)
		heads.blobs.close()
		return found, hits


# --- output ------------------------------------------------------------------

AREA_DIRS = ("file_systems", "drivers", "apps", "preferences", "servers",
	"kits", "add-ons", "bin", "libs", "network", "bus_managers", "busses",
	"translators", "media", "accelerants", "kernel", "system")


def area_of(path: str) -> str:
	parts = path.split("/")[:-1]
	for index in range(len(parts) - 1, -1, -1):
		if parts[index] in AREA_DIRS and index + 1 < len(parts):
			name = parts[index + 1]
			return {"exfat": "exFAT", "ntfs": "NTFS", "fat": "FAT",
				"bfs": "BFS"}.get(name, name)
	return parts[-1] if parts else path


def issue_text(hit: Hit, info: dict) -> tuple[str, str]:
	files = [f for f in hit.files if f.status == "yes"] or hit.files
	area = area_of(files[0].path) if files else info["title"]
	subject = re.sub(r"^[\w./+-]+:\s*", "", hit.subject)
	subject = subject[:1].upper() + subject[1:]
	title = f"{area} - {subject}"
	where = hit.pulls[0] if hit.pulls else hit.link
	licenses = sorted({f.license for f in files if f.license})
	body = [
		f"{info['title']} changed code that came from R5 "
		f"(or that R5 keeps a copy of).",
		"",
		f"- Commit: {hit.link}",
		f"- Pull request: {where}" + (" (open)" if hit.open_pr else ""),
		f"- Author: {hit.author}",
		f"- Their subject: {hit.subject}",
		f"- Licence of their files: {', '.join(licenses) or 'see the header'}"
		f"; project: {info['license']}",
		"",
		"R5 has the same code:",
	]
	for f in files:
		body.append(f"- `{f.r5_path or f.path}`: {f.status} ({f.scope}, "
			f"+{f.added}/-{f.removed} in `{f.path}`)")
	body += [
		"",
		"Taking it back (docs/LICENSING.md, \"Taking fixes back from other "
		"forks\"): a child session ports the change, the lead reviews, builds "
		"and tests it, credit goes in an SPDX snippet, the commit "
		f"(`Ported-from: {info['github'] or 'haiku/haiku'} "
		f"{hit.sha[:10]}`, `Ported-from-license:`) and THIRD_PARTY_NOTICES.md.",
	]
	return title, "\n".join(body)


def markdown(report: dict, max_lines: int) -> str:
	out = [f"# Changes in R5 code by other Haiku projects",
		"",
		f"From {report['since']} to {report['until']}; R5 compared at "
		f"`{report['r5_ref']}` ({report['r5_sha'][:10]}).",
		"",
		"Act: R5 has the lines they changed. Already: R5 has their new "
		"lines. Noise: R5's lines changed since, or no R5 file. Copies: "
		"only lines outside our snippets in a file R5 keeps a copy of.",
		"",
		"| Source | Commits read | Hits | Act | Already in R5 | Noise | "
		"Copies | Open PRs |",
		"|---|---|---|---|---|---|---|---|"]
	for item in report["sources"]:
		hits = item["hits"]
		out.append(f"| {item['title']} | {item['commits_read']} | {len(hits)}"
			f" | {sum(h['verdict'] == 'act' for h in hits)}"
			f" | {sum(h['verdict'] == 'already' for h in hits)}"
			f" | {sum(h['verdict'] == 'noise' for h in hits)}"
			f" | {sum(h['verdict'] == 'copy' for h in hits)}"
			f" | {len(item['open_prs'])} |")
	for item in report["sources"]:
		out += ["", f"## {item['title']}", "",
			f"`{item['repo']}`, branch {item['branch']}. Licence: "
			f"{item['license']}."]

		def show(hit: dict) -> None:
			pulls = " ".join(f"[PR]({p})" for p in hit["pulls"])
			out.append(f"- [`{hit['sha'][:10]}`]({hit['link']}) {hit['date']} "
				f"{hit['author']}: {hit['subject']} {pulls}".rstrip())
			out.append(f"  - R5 has the same code: **{hit['status']}** "
				f"({hit['verdict']})"
				+ ("; the message names R5" if hit["mentions_r5"] else ""))
			for f in hit["files"]:
				out.append(f"  - `{f['path']}` +{f['added']}/-{f['removed']},"
					f" R5: `{f['r5_path'] or '-'}` ({f['scope']}): "
					f"{f['status']}")
				if f["diff"]:
					lines = f["diff"][:max_lines]
					more = len(f["diff"]) - len(lines)
					out.append("    ```diff")
					out.extend("    " + line for line in lines)
					if more > 0:
						out.append(f"    ... {more} more lines")
					out.append("    ```")

		branch = [h for h in item["hits"] if h["open_pr"] is None]
		touching = [h for h in branch if h["files"] and h["verdict"] != "copy"]
		copies = [h for h in branch if h["verdict"] == "copy"]
		mention_only = [h for h in branch if not h["files"]]
		out += ["", "### Commits that touch R5 code", ""]
		for hit in touching:
			show(hit)
		if not touching:
			out.append("None.")
		out += ["", f"### Commits that only touch Haiku lines in R5's copies"
			f" ({len(copies)})", ""]
		for hit in copies:
			names = ", ".join(sorted({f["path"].rsplit("/", 1)[-1]
				for f in hit["files"]}))
			out.append(f"- [`{hit['sha'][:10]}`]({hit['link']}) {hit['date']}"
				f" {hit['subject']} ({names}; R5 same code: {hit['status']})")
		if not copies:
			out.append("None.")
		out += ["", "### Commits that only name R5", ""]
		for hit in mention_only:
			show(hit)
		if not mention_only:
			out.append("None.")
		if item["github"]:
			out += ["", "### Open pull requests", ""]
			quiet = []
			for pull in item["open_prs"]:
				line = (f"[#{pull['number']}]({pull['url']}) {pull['title']} "
					f"({pull['author']}, updated {pull['updated']}"
					f"{', draft' if pull['draft'] else ''})")
				mine = [h for h in item["hits"]
					if h["open_pr"] == pull["number"]]
				if not pull["mentions_r5"] and not any(
						h["verdict"] in ("act", "already") for h in mine):
					quiet.append(f"- {line}: {len(mine)} commits, R5's code "
						"differs there (noise)")
					continue
				out.append(f"- {line}"
					+ ("; names R5" if pull["mentions_r5"] else ""))
				for hit in mine:
					if hit["verdict"] in ("act", "already"):
						out.append("")
						show(hit)
					else:
						out.append(f"  - [`{hit['sha'][:10]}`]({hit['link']})"
							f" {hit['subject']}: {hit['status']} (noise)")
				out.append("")
			if not item["open_prs"]:
				out.append("None.")
			if quiet:
				out += ["", f"Open pull requests that touch R5 code where R5 "
					f"differs ({len(quiet)}):", ""] + quiet
	return "\n".join(out) + "\n"


def scan(args: argparse.Namespace) -> dict:
	common = pathlib.Path(text(git(None, "rev-parse",
		"--path-format=absolute", "--git-common-dir")).strip())
	cache = common / "track-forks"
	cache.mkdir(exist_ok=True)
	if not args.no_fetch and args.r5_ref == "origin/main":
		git(None, "fetch", "-q", "--no-tags", "origin", "main")
	r5_sha = text(git(None, "rev-parse", args.r5_ref)).strip()
	index = R5Index(r5_sha)

	report = {"since": args.since, "until": args.until,
		"r5_ref": args.r5_ref, "r5_sha": r5_sha, "sources": []}
	for name in args.source or list(SOURCES):
		source = Source(name, cache, args.since, args.until,
			not args.no_fetch)
		read, hits = source.scan_branch(index, args.max_lines)
		log(f"{name}: {read} commits read, {len(hits)} hits")
		pulls, pr_hits = source.open_prs(index, args.max_lines)
		seen = {h.sha for h in pr_hits}
		hits = [h for h in hits if h.sha not in seen] + pr_hits
		for hit in hits:
			# Noise gets no API calls: a week of Haiku copies can be many.
			if hit.verdict in ("act", "already") or hit.mentions_r5 or (
					hit.open_pr is not None and hit.verdict != "copy"):
				source.github_details(hit)
		report["sources"].append({"name": name,
			"title": source.info["title"],
			"repo": source.info["github"] or source.info["url"],
			"github": source.info["github"],
			"branch": source.info["branch"],
			"license": source.info["license"],
			"commits_read": read,
			"open_prs": [asdict(p) for p in pulls],
			"hits": [asdict(h) for h in hits]})
		source.blobs.close()
	index.blobs.close()
	return report


def main() -> int:
	if hasattr(sys.stdout, "reconfigure"):
		sys.stdout.reconfigure(encoding="utf-8")
	today = dt.datetime.now(dt.timezone.utc).date()
	parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
	parser.add_argument("--since", default=(today - dt.timedelta(days=7))
		.isoformat())
	parser.add_argument("--until", default=today.isoformat())
	parser.add_argument("--source", action="append", choices=list(SOURCES))
	parser.add_argument("--r5-ref", default="origin/main")
	parser.add_argument("--no-fetch", action="store_true")
	parser.add_argument("--max-lines", type=int, default=30)
	parser.add_argument("--from-json", metavar="FILE",
		help="render a report saved with --json instead of scanning")
	mode = parser.add_mutually_exclusive_group()
	mode.add_argument("--json", action="store_true")
	mode.add_argument("--issue", action="store_true")
	args = parser.parse_args()
	dt.date.fromisoformat(args.since)
	dt.date.fromisoformat(args.until)

	if args.from_json:
		report = json.loads(pathlib.Path(args.from_json).read_text(
			encoding="utf-8"))
	else:
		report = scan(args)

	if args.json:
		json.dump(report, sys.stdout, indent=1, ensure_ascii=False)
		sys.stdout.write("\n")
	elif args.issue:
		count, subjects = 0, set()
		for item in report["sources"]:
			info = SOURCES[item["name"]]
			for hit_dict in item["hits"]:
				# The same change rebased into two pull requests: one issue.
				key = (item["name"], hit_dict["subject"])
				if hit_dict["verdict"] != "act" or key in subjects:
					continue
				subjects.add(key)
				hit = Hit(**{k: v for k, v in hit_dict.items()
					if k != "files"})
				hit.files = [FileHit(**f) for f in hit_dict["files"]]
				title, body = issue_text(hit, info)
				count += 1
				print(f"## Issue {count}: {title}\n\nLabel: from-fork\n\n"
					f"{body}\n\n---\n")
		if not count:
			print("No hit to act on.")
	else:
		sys.stdout.write(markdown(report, args.max_lines))
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
