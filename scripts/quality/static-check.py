#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Static analysis of the C and C++ lines a pull request adds or changes.

  static-check.py BASE HEAD [--compile-db FOLDER]

Looks at the C/C++ files under distro/ and windows/ that changed between the
merge base of BASE and HEAD, and reports only findings on lines HEAD added or
changed, so old Haiku code does not drown the result
(scripts/quality/README.md).

  cppcheck    every changed file, without the Haiku headers. Bug checks only
              (error, warning and portability severities); no style.
  clang-tidy  the changed files that scripts/quality/host-tests.py compiled,
              with its compile_commands.json: the clang static analyzer and a
              few bugprone checks.

A finding that is not a bug can be silenced on its line with a comment that
says why, "// cppcheck-suppress <id>" or "// NOLINT(<check>)".

Exit status 0 when there is nothing to report, 1 when there is, 2 when a tool
is missing. The working tree must be HEAD.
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
PATHS = ("distro", "windows")
EXTENSIONS = (".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx")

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


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, check=True,
        capture_output=True, text=True).stdout


def changed_lines(base: str, head: str) -> dict[str, set[int]]:
    """Changed C/C++ file -> the line numbers HEAD added or changed."""
    merge_base = git("merge-base", base, head).strip()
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
    return {f: lines for f, lines in result.items() if lines}


class Finding:
    def __init__(self, tool, path, line, check, message):
        self.tool, self.path, self.line = tool, path, line
        self.check, self.message = check, message

    def __str__(self):
        return f"{self.path}:{self.line}: [{self.tool} {self.check}] " \
            f"{self.message}"


# #pragma mark - cppcheck


def run_cppcheck(path: str) -> tuple[list[Finding], str]:
    language = "c" if path.endswith(".c") else "c++"
    command = ["cppcheck", "--quiet", "--enable=warning,portability",
        "--inline-suppr", "--max-configs=1", f"--language={language}",
        "--std=c11" if language == "c" else "--std=c++17",
        "-D__GNUC__", "-D__x86_64__", "-D__HAIKU__",
        "--template={file}\x1f{line}\x1f{severity}\x1f{id}\x1f{message}",
        path]
    try:
        process = subprocess.run(command, cwd=ROOT, capture_output=True,
            text=True, timeout=300)
    except subprocess.TimeoutExpired:
        return [], f"cppcheck: {path}: timed out after 300 s, not checked"
    findings = []
    notes = []
    for line in process.stderr.splitlines():
        parts = line.split("\x1f")
        if len(parts) != 5:
            continue
        file, number, severity, check, message = parts
        if check in CPPCHECK_IGNORED:
            if check in ("syntaxError", "unknownMacro", "internalAstError"):
                notes.append(f"cppcheck could not read {file}:{number} "
                    f"without the headers ({check}); the rest of that file "
                    "was not checked")
            continue
        if severity not in ("error", "warning", "portability"):
            continue
        findings.append(Finding("cppcheck", file, int(number or 0), check,
            message))
    return findings, "\n".join(notes)


# #pragma mark - clang-tidy


def compile_db_files(folder: pathlib.Path) -> dict[str, str]:
    """Repository path -> the path the compile database knows it by.

    host-tests.py builds BFS from a copy of the tree, where a file of
    distro/kernel/<x> sits at <copy>/<x>, as do haiku/<x> files."""
    database = folder / "compile_commands.json"
    if not database.exists():
        return {}
    mapping = {}
    for entry in json.loads(database.read_text()):
        file = pathlib.Path(entry["file"])
        try:
            mapping[str(file.relative_to(ROOT))] = str(file)
        except ValueError:
            pass
        staged = str(file).replace(os.sep, "/")
        marker = "/bfs/tree/"
        if marker in staged:
            relative = staged.split(marker, 1)[1]
            for prefix in ("distro/kernel/", "haiku/"):
                if (ROOT / prefix / relative).exists():
                    mapping[prefix + relative] = str(file)
                    break
    return mapping


