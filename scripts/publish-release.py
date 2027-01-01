#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Make an R5 download on GitHub Releases (docs/design/INSTALL-UPDATE.md).

Windows Python, standard library only; xz, sha256sum and OpenSSL run in WSL
(Python has no Ed25519), as in x1-channel.py.

    py scripts\\publish-release.py keygen
    py scripts\\publish-release.py prepare --commit SHA --stick-log LOG
    py scripts\\publish-release.py prepare --commit SHA --iso ISO --sha256 HASH
    py scripts\\publish-release.py draft TAG

keygen makes the R5 release key (Ed25519) in %USERPROFILE%\\.r5-release\\,
never in git, and writes its public half to distro/release/r5-release-key.pem
for a commit. Keep a copy of the private key somewhere safe: without it no
later release or update can be signed with the same key.

prepare takes the image that was written to a stick that passed: LOG is
that stick's .write.log (scripts/write-stick.py), which names the image and
its SHA-256. Without a stick, --iso names the image and --sha256 the hash
it had when it was checked (in QEMU, say), with the same check after the
copy (owner, 10 Dec 2026). prepare copies the image once into the output folder and
makes everything from that copy, which must still have that hash, so a
build that replaces the image meanwhile cannot change the release. Version
and build come from distro/VERSION and distro/BUILD at COMMIT, the commit
the build was cut from. prepare writes generated/release/<tag>/: the
.iso.xz, SHA256SUMS (the .xz and the decompressed image), SHA256SUMS.sig
and the release notes made from distro/release/ and What's new; and the
update for the product channel (docs/LIBR5.md, "Update service"): the
packages taken out of that same copy in r5-update-packages.tar, and
channel.json with channel.sig. Nothing
leaves this computer. The image is read with the bfs_shell and package
tools of the shared WSL tree; nothing in the tree is changed.

