#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Static analysis of the C and C++ lines a pull request adds or changes.

  static-check.py BASE HEAD [--apps] [--compile-db FOLDER]

Looks at the C/C++ files under distro/, windows/ and scripts/ that changed
between the merge base of BASE and HEAD, and reports only findings on lines
HEAD added or changed, so old Haiku code does not drown the result
(scripts/quality/README.md). haiku/ is not looked at: R5 does not change it.

  cppcheck    every changed file, without the Haiku headers. Bug checks only
              (error, warning and portability severities); no style.
  clang-tidy  the changed files that scripts/quality/host-tests.py compiled,
              with its compile_commands.json: the clang static analyzer and a
              few bugprone checks.

A finding that is not a bug can be silenced on its line with a comment that
says why, "// cppcheck-suppress <id>" or "// NOLINT(<check>)".

A tool that crashes, times out or cannot compile a file is a failure, not a
pass: the file was not analysed. A file cppcheck could only partly read
(syntaxError without the headers) is listed as such.

Exit status 0 when there is nothing to report, 1 when there is, 2 when a tool
is missing. The working tree must be HEAD.

With --apps the current folder is a checkout of r5-apps, and all its C and C++
files are looked at.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
PATHS = ("distro", "windows", "scripts")
EXTENSIONS = (".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx")

# What cppcheck has to know of macros in headers that it does not read.
CPPCHECK_NAMES = pathlib.Path(__file__).resolve().with_name("cppcheck-names.h")
# cppcheck messages about cppcheck itself, or about code it could not read
# without the headers: not findings.
CPPCHECK_IGNORED = {
    "syntaxError", "unknownMacro", "internalAstError", "internalError",
    "cppcheckError", "preprocessorErrorDirective", "toomanyconfigs",
    "missingInclude", "missingIncludeSystem", "normalCheckLevelMaxBranches",
    "checkersReport", "unmatchedSuppression", "noValidConfiguration",
    "templateRecursion", "unknownEvaluationOrder", "ctuOneDefinitionRuleViolation",
}

CLANG_TIDY_CHECKS = ",".join([
    "-*",
    "clang-analyzer-core.*",
    "clang-analyzer-cplusplus.*",
    "clang-analyzer-unix.*",
    "clang-analyzer-security.insecureAPI.UncheckedReturn",
    "bugprone-dangling-handle",
    "bugprone-infinite-loop",
    "bugprone-misplaced-operator-in-strlen-in-alloc",
    "bugprone-not-null-terminated-result",
    "bugprone-shared-ptr-array-mismatch",
    "bugprone-sizeof-expression",
    "bugprone-string-literal-with-embedded-nul",
    "bugprone-suspicious-memset-usage",
    "bugprone-undefined-memory-manipulation",
    "bugprone-unique-ptr-array-mismatch",
    "bugprone-use-after-move",
])


def escape_data(text: str) -> str:
    """A GitHub workflow command's message."""
    return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def escape_property(text: str) -> str:
    """A GitHub workflow command's property value, such as file=."""
    return escape_data(text).replace(":", "%3A").replace(",", "%2C")


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, check=True,
        capture_output=True, text=True).stdout


def hunk_lines(diff: str) -> set[int]:
    """The new-side line numbers of a -U0 diff of one file."""
    lines: set[int] = set()
    for match in re.finditer(r"^@@ -\S+ \+(\d+)(?:,(\d+))? @@", diff,
            re.MULTILINE):
        start, count = int(match.group(1)), int(match.group(2) or "1")
        lines.update(range(start, start + count))
    return lines


def haiku_original(merge_base: str, path: str) -> str | None:
    """haiku/<x> at the merge base, when the new file distro/<part>/<x> is a
    copy of it."""
    parts = path.split("/")
    if len(parts) < 3 or parts[0] != "distro":
        return None
    original = "haiku/" + "/".join(parts[2:])
    found = subprocess.run(["git", "cat-file", "-e",
        f"{merge_base}:{original}"], cwd=ROOT, capture_output=True)
    return original if found.returncode == 0 else None


