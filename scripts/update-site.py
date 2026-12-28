#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Build the R5 update site for GitHub Pages from the last releases.

    python3 scripts/update-site.py OUT

Run by .github/workflows/update-channel.yml (Linux, gh signed in through
GH_TOKEN, openssl and tar). Nothing of this goes into git.

Every published release r5-<version>-build<N> made by
scripts/publish-release.py carries channel.json, channel.sig and
r5-update-packages.tar. The newest KEEP of them become:

    OUT/updates/channel.json, channel.sig   the newest build
    OUT/updates/builds/<N>/channel.json, channel.sig
    OUT/updates/builds/<N>/packages/<file>.hpkg   what channel.json lists

Nothing may ever be put at OUT/channel.json. R5 2026.1 Alpha 1 looks for its
updates there, and its update service leaves out packages that are new, such
as the LLVM that Mesa 26 needs. There is no update from Alpha 1 (owner,
28 Dec 2026): it finds nothing and the person installs the newest R5.

Before anything is put on the site, each channel.json must verify with the
R5 release key in the tree (distro/release/r5-release-key.pem), name the
release's own build and its packages_path, and every package must have the
size and SHA-256 the signed list gives. A release that fails a check stops
the run: the site that is online stays as it is.
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPO = os.environ.get("GITHUB_REPOSITORY", "r5-operating-system/r5os")
PUBLIC_KEY = ROOT / "distro" / "release" / "r5-release-key.pem"
KEEP = 3
# The folder of the channel, as in distro/update/product-channel.json.
CHANNEL = "updates"
TAG = re.compile(r"^r5-[0-9a-z.\-]+-build([0-9]+)$")
ASSETS = ("channel.json", "channel.sig", "r5-update-packages.tar")
# GitHub Pages publishes at most 1 GB; stay clear of it.
SITE_LIMIT = 900 * 1000 * 1000


def die(message: str) -> None:
    raise SystemExit(f"update-site: {message}")


def run(*args: str, cwd: Path | None = None) -> str:
    result = subprocess.run(args, cwd=cwd, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, text=True)
    if result.returncode != 0:
        die(f"{' '.join(args[:3])} failed: {result.stderr.strip()}")
    return result.stdout


def releases() -> list[tuple[int, str]]:
    """(build, tag) of the published R5 releases with an update, newest first.

    One release per build: two published releases with the same build
    number (another version label, or a release made again) would both
    write builds/<N>. The one published last is kept, with a note."""
    raw = run("gh", "api", "--paginate", f"repos/{REPO}/releases?per_page=100",
        "--jq", ".[] | select(.draft == false) | "
        "{tag: .tag_name, published: .published_at, "
        "assets: [.assets[].name]}")
    by_build: dict[int, tuple[str, str]] = {}
    for line in raw.splitlines():
        entry = json.loads(line)
        match = TAG.match(entry["tag"])
        if not match or not all(name in entry["assets"] for name in ASSETS):
            continue
        build = int(match.group(1))
        # ISO 8601 in UTC, so the text sorts like the time.
        candidate = (entry.get("published") or "", entry["tag"])
        kept = by_build.get(build)
        if kept is not None:
            newer, older = max(kept, candidate), min(kept, candidate)
            print(f"note: build {build} is in two releases; {newer[1]} "
                f"(published last) is used, not {older[1]}")
            candidate = newer
        by_build[build] = candidate
    return [(build, by_build[build][1]) for build in sorted(by_build,
        reverse=True)]


def verify_signature(listing: Path, signature: Path) -> None:
    result = subprocess.run(["openssl", "pkeyutl", "-verify", "-pubin",
        "-inkey", str(PUBLIC_KEY), "-rawin", "-in", str(listing),
        "-sigfile", str(signature)], stdout=subprocess.PIPE,
        stderr=subprocess.PIPE)
    if result.returncode != 0 \
            or b"Signature Verified Successfully" not in result.stdout:
        die(f"{listing} does not verify with the R5 release key")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def add_build(build: int, tag: str, out: Path, work: Path) -> None:
    download = work / str(build)
    download.mkdir()
    run("gh", "release", "download", tag, "--repo", REPO,
        *[arg for name in ASSETS for arg in ("--pattern", name)],
        "--dir", str(download))
    verify_signature(download / "channel.json", download / "channel.sig")
    listing = json.loads((download / "channel.json").read_text("utf-8"))
    if listing.get("build") != build:
        die(f"{tag}: channel.json names build {listing.get('build')}")
    packages_path = f"builds/{build}/packages"
    if listing.get("packages_path") != packages_path:
        die(f"{tag}: packages_path is not {packages_path}")

    target = out / packages_path
    target.mkdir(parents=True)
    wanted = {entry["file"]: entry for entry in listing["packages"]}
    with tarfile.open(download / "r5-update-packages.tar") as tar:
        for member in tar.getmembers():
            name = member.name
            if not member.isfile() or "/" in name or name not in wanted:
                die(f"{tag}: the package tar holds {name!r}, which "
                    "channel.json does not list")
            source = tar.extractfile(member)
            with (target / name).open("wb") as file:
                shutil.copyfileobj(source, file)
    for name, entry in wanted.items():
        path = target / name
        if not path.is_file():
            die(f"{tag}: {name} is listed but not in the package tar")
        if path.stat().st_size != entry["size"] or sha256(path) != entry["sha256"]:
            die(f"{tag}: {name} does not match channel.json")
    for name in ("channel.json", "channel.sig"):
        shutil.copy2(download / name, out / "builds" / str(build) / name)
    print(f"build {build} ({tag}): {len(wanted)} packages")


def main() -> int:
    if len(sys.argv) != 2:
        die("usage: update-site.py OUT")
    out = Path(sys.argv[1])
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    (out / ".nojekyll").write_text("")
    (out / "index.html").write_text(
        "<!doctype html><meta charset=utf-8><title>R5 updates</title>"
        "<p>This is where R5 Operating System looks for its updates. "
        "Downloads are on <a href=\"https://www.r5os.org/"
        "download/\">the R5 website</a>.</p>\n", encoding="utf-8")

    channel = out / CHANNEL
    channel.mkdir()
    chosen = releases()[:KEEP]
    with tempfile.TemporaryDirectory() as work:
        for build, tag in chosen:
            add_build(build, tag, channel, Path(work))
    if chosen:
        newest = channel / "builds" / str(chosen[0][0])
        for name in ("channel.json", "channel.sig"):
            shutil.copy2(newest / name, channel / name)
        print(f"channel: build {chosen[0][0]}")
    else:
        print("no release with an update yet: the site has no channel.json")

    size = sum(path.stat().st_size for path in out.rglob("*") if path.is_file())
    if size > SITE_LIMIT:
        die(f"the site is {size} bytes, over {SITE_LIMIT}")
    print(f"site: {size} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