draft makes a draft release of the prepared folder with gh. A draft is not
public: the owner reads it and presses Publish on GitHub (AGENTS.md). This
script never publishes.
"""
from __future__ import annotations

import argparse
import base64
import datetime
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import package_links


ROOT = Path(__file__).resolve().parents[1]
REPO = "r5-operating-system/r5os"
CONFIG = Path(os.environ.get("USERPROFILE", str(Path.home()))) / ".r5-release"
RELEASE_KEY = CONFIG / "release-key.pem"
PUBLIC_KEY = ROOT / "distro" / "release" / "r5-release-key.pem"
NOTES_DIR = ROOT / "distro" / "release"
OUT = ROOT / "generated" / "release"
ISO_NAME = "r5-os-anyboot-x86_64.iso"
XZ_NAME = ISO_NAME + ".xz"
# GitHub refuses a release file of 2 GiB or more.
GITHUB_LIMIT = 2 * 1024 * 1024 * 1024
ED25519_DER_PREFIX = bytes.fromhex("302a300506032b6570032100")
DRAFT_MARK = "<!-- draft"
HEADING = re.compile(r"^R5 (\S+) Build (\d+) - (.+)$")
TAG = re.compile(r"^r5-[0-9a-z.\-]+-build([0-9]+)$")
HEX64 = re.compile(r"^[0-9a-f]{64}$")
# A Haiku package name (no "-", "/", "<", ">", "=", "!" or white space,
# BPackageInfo) that can start a package file name, as the update service
# checks it: "libavif1.0" is one.
PACKAGE_NAME = re.compile(r"^[A-Za-z0-9_~+][A-Za-z0-9_.~+]{0,199}$")
PACKAGE_FILE = re.compile(r"^[A-Za-z0-9_.~+\-]{1,250}\.hpkg$")
PACKAGE_TAR = "r5-update-packages.tar"
# kMaxListSize in distro/update/server/Channel.h.
MAX_LIST = 1024 * 1024


def wsl_home() -> str:
    """The home folder in WSL: this script runs on Windows."""
    return subprocess.run(["wsl", "-e", "sh", "-c", 'printf %s "$HOME"'],
        capture_output=True, text=True, check=True).stdout


# The host tools of the shared WSL tree, as scripts/check-pre-stick.py uses
# them, and where BFS starts in the anyboot image.
WSL_TOOLS = (f"{wsl_home()}/r5os/haiku/generated.x86_64/objects/linux/x86_64"
    "/release/tools")
BFS_SHELL = WSL_TOOLS + "/bfs_shell/bfs_shell"
PACKAGE_TOOL = WSL_TOOLS + "/package/package"
BFS_OFFSET = "6291456"


def die(message: str) -> None:
    raise SystemExit(f"publish-release: {message}")


def say(message: str) -> None:
    stamp = datetime.datetime.now().strftime("%H:%M:%S")
    print(f"{stamp}  {message}", flush=True)


# WSL, git and gh


def quote(text: str) -> str:
    return "'" + text.replace("'", "'\\''") + "'"


def wsl(script: str) -> bytes:
    # Not a login shell: its profile could print into the output.
    result = subprocess.run(["wsl", "-e", "bash", "-c", script],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode != 0:
        die(result.stderr.decode(errors="replace").strip()
            or f"WSL command failed: {script}")
    return result.stdout


def to_wsl(path: Path) -> str:
    return wsl(f"wslpath -u {quote(str(path))}").decode().strip()


def openssl(*args: str) -> bytes:
    return wsl("openssl " + " ".join(quote(arg) for arg in args))


def git_show(commit: str, relative: str) -> str:
    try:
        return subprocess.check_output(["git", "-C", str(ROOT), "show",
            f"{commit}:{relative}"], text=True, encoding="utf-8")
    except (OSError, subprocess.CalledProcessError) as error:
        die(f"cannot read {relative} at {commit}: {error}")


def first_value(text: str) -> str:
    for line in text.splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            return line
    die("an empty VERSION or BUILD file")


def gh(*args: str) -> str:
    try:
        return subprocess.check_output(["gh", *args], text=True,
            encoding="utf-8")
    except (OSError, subprocess.CalledProcessError) as error:
        die(f"gh {' '.join(args[:2])} failed: {error}")


# Names


def label(version: str) -> str:
    """2026.1-alpha1 -> 2026.1 Alpha 1; 2026.1-beta2 -> 2026.1 Beta 2;
    2026.1 and 2026.1-dev stay as they are."""
    match = re.fullmatch(r"(\d+\.\d+)-(alpha|beta|rc)(\d+)", version)
    if not match:
        return version
    word = {"alpha": "Alpha", "beta": "Beta", "rc": "RC"}[match.group(2)]
    return f"{match.group(1)} {word} {match.group(3)}"


def tag_for(version: str, build: int) -> str:
    return f"r5-{version}-build{build}"


# Keys


def public_key_raw(private_key: Path) -> bytes:
    der = openssl("pkey", "-in", to_wsl(private_key), "-pubout",
        "-outform", "DER")
    if len(der) != len(ED25519_DER_PREFIX) + 32 \
            or not der.startswith(ED25519_DER_PREFIX):
        die(f"{private_key} is not an Ed25519 key")
    return der[-32:]


def public_key_pem(raw: bytes) -> str:
    der = base64.b64encode(ED25519_DER_PREFIX + raw).decode()
    return f"-----BEGIN PUBLIC KEY-----\n{der}\n-----END PUBLIC KEY-----\n"


def checked_key() -> bytes:
    """The release key's public half; it must be the one in git."""
    if not RELEASE_KEY.is_file():
        die(f"no release key at {RELEASE_KEY}: run keygen first, or put "
            "the saved copy back")
    raw = public_key_raw(RELEASE_KEY)
    if not PUBLIC_KEY.is_file() \
            or PUBLIC_KEY.read_text(encoding="ascii") != public_key_pem(raw):
        die(f"{PUBLIC_KEY} is not the public half of {RELEASE_KEY}")
    return raw


def keygen(args: argparse.Namespace) -> None:
    if RELEASE_KEY.exists():
        die(f"{RELEASE_KEY} exists already; a second key would make every "
            "earlier signature useless. Remove it by hand only on purpose")
    CONFIG.mkdir(parents=True, exist_ok=True)
    openssl("genpkey", "-algorithm", "ED25519", "-out", to_wsl(RELEASE_KEY))
    raw = public_key_raw(RELEASE_KEY)
    PUBLIC_KEY.parent.mkdir(parents=True, exist_ok=True)
    PUBLIC_KEY.write_text(public_key_pem(raw), encoding="ascii", newline="\n")
    say(f"made {RELEASE_KEY}")
    say(f"public key {raw.hex()}")
    say(f"wrote {PUBLIC_KEY}; commit it")
    say("keep a copy of the private key outside this computer now")