def changed_lines(base: str, head: str) -> dict[str, set[int]]:
    """Changed C/C++ file -> the line numbers HEAD added or changed.

    A new file under distro/ that is a copy of a haiku/ file (as
    scripts/apply-kernel-bugs.py and the other installers lay it over the
    Haiku tree) counts only the lines that differ from that file, like the
    policy checks do."""
    merge_base = git("merge-base", base, head).strip()
    added = set(git("diff", "--name-only", "--diff-filter=A", merge_base,
        head, "--", *PATHS).splitlines())
    copies: dict[str, set[int]] = {}
    for path in sorted(added):
        if not path.endswith(EXTENSIONS):
            continue
        original = haiku_original(merge_base, path)
        if original is not None:
            copies[path] = hunk_lines(git("diff", "-U0", "--no-color",
                "--no-ext-diff", "--ignore-cr-at-eol",
                f"{merge_base}:{original}", f"{head}:{path}"))
            print(f"{path} is a copy of {original}: "
                f"{len(copies[path])} lines differ and count")
    diff = git("diff", "-U0", "--no-color", "--no-ext-diff",
        "--diff-filter=AMR", merge_base, head, "--", *PATHS)
    result: dict[str, set[int]] = {}
    current = None
    for line in diff.splitlines():
        if line.startswith("+++ "):
            name = line[4:]
            current = name[2:] if name.startswith("b/") else None
            if current is not None and not current.endswith(EXTENSIONS):
                current = None
            if current is not None:
                result.setdefault(current, set())
        elif line.startswith("@@") and current is not None:
            match = re.match(r"@@ -\S+ \+(\d+)(?:,(\d+))? @@", line)
            start, count = int(match.group(1)), int(match.group(2) or "1")
            result[current].update(range(start, start + count))
    result.update(copies)
    return {f: lines for f, lines in result.items() if lines}


class Finding:
    def __init__(self, tool, path, line, check, message):
        self.tool, self.path, self.line = tool, path, line
        self.check, self.message = check, message

    def __str__(self):
        return f"{self.path}:{self.line}: [{self.tool} {self.check}] " \
            f"{self.message}"


# #pragma mark - cppcheck


class ToolResult:
    """What one tool run on one file gave."""
    def __init__(self, findings=None, partly="", failed=""):
        self.findings: list[Finding] = findings or []
        # The file was only partly read (cppcheck without the headers).
        self.partly = partly
        # The tool crashed, timed out or could not compile: not analysed.
        self.failed = failed


def run_cppcheck(path: str) -> ToolResult:
    language = "c" if path.endswith(".c") else "c++"
    command = ["cppcheck", "--quiet", "--enable=warning,portability",
        "--inline-suppr", "--max-configs=1", f"--language={language}",
        "--std=c11" if language == "c" else "--std=c++17",
        "-D__GNUC__", "-D__x86_64__", "-D__HAIKU__",
        *([f"--include={CPPCHECK_NAMES}"] if language == "c" else []),
        "--template={file}\x1f{line}\x1f{severity}\x1f{id}\x1f{message}",
        path]
    try:
        process = subprocess.run(command, cwd=ROOT, capture_output=True,
            text=True, timeout=300)
    except subprocess.TimeoutExpired:
        return ToolResult(failed=f"cppcheck: {path}: timed out after 300 s")
    if process.returncode != 0:
        # Without --error-exitcode cppcheck exits 0 after any finding; any
        # other status, or a signal, means it did not finish.
        tail = (process.stderr.strip().splitlines() or [""])[-1][:200]
        return ToolResult(failed=f"cppcheck: {path}: exit status "
            f"{process.returncode} {tail}".rstrip())
    findings = []
    notes = []
    for line in process.stderr.splitlines():
        parts = line.split("\x1f")
        if len(parts) != 5:
            continue
        file, number, severity, check, message = parts
        if check in CPPCHECK_IGNORED:
            if check in ("syntaxError", "unknownMacro", "internalAstError",
                    "internalError", "cppcheckError"):
                notes.append(f"{file}:{number} ({check})")
            continue
        if severity not in ("error", "warning", "portability"):
            continue
        findings.append(Finding("cppcheck", file, int(number or 0), check,
            message))
    return ToolResult(findings, partly=", ".join(notes))


# #pragma mark - clang-tidy


class Unit:
    """A file host-tests.py compiled: its path on disk, the folder it was
    compiled in, and its include folders."""
    def __init__(self, entry: dict):
        self.file = pathlib.Path(entry["file"])
        self.directory = pathlib.Path(entry["directory"])
        arguments = entry.get("arguments") or entry.get("command", "").split()
        self.includes = [self.directory / a[2:] for a in arguments
            if a.startswith("-I") and len(a) > 2]
        self.forced = [self.directory / arguments[i + 1]
            for i, a in enumerate(arguments[:-1]) if a == "-include"]