def including_unit(known: dict[str, str], header: str) -> str | None:
    """The first built source that includes header, or None."""
    name = pathlib.PurePosixPath(header).name
    pattern = re.compile(r'^\s*#\s*include\s*["<]([^">]*/)?' + re.escape(name)
        + r'[">]', re.MULTILINE)
    for path, unit in sorted(known.items()):
        if not path.endswith((".c", ".cc", ".cpp", ".cxx")):
            continue
        try:
            text = pathlib.Path(unit).read_text(errors="replace")
        except OSError:
            continue
        if pattern.search(text):
            return unit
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


def run_clang_tidy(tool: str, folder: pathlib.Path, path: str) \
        -> tuple[list[Finding], str]:
    command = [tool, "-p", str(folder), f"--checks={CLANG_TIDY_CHECKS}",
        "--quiet", "--header-filter=.*", "--system-headers=false",
        "--extra-arg=-Wno-unknown-warning-option",
        "--extra-arg=-Wno-error", path]
    try:
        process = subprocess.run(command, cwd=ROOT, capture_output=True,
            text=True, timeout=600)
    except subprocess.TimeoutExpired:
        return [], f"clang-tidy: {path}: timed out after 600 s, not checked"
    findings = []
    for match in re.finditer(r"^(\S+?):(\d+):\d+: (?:warning|error): (.*?) "
            r"\[([\w.,-]+)\]$", process.stdout, re.MULTILINE):
        check = match.group(4)
        if check.startswith("clang-diagnostic"):
            continue
        findings.append(Finding("clang-tidy", to_repository_path(
            match.group(1)), int(match.group(2)), check, match.group(3)))
    return findings, ""


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("base")
    parser.add_argument("head")
    parser.add_argument("--compile-db", default=str(ROOT / "generated" / "quality"),
        help="folder with host-tests.py's compile_commands.json")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    args = parser.parse_args()

    if shutil.which("cppcheck") is None:
        print("error: cppcheck is not installed (apt install cppcheck)")
        return 2
    tidy = os.environ.get("CLANG_TIDY", "clang-tidy")
    if shutil.which(tidy) is None:
        print(f"note: {tidy} is not installed; only cppcheck runs")
        tidy = None

    changes = changed_lines(args.base, args.head)
    if not changes:
        print("No C or C++ file under distro/ or windows/ changed.")
        return 0
    print(f"Changed C/C++ files: {len(changes)}")
    for path in sorted(changes):
        print(f"   {path} ({len(changes[path])} lines)")

    folder = pathlib.Path(args.compile_db).resolve()
    known = compile_db_files(folder) if tidy else {}
    # A changed header is analysed through the first built file that
    # includes it; its findings are kept by their own path and line.
    units: dict[str, list[str]] = {}
    for path in sorted(changes):
        if path in known:
            units.setdefault(known[path], []).append(path)
        elif tidy and path.endswith(EXTENSIONS[4:]):
            unit = including_unit(known, path)
            if unit is not None:
                units.setdefault(unit, []).append(path)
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

    seen = set()
    reported = []
    for findings, note in results:
        if note:
            print(f"note: {note}")
        for finding in findings:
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

    if not reported:
        print("\nNo findings on the changed lines.")
        return 0
    reported.sort(key=lambda f: (f.path, f.line))
    print(f"\n{len(reported)} finding(s) on changed lines:")
    for finding in reported:
        print(f"   {finding}")
        if os.environ.get("GITHUB_ACTIONS") == "true":
            message = f"{finding.message} [{finding.tool} {finding.check}]"
            message = message.replace("%", "%25").replace("\n", "%0A")
            print(f"::error file={finding.path},line={finding.line},"
                f"title=static analysis::{message}")
    print("\nFix each finding. If one is not a bug, silence it on that line "
        "with a comment that says why: \"// cppcheck-suppress <id>\" or "
        "\"// NOLINT(<check>)\" (scripts/quality/README.md).")
    return 1


if __name__ == "__main__":
    sys.exit(main())