# The stick log


def read_stick_log(log: Path) -> tuple[Path, str]:
    """The image and its SHA-256 from a write-stick.py log that matched."""
    if not log.is_file():
        die(f"no stick log at {log}")
    text = log.read_text(encoding="utf-8", errors="replace")
    image = digest = None
    for line in text.splitlines():
        if line.startswith("image ") and ", " in line and image is None:
            image = Path(line[6:].rsplit(", ", 1)[0])
        match = re.match(r"^image sha256 ([0-9a-f]{64})", line)
        if match:
            digest = match.group(1)
    if "stick matches the image" not in text:
        die(f"{log} does not say the stick matched the image")
    if image is None or digest is None:
        die(f"{log} names no image or no image sha256")
    return image, digest


# Release notes


def whats_new(text: str, after: int, upto: int) -> list[tuple[int, str, str]]:
    """The What's new sections with after < build <= upto, newest first."""
    sections: list[tuple[int, str, list[str]]] = []
    for line in text.splitlines():
        match = HEADING.match(line.strip())
        if match:
            sections.append((int(match.group(2)), match.group(3), []))
        elif sections:
            sections[-1][2].append(line.rstrip())
    return [(build, title, "\n".join(body).strip())
        for build, title, body in sections if after < build <= upto]


def previous_release_build() -> int:
    raw = gh("release", "list", "--repo", REPO, "--limit", "100",
        "--json", "tagName,isDraft")
    builds = [int(match.group(1)) for entry in json.loads(raw)
        if not entry["isDraft"]
        for match in [TAG.match(entry["tagName"])] if match]
    return max(builds, default=0)


def notes_text(name: str) -> str:
    path = NOTES_DIR / name
    if not path.is_file():
        die(f"no {path}")
    return path.read_text(encoding="utf-8")


def release_sections(build: int, commit: str) -> list[tuple[int, str, str]]:
    """What's new since the previous release. The first release names only
    its own build: the whole history of test builds is not news to someone
    who downloads R5 for the first time."""
    previous = previous_release_build()
    sections = whats_new(git_show(commit, "distro/WHATSNEW"),
        previous if previous else build - 1, build)
    if not sections or sections[0][0] != build:
        die(f"What's new at {commit} has no section for build {build}")
    return sections


def release_notes(version: str, build: int, sections, xz_size: int,
        sums: str) -> str:
    values = {"label": label(version), "build": str(build),
        "size_mb": str(round(xz_size / 1e6)), "xz": XZ_NAME, "iso": ISO_NAME}
    # The comment lines (licence, the draft mark, hints) stay out of the notes.
    def body(name: str) -> str:
        return "\n".join(line for line in notes_text(name).splitlines()
            if not line.lstrip().startswith("<!--"))
    intro = body("intro.md")
    limits = body("known-limits.md")
    for key, value in values.items():
        intro = intro.replace("{" + key + "}", value)
    if not previous_release_build() and (NOTES_DIR / "first-release.md").is_file():
        # The first release: the owner's own text, with its own known
        # limitations, then how to make a USB stick from intro.md.
        steps = intro[intro.index("## Make a USB stick"):]
        parts = [body("first-release.md").strip(), "", steps.strip(), ""]
        limits = ""
    else:
        parts = [intro.strip(), "", "## What's new", ""]
        for section_build, title, text in sections:
            parts += [f"### {title} (Build {section_build})", "", text, ""]
    if limits:
        parts += [limits.strip(), ""]
    parts += ["## Check your download", "",
        "```", sums.strip(), "```", "",
        "`SHA256SUMS.sig` is signed with the R5 release key "
        "(`distro/release/r5-release-key.pem` in this repository). With "
        "OpenSSL 3:", "",
        "```",
        "openssl pkeyutl -verify -pubin -inkey r5-release-key.pem -rawin "
        "-in SHA256SUMS -sigfile SHA256SUMS.sig",
        "```", ""]
    return "\n".join(parts)


# Signing and the update


def sign(data: Path, signature: Path) -> None:
    """Sign data with the release key and check it with the key in git."""
    raw = openssl("pkeyutl", "-sign", "-inkey", to_wsl(RELEASE_KEY),
        "-rawin", "-in", to_wsl(data))
    if len(raw) != 64:
        die("OpenSSL gave no Ed25519 signature")
    signature.write_bytes(raw)
    verify(data, signature)