def staged_paths(path: str, units: list[Unit]) -> set[pathlib.Path]:
    """Where a repository file sits on disk for the compiler: itself, and its
    copy in the staged BFS tree (distro/kernel/<x> and haiku/<x> at
    <tree>/<x>)."""
    paths = {(ROOT / path).resolve()}
    for prefix in ("distro/kernel/", "haiku/"):
        if not path.startswith(prefix):
            continue
        relative = path[len(prefix):]
        for unit in units:
            staged = str(unit.file).replace(os.sep, "/")
            marker = "/bfs/tree/"
            if marker in staged:
                tree = pathlib.Path(staged.split(marker, 1)[0] + marker)
                paths.add((tree / relative).resolve())
                break
    return paths


def compile_db(folder: pathlib.Path) -> list[Unit]:
    database = folder / "compile_commands.json"
    if not database.exists():
        return []
    return [Unit(e) for e in json.loads(database.read_text())]


INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^">]+)[">]', re.MULTILINE)


def including_unit(units: list[Unit], targets: set[pathlib.Path]) \
        -> Unit | None:
    """The first built source that includes the header at one of targets,
    directly; the include is resolved the way the compiler does, through the
    source's folder and its -I folders."""
    for unit in sorted(units, key=lambda u: str(u.file)):
        if any(f.resolve() in targets for f in unit.forced):
            return unit
        try:
            text = unit.file.read_text(errors="replace")
        except OSError:
            continue
        for quote, name in INCLUDE_RE.findall(text):
            folders = ([unit.file.parent] if quote == '"' else []) \
                + unit.includes
            for folder in folders:
                candidate = folder / name
                if candidate.is_file():
                    if candidate.resolve() in targets:
                        return unit
                    break
    return None


def to_repository_path(path: str) -> str:
    path = path.replace(os.sep, "/")
    marker = "/bfs/tree/"
    if marker in path:
        relative = path.split(marker, 1)[1]
        for prefix in ("distro/kernel/", "haiku/"):
            if (ROOT / prefix / relative).exists():
                return prefix + relative
    try:
        return str(pathlib.Path(path).resolve().relative_to(ROOT)).replace(
            os.sep, "/")
    except ValueError:
        return path


def run_clang_tidy(tool: str, folder: pathlib.Path, path: str) -> ToolResult:
    command = [tool, "-p", str(folder), f"--checks={CLANG_TIDY_CHECKS}",
        "--quiet", "--header-filter=.*", "--system-headers=false",
        "--extra-arg=-Wno-unknown-warning-option",
        "--extra-arg=-Wno-error", path]
    try:
        process = subprocess.run(command, cwd=ROOT, capture_output=True,
            text=True, timeout=600)
    except subprocess.TimeoutExpired:
        return ToolResult(failed=f"clang-tidy: {path}: timed out after 600 s")
    findings = []
    errors = []
    for match in re.finditer(r"^(\S+?):(\d+):\d+: (warning|error): (.*?) "
            r"\[([\w.,-]+)\]$", process.stdout, re.MULTILINE):
        check = match.group(5)
        if check.startswith("clang-diagnostic"):
            # A compiler diagnostic, not an analyser finding: GCC already
            # built the file with the bug warnings as errors. A compile error
            # means clang could not read the file, so it was not analysed.
            if match.group(3) == "error":
                errors.append(f"{to_repository_path(match.group(1))}:"
                    f"{match.group(2)}: {match.group(4)}")
            continue
        findings.append(Finding("clang-tidy", to_repository_path(
            match.group(1)), int(match.group(2)), check, match.group(4)))
    if errors:
        return ToolResult(findings, failed=f"clang-tidy: {path}: clang could "
            f"not compile it: {errors[0]}"
            + (f" (and {len(errors) - 1} more)" if len(errors) > 1 else ""))
    if process.returncode != 0:
        tail = (process.stderr.strip().splitlines() or [""])[-1][:200]
        return ToolResult(findings, failed=f"clang-tidy: {path}: exit status "
            f"{process.returncode} {tail}".rstrip())
    return ToolResult(findings)


def main() -> int:
    global ROOT, PATHS
    parser = argparse.ArgumentParser(description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("base")
    parser.add_argument("head")
    parser.add_argument("--apps", action="store_true",
        help="the current folder is a checkout of r5-apps")
    parser.add_argument("--compile-db", default=None,
        help="folder with host-tests.py's compile_commands.json")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    args = parser.parse_args()
    if args.apps:
        ROOT = pathlib.Path.cwd().resolve()
        PATHS = (".",)

    if shutil.which("cppcheck") is None:
        print("error: cppcheck is not installed (apt install cppcheck)")
        return 2
    tidy = os.environ.get("CLANG_TIDY", "clang-tidy")
    if shutil.which(tidy) is None:
        print(f"note: {tidy} is not installed; only cppcheck runs")
        tidy = None

    changes = changed_lines(args.base, args.head)
    if not changes:
        print("No C or C++ file changed.")
        return 0
    print(f"Changed C/C++ files: {len(changes)}")
    for path in sorted(changes):
        print(f"   {path} ({len(changes[path])} lines)")

    folder = pathlib.Path(args.compile_db
        or ROOT / "generated" / "quality").resolve()
    built = compile_db(folder) if tidy else []
    by_file = {u.file.resolve(): u for u in built}
    # A changed header is analysed through the first built file that
    # includes it directly; its findings are kept by their own path and line.
    units: dict[str, list[str]] = {}
    not_analysed = []
    for path in sorted(changes):
        targets = staged_paths(path, built)
        unit = next((by_file[p] for p in targets if p in by_file), None)
        if unit is None and tidy and path.endswith(EXTENSIONS[4:]):
            unit = including_unit(built, targets)
        if unit is not None:
            units.setdefault(str(unit.file), []).append(path)
        elif tidy:
            not_analysed.append(path)
    jobs = []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for path in sorted(changes):
            if (ROOT / path).exists():
                jobs.append(pool.submit(run_cppcheck, path))
        for unit in sorted(units):
            jobs.append(pool.submit(run_clang_tidy, tidy, folder, unit))
        results = [job.result() for job in jobs]

    tidy_files = sorted(p for paths in units.values() for p in paths)
    print(f"clang-tidy: {len(tidy_files)} of the changed files are built by "
        "host-tests.py" + (": " + ", ".join(tidy_files) if tidy_files else ""))
    if not_analysed:
        print("clang-tidy: not analysed (not built by host-tests.py, or a "
            "header no built file includes directly): "
            + ", ".join(not_analysed))

    seen = set()
    reported = []
    failed = []
    for result in results:
        if result.failed:
            failed.append(result.failed)
        if result.partly:
            print(f"note: cppcheck could only partly read these without the "
                f"headers; the rest of each file was not checked: "
                f"{result.partly}")
        for finding in result.findings:
            path = finding.path.replace(os.sep, "/")
            if path.startswith("./"):
                path = path[2:]
            finding.path = path
            key = (path, finding.line, finding.check)
            if key in seen:
                continue
            seen.add(key)
            if finding.line in changes.get(path, ()):
                reported.append(finding)

    for failure in failed:
        print(f"FAILED: {failure}")
        if os.environ.get("GITHUB_ACTIONS") == "true":
            print(f"::error title=static analysis::{escape_data(failure)}")
    if not reported:
        if failed:
            print(f"\n{len(failed)} file(s) were not analysed. Fix what "
                "stops the tool (the line above says what), or make the file "
                "readable for it.")
            return 1
        print("\nNo findings on the changed lines.")
        return 0
    reported.sort(key=lambda f: (f.path, f.line))
    print(f"\n{len(reported)} finding(s) on changed lines:")
    for finding in reported:
        print(f"   {finding}")
        if os.environ.get("GITHUB_ACTIONS") == "true":
            message = f"{finding.message} [{finding.tool} {finding.check}]"
            print(f"::error file={escape_property(finding.path)},"
                f"line={finding.line},title=static analysis::"
                f"{escape_data(message)}")
    print("\nFix each finding. If one is not a bug, silence it on that line "
        "with a comment that says why: \"// cppcheck-suppress <id>\" or "
        "\"// NOLINT(<check>)\" (scripts/quality/README.md).")
    return 1


if __name__ == "__main__":
    sys.exit(main())