def verify(data: Path, signature: Path) -> None:
    """Check a signature with the release key in git."""
    check = subprocess.run(["wsl", "-e", "openssl", "pkeyutl", "-verify",
        "-pubin", "-inkey", to_wsl(PUBLIC_KEY), "-rawin",
        "-in", to_wsl(data), "-sigfile", to_wsl(signature)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if check.returncode != 0 \
            or b"Signature Verified Successfully" not in check.stdout:
        die(f"{signature.name} does not verify with the public key in git")


def check_tools() -> None:
    wsl(f"test -x {BFS_SHELL} && test -x {PACKAGE_TOOL}")


def package_name(file: str) -> str:
    """The package name in an .hpkg file name, with or without version."""
    if not PACKAGE_FILE.match(file):
        die(f"{file} is not a package file name the update service takes")
    name = file[:-len(".hpkg")].split("-", 1)[0]
    if not PACKAGE_NAME.match(name):
        die(f"{file} has no valid package name")
    return name


def first_builds(build: int) -> dict[str, int]:
    """Package name -> the first channel build that had it, from the newest
    release before this one that carries an update. Empty for the first."""
    raw = gh("api", "--paginate", f"repos/{REPO}/releases?per_page=100",
        "--jq", ".[] | select(.draft == false) | "
        "{tag: .tag_name, assets: [.assets[].name]}")
    earlier = []
    for line in raw.splitlines():
        entry = json.loads(line)
        match = TAG.match(entry["tag"])
        if match and int(match.group(1)) < build \
                and {"channel.json", "channel.sig"} <= set(entry["assets"]):
            earlier.append((int(match.group(1)), entry["tag"]))
    if not earlier:
        say("no earlier release has an update: no package counts as new")
        return {}
    old_build, tag = max(earlier)
    with tempfile.TemporaryDirectory() as folder:
        gh("release", "download", tag, "--repo", REPO, "--pattern",
            "channel.json", "--pattern", "channel.sig", "--dir", folder)
        listing = Path(folder) / "channel.json"
        verify(listing, Path(folder) / "channel.sig")
        old = json.loads(listing.read_text("utf-8"))
    say(f"new packages are counted from {tag}")
    return {p["name"]: int(p.get("since", old_build))
        for p in old["packages"]}


def make_update(image: Path, out: Path, version: str, build: int, tag: str,
        sections) -> None:
    """The packages of the image, in r5-update-packages.tar, and the signed
    channel.json that lists them (the update service's format 1)."""
    say("taking the packages out of the image")
    work = out / "update"
    work_wsl, src = quote(to_wsl(work)), quote(to_wsl(image))
    lines = wsl(f"""set -e
rm -rf {work_wsl}
mkdir -p {work_wsl}/packages {work_wsl}/haiku
{BFS_SHELL} --start-offset {BFS_OFFSET} {src} >/dev/null <<EOF
cp -r myfs/system/packages/. :{to_wsl(work)}/packages
quit
EOF
cd {work_wsl}/packages
rm -rf administrative
for f in *; do test -f "$f" && case "$f" in *.hpkg) ;; *) echo "not a package: $f" >&2; exit 1;; esac; done
haiku=$(ls haiku-*.hpkg haiku.hpkg 2>/dev/null | head -1)
test -n "$haiku"
{PACKAGE_TOOL} extract -C {work_wsl}/haiku "$haiku" >/dev/null
loader=$(find {work_wsl}/haiku -name haiku_loader.efi -type f)
test "$(printf '%s\\n' "$loader" | wc -l)" = 1 && test -n "$loader"
echo "loader $(sha256sum < "$loader" | cut -d' ' -f1)"
for f in *.hpkg; do echo "pkg $(stat -c %s "$f") $(sha256sum "$f")"; done
{package_links.script(PACKAGE_TOOL)}
tar -cf {quote(to_wsl(out / PACKAGE_TAR))} --owner=0 --group=0 *.hpkg
""").decode().splitlines()
    loader_sha = None
    packages = []
    for line in lines:
        if line.startswith("loader "):
            loader_sha = line[7:].strip()
        elif line.startswith("pkg "):
            _, size, digest, file = line.split(None, 3)
            file = file.lstrip("*")
            name = package_name(file)
            if any(p["name"] == name for p in packages):
                die(f"the image has two files for the package {name}")
            packages.append({"name": name, "file": file, "size": int(size),
                "sha256": digest})
    links = package_links.read(lines)
    since = first_builds(build)
    for package in packages:
        info = links.get(package["file"])
        if not info or not info["provides"]:
            die(f"{package['file']} does not say what it provides")
        # 0: not new, so a computer that lacks it removed it.
        package["since"] = since.get(package["name"], build) if since else 0
        package.update(info)
    # A computer that lacks a package gets it when another one requires it,
    # so everything that is required has to be in the list.
    unmet = package_links.unmet(packages)
    if unmet:
        die("the update is not complete: " + "; ".join(unmet))
    # The same with versions, by the code the update service uses.
    # Through a file: a command line of Windows is too short for the list.
    check = to_wsl(ROOT / "scripts" / "test-update-requirements.sh")
    with tempfile.TemporaryDirectory() as folder:
        links_file = Path(folder) / "links.txt"
        links_file.write_text(package_links.as_text(packages),
            encoding="utf-8", newline="\n")
        wsl(f"bash {quote(check)} --list < {quote(to_wsl(links_file))}")
    if not loader_sha or not HEX64.match(loader_sha):
        die("haiku_loader.efi was not found in the image's system package")
    if not packages:
        die("the image has no packages")
    listing = {
        "format": 1,
        "build": build,
        "build_id": tag,
        "version": version,
        "loader_changed": True,
        "loader_sha256": loader_sha,
        # The update site keeps three builds (scripts/update-site.py).
        "packages_path": f"builds/{build}/packages",
        "packages": packages,
        # For the Updates page in Settings: What's new since the previous
        # release, in the person's language (distro/WHATSNEW).
        "whats_new": [{"build": b, "title": t, "text": x}
            for b, t, x in sections],
    }
    (out / "channel.json").write_text(json.dumps(listing, indent=2) + "\n",
        encoding="utf-8", newline="\n")
    if (out / "channel.json").stat().st_size > MAX_LIST:
        die("channel.json is larger than the update service reads")
    sign(out / "channel.json", out / "channel.sig")
    wsl(f"rm -rf {work_wsl}")
    size = (out / PACKAGE_TAR).stat().st_size
    say(f"update: {len(packages)} packages, {size} bytes, channel.json signed")


# prepare and draft


def prepare(args: argparse.Namespace) -> None:
    raw_key = checked_key()
    check_tools()
    commit = args.commit
    version = first_value(git_show(commit, "distro/VERSION"))
    build = int(first_value(git_show(commit, "distro/BUILD")))
    tag = tag_for(version, build)
    say(f"R5 {label(version)}, build {build}, commit {commit}, tag {tag}")

    if args.stick_log:
        image, stick_sha = read_stick_log(Path(args.stick_log))
        if args.iso:
            image = Path(args.iso)
    else:
        if not args.iso or not args.sha256 or not HEX64.match(args.sha256):
            die("give --stick-log, or --iso with --sha256 (64 hex digits)")
        image, stick_sha = Path(args.iso), args.sha256
    if not image.is_file():
        die(f"no image at {image}; give --iso with the image that was "
            "written to the stick")
    out = OUT / tag
    if out.exists() and any(out.iterdir()):
        die(f"{out} is not empty; remove it to prepare {tag} again")
    out.mkdir(parents=True, exist_ok=True)

    # The image is read once, into this folder, and everything below (the
    # hash, the .xz and the packages) is made from that copy. A build that
    # finishes meanwhile and replaces the image can then not mix its
    # packages into this release (review C, 9 Dec 2026).
    copy = out / "release-copy.iso"
    say(f"copying {image} once; the release is made from that copy")
    wsl(f"cp -- {quote(to_wsl(image))} {quote(to_wsl(copy))}")

    say("compressing the copy (xz -9, all cores; some minutes)")
    src, xz = quote(to_wsl(copy)), quote(to_wsl(out / XZ_NAME))
    lines = wsl(f"""set -e
sha256sum < {src} | cut -d' ' -f1
xz -T0 -9 -c < {src} > {xz}
xz -dc < {xz} | sha256sum | cut -d' ' -f1
sha256sum < {xz} | cut -d' ' -f1
stat -c %s {xz}
""").decode().split()
    if len(lines) != 4 or not all(HEX64.match(v) for v in lines[:3]) \
            or not lines[3].isdigit():
        die(f"unexpected output from WSL: {lines!r}")
    iso_sha, round_trip, xz_sha = lines[:3]
    xz_size = int(lines[3])
    if iso_sha != stick_sha:
        die(f"the image is not the one that was checked: sha256 {iso_sha}, "
            f"expected {stick_sha}")
    if round_trip != iso_sha:
        die("the .xz does not decompress to the image")
    if xz_size >= GITHUB_LIMIT:
        die(f"{XZ_NAME} is {xz_size} bytes, over GitHub's limit")
    say(f"{XZ_NAME}: {xz_size} bytes; decompresses to the stick's image")

    sums = f"{xz_sha}  {XZ_NAME}\n{iso_sha}  {ISO_NAME}\n"
    (out / "SHA256SUMS").write_text(sums, encoding="ascii", newline="\n")
    sign(out / "SHA256SUMS", out / "SHA256SUMS.sig")
    say(f"signed with the release key {raw_key.hex()[:16]}…")

    sections = release_sections(build, commit)
    if args.no_update:
        # Without the update channel: only the image, its sums and the
        # signature (Alpha 1, 10 Dec 2026: the update service refused a
        # package name with a dot, issue in CHANGELOG).
        say("no update channel for this release (--no-update)")
    else:
        make_update(copy, out, version, build, tag, sections)
    copy.unlink()

    notes = release_notes(version, build, sections, xz_size, sums)
    (out / "notes.md").write_text(notes, encoding="utf-8", newline="\n")
    meta = {"tag": tag, "title": f"R5 {label(version)} (Build {build})",
        "commit": commit, "version": version, "build": build,
        "update": not args.no_update}
    (out / "release.json").write_text(json.dumps(meta, indent=2) + "\n",
        encoding="utf-8", newline="\n")
    say(f"prepared {out}; read notes.md, then: py scripts\\publish-release.py"
        f" draft {tag}")


def draft(args: argparse.Namespace) -> None:
    out = OUT / args.tag
    meta_path = out / "release.json"
    if not meta_path.is_file():
        die(f"{args.tag} is not prepared ({meta_path})")
    meta = json.loads(meta_path.read_text(encoding="utf-8"))
    assets = (XZ_NAME, "SHA256SUMS", "SHA256SUMS.sig")
    if meta.get("update", True):
        assets += ("channel.json", "channel.sig", PACKAGE_TAR)
    for name in assets + ("notes.md",):
        if not (out / name).is_file():
            die(f"{out / name} is missing")
    for name in ("intro.md", "known-limits.md", "first-release.md"):
        if (NOTES_DIR / name).is_file() and DRAFT_MARK in notes_text(name) and not args.draft_text_ok:
            die(f"distro/release/{name} is still a draft the owner has not "
                "approved (--draft-text-ok for a test draft)")
        if (NOTES_DIR / name).is_file() and "<!-- check:" in notes_text(name)                 and not args.draft_text_ok:
            die(f"distro/release/{name} has a line marked <!-- check: ...: "
                "confirm it on the stick, then remove the mark (or the line)")
    commit = gh("api", f"repos/{REPO}/commits/{meta['commit']}",
        "--jq", ".sha").strip()
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        die(f"{meta['commit']} is not a commit on GitHub")
    gh("release", "create", meta["tag"], "--repo", REPO, "--draft",
        "--target", commit, "--title", meta["title"],
        "--notes-file", str(out / "notes.md"),
        *[str(out / name) for name in assets])
    say(f"draft {meta['tag']} made on GitHub; nothing is public. The owner "
        "reads it and presses Publish there")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("keygen", help="make the R5 release key")
    command = commands.add_parser("prepare",
        help="compress, sum, sign and write the notes")
    command.add_argument("--commit", required=True,
        help="the commit the build was cut from")
    command.add_argument("--stick-log",
        help="the .write.log of the stick that passed")
    command.add_argument("--no-update", action="store_true",
        help="leave the update channel out of this release")
    command.add_argument("--sha256",
        help="without --stick-log: the SHA-256 of --iso when it was checked")
    command.add_argument("--iso",
        help="the image, when it moved after the stick was written")
    command = commands.add_parser("draft", help="make a draft release")
    command.add_argument("tag")
    command.add_argument("--draft-text-ok", action="store_true",
        help="allow notes the owner has not approved (test drafts)")
    args = parser.parse_args()
    {"keygen": keygen, "prepare": prepare, "draft": draft}[args.command](args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
