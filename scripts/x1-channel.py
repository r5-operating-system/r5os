#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The test channel for the X1 Carbon (docs/design/X1-TEST-UPDATER.md).

Windows Python, standard library only. OpenSSL runs in WSL (owner's choice,
8 Dec 2026): Python has no Ed25519 and cannot make a certificate.

    py scripts\\x1-channel.py publish   # take the last build into the channel
    py scripts\\x1-channel.py serve     # serve the channel, receive the logs
    py scripts\\x1-channel.py pause     # the X1 keeps its build
    py scripts\\x1-channel.py resume    # offer the newest published build
    py scripts\\x1-channel.py trust KEY # accept the logs of the X1 with KEY
    py scripts\\x1-channel.py offer ID  # offer an earlier published build
    py scripts\\x1-channel.py plant IMG # QEMU: channel + log key in a copy
    py scripts\\x1-channel.py plant-recovery IMG # QEMU: a recovery copy

Keys and the certificate stay in %USERPROFILE%\\.r5-x1\\, never in git. The
published builds are in WSL, ~/r5os/x1-channel/<build id>/. Logs land in
generated/boot-x1-<n>/.

publish copies the packages out of the shared WSL tree under the build lock
(scripts/build-lock.sh), like the stick. It never runs jam.
"""
from __future__ import annotations

import argparse
import base64
import datetime
import hashlib
import http.server
import json
import os
import re
import shutil
import socket
import ssl
import subprocess
import sys
import threading
import zipfile
from pathlib import Path

import package_links


ROOT = Path(__file__).resolve().parents[1]
CONFIG = Path(os.environ.get("USERPROFILE", str(Path.home()))) / ".r5-x1"
SIGNING_KEY = CONFIG / "channel-key.pem"
SERVER_KEY = CONFIG / "server-key.pem"
SERVER_CERT = CONFIG / "server-cert.pem"
SETTINGS = CONFIG / "settings.json"
TRUSTED = CONFIG / "trusted-x1-keys.txt"
CHANNEL_FILE = CONFIG / "channel"
QEMU_LOG_KEY = CONFIG / "qemu-log-key.pem"
TMP = CONFIG / "tmp"

WSL_TREE = "~/r5os"
# R5_X1_CHANNEL moves the published builds elsewhere in WSL (tests).
WSL_CHANNEL = os.environ.get("R5_X1_CHANNEL", WSL_TREE + "/x1-channel")
WSL_PACKAGE_TOOL = (WSL_TREE
    + "/haiku/generated.x86_64/objects/linux/x86_64/release/tools/package"
    "/package")
WSL_PACKAGES = (WSL_TREE
    + "/haiku/generated.x86_64/objects/haiku/x86_64/packaging/packages")
WSL_VERSION_HEADER = WSL_TREE + "/haiku/headers/private/system/r5_os_version.h"
# The EFI loader of the last build. On x86_64 it travels in haiku.hpkg (the
# haiku_loader package holds the BIOS loader), so its own hash goes in the
# list; the X1 checks /boot/system/haiku_loader.efi against it.
WSL_EFI_LOADER = (WSL_TREE + "/haiku/generated.x86_64/objects/haiku/x86_64"
    "/release/system/boot/efi/haiku_loader.efi")
WSL_SHARED_IMAGE = WSL_TREE + "/haiku/generated.x86_64/r5-os.image"
WSL_BFS_SHELL = (WSL_TREE + "/haiku/generated.x86_64/objects/linux/x86_64"
    "/release/tools/bfs_shell/bfs_shell")

DEFAULT_PORT = 8443
KEEP_BUILDS = 5
MAX_LOG_SIZE = 64 * 1024 * 1024
ED25519_DER_PREFIX = bytes.fromhex("302a300506032b6570032100")
ED25519_PRIVATE_DER_PREFIX = bytes.fromhex("302e020100300506032b657004220420")
BUILD_ID = re.compile(r"^[0-9]+-[0-9]{8}T[0-9]{6}$")
KEY_HEX = re.compile(r"^[0-9a-f]{64}$")
# Haiku package names hold no "-": a file is "<name>.hpkg" (as the jam
# build leaves it) or "<name>-<version>-<revision>-<arch>.hpkg".
# A Haiku package name (no "-", "/", "<", ">", "=", "!" or white space,
# BPackageInfo) that can start a package file name, as the update service
# checks it: "libavif1.0" is one.
PACKAGE_NAME = re.compile(r"^[A-Za-z0-9_~+][A-Za-z0-9_.~+]{0,199}$")


def die(message: str) -> None:
    raise SystemExit(f"x1-channel: {message}")


def say(message: str) -> None:
    stamp = datetime.datetime.now().strftime("%H:%M:%S")
    print(f"{stamp}  {message}", flush=True)


# WSL and OpenSSL


def wsl(script: str, data: bytes | None = None) -> bytes:
    # Not a login shell: its profile could print into the binary output.
    result = subprocess.run(["wsl", "-e", "bash", "-c", script], input=data,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode != 0:
        die(result.stderr.decode(errors="replace").strip()
            or f"WSL command failed: {script}")
    return result.stdout


def wsl_text(script: str) -> str:
    return wsl(script).decode().strip()


def to_wsl(path: Path) -> str:
    return wsl_text(f"wslpath -u '{path}'")


def channel_dir() -> Path:
    """The WSL channel folder as Windows sees it (\\\\wsl.localhost\\...)."""
    return Path(wsl_text(f"mkdir -p {WSL_CHANNEL} && wslpath -w {WSL_CHANNEL}"))


def openssl(*args: str, data: bytes | None = None) -> bytes:
    quoted = " ".join("'" + arg.replace("'", "'\\''") + "'" for arg in args)
    return wsl("openssl " + quoted, data)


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


def ed25519_verify(public_raw: bytes, data: bytes, signature: bytes) -> bool:
    TMP.mkdir(parents=True, exist_ok=True)
    token = os.urandom(8).hex()
    paths = {name: TMP / f"{token}.{name}" for name in ("key", "data", "sig")}
    try:
        paths["key"].write_text(public_key_pem(public_raw), encoding="ascii")
        paths["data"].write_bytes(data)
        paths["sig"].write_bytes(signature)
        result = subprocess.run(["wsl", "-e", "openssl", "pkeyutl", "-verify",
            "-pubin", "-inkey", to_wsl(paths["key"]), "-rawin",
            "-in", to_wsl(paths["data"]), "-sigfile", to_wsl(paths["sig"])],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        return result.returncode == 0 \
            and b"Signature Verified Successfully" in result.stdout
    finally:
        for path in paths.values():
            path.unlink(missing_ok=True)


# Keys, certificate, channel file


def lan_address() -> str:
    # A UDP socket sends nothing on connect(); it only picks the route.
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.connect(("192.0.2.1", 9))
        return probe.getsockname()[0]


def local_name() -> str:
    """This machine's mDNS name, which Windows answers on the LAN."""
    return socket.gethostname().split(".")[0].lower() + ".local"


def channel_text(host: str, port: int) -> str:
    channel = {
        "url": f"https://{host}:{port}",
        "certificate": SERVER_CERT.read_text(encoding="ascii"),
        "public_key": public_key_raw(SIGNING_KEY).hex(),
        "test": True,
        "interval": 30,
        "keep_states": 10,
    }
    return json.dumps(channel, indent=2) + "\n"


def load_settings() -> dict:
    if SETTINGS.is_file():
        return json.loads(SETTINGS.read_text(encoding="utf-8"))
    return {}


def ensure_keys(host: str | None, port: int | None) -> dict:
    CONFIG.mkdir(parents=True, exist_ok=True)
    settings = load_settings()
    if host:
        settings["host"] = host
    # Owner, 11 Dec 2026: the X1 finds this machine by its .local name, so
    # a new address from the router changes nothing on the X1. The
    # certificate is pinned whole, so its name does not matter.
    settings.setdefault("host", local_name())
    if port:
        settings["port"] = port
    settings.setdefault("port", DEFAULT_PORT)
    SETTINGS.write_text(json.dumps(settings, indent=2) + "\n",
        encoding="utf-8")

    if not SIGNING_KEY.is_file():
        say(f"making the channel signing key {SIGNING_KEY}")
        openssl("genpkey", "-algorithm", "ED25519", "-out",
            to_wsl(SIGNING_KEY))
    if not SERVER_CERT.is_file() or not SERVER_KEY.is_file():
        say(f"making the server certificate {SERVER_CERT}")
        host = settings["host"]
        san = f"IP:{host}" if re.fullmatch(r"[0-9.]+", host) else f"DNS:{host}"
        openssl("req", "-x509", "-newkey", "ec", "-pkeyopt",
            "ec_paramgen_curve:P-256", "-nodes", "-days", "3650",
            "-subj", "/CN=R5 X1 test channel", "-addext",
            f"subjectAltName={san}", "-keyout", to_wsl(SERVER_KEY),
            "-out", to_wsl(SERVER_CERT))

    text = channel_text(settings["host"], settings["port"])
    if not CHANNEL_FILE.is_file() \
            or CHANNEL_FILE.read_text(encoding="utf-8") != text:
        CHANNEL_FILE.write_text(text, encoding="utf-8", newline="\n")
        say(f"channel file written: {CHANNEL_FILE}")
        say("copy it to /boot/system/settings/r5-update/channel on the X1 "
            "(owner root, mode 644)")
    return settings


# publish, pause, resume


def read_current(folder: Path) -> str | None:
    current = folder / "current"
    if not current.is_file():
        return None
    build_id = current.read_text(encoding="ascii").strip()
    return build_id if BUILD_ID.match(build_id) else None


def set_current(folder: Path, build_id: str) -> None:
    (folder / "current").write_text(build_id + "\n", encoding="ascii",
        newline="\n")


def published_builds(folder: Path) -> list[str]:
    return sorted((entry.name for entry in folder.iterdir()
        if entry.is_dir() and BUILD_ID.match(entry.name)),
        key=lambda name: name.split("-", 1)[1])


def package_name(file: str) -> str:
    """The package name in an .hpkg file name, with or without version."""
    if not file.endswith(".hpkg"):
        die(f"{file} is not a package")
    name = file[:-len(".hpkg")].split("-", 1)[0]
    if not PACKAGE_NAME.match(name):
        die(f"{file} has no valid package name")
    return name


def publish(args: argparse.Namespace) -> None:
    ensure_keys(None, None)
    folder = channel_dir()
    stamp = datetime.datetime.now().strftime("%Y%m%dT%H%M%S")

    # Copy under the build lock: the next build of any session overwrites
    # the shared tree's packages.
    say("copying the packages out of the WSL tree (waits for a running build)")
    # This checkout's build-lock.sh, on the shared tree's lock file (the
    # one build-locked.sh takes from every worktree).
    lock_script = to_wsl(Path(__file__).resolve().parent / "build-lock.sh")
    # The jam build's folder, plus any folder given with an extra
    # --packages (recipe packages, see docs/design/X1-TEST-UPDATER.md).
    folders = args.packages or [WSL_PACKAGES]
    # A file name in two folders is refused, not overwritten.
    copies = "".join(f'for f in {folder}/*.hpkg; do b=${{f##*/}}; '
        f'if [ -e "$dir/$b" ]; then echo "$b is in two folders" >&2; '
        f'exit 1; fi; cp -p "$f" "$dir"/; done\n' for folder in folders)
    script = f"""set -e
export R5_BUILD_LOCK_FILE={WSL_TREE}/.r5-build.lock
. '{lock_script}'
build=$(sed -n 's/^#define R5_OS_BUILD \\([0-9]*\\)$/\\1/p' {WSL_VERSION_HEADER})
version=$(sed -n 's/^#define R5_OS_VERSION "\\(.*\\)"$/\\1/p' {WSL_VERSION_HEADER})
test -n "$build"
id="$build-{stamp}"
dir={WSL_CHANNEL}/"$id"/packages
mkdir -p "$dir"
{copies}echo "loader $(sha256sum < {WSL_EFI_LOADER} | cut -d' ' -f1)"
cd "$dir"
echo "id $id"
echo "version $version"
for f in *.hpkg; do echo "pkg $(stat -c %s "$f") $(sha256sum "$f")"; done
{package_links.script(WSL_PACKAGE_TOOL)}
"""
    lines = wsl(script).decode().splitlines()
    build_id = version = loader_sha = None
    packages = []
    for line in lines:
        if line.startswith("loader "):
            loader_sha = line[7:].strip()
        elif line.startswith("id "):
            build_id = line[3:].strip()
        elif line.startswith("version "):
            version = line[8:].strip()
        elif line.startswith("pkg "):
            _, size, digest, file = line.split(None, 3)
            file = file.lstrip("*")
            name = package_name(file)
            if any(p["name"] == name for p in packages):
                die(f"two files for the package {name}: give each folder"
                    " only one build of a package")
            packages.append({"name": name, "file": file,
                "size": int(size), "sha256": digest})
    links = package_links.read(lines)
    for package in packages:
        info = links.get(package["file"])
        if not info or not info["provides"]:
            die(f"{package['file']} does not say what it provides")
        package.update(info)
    if not build_id or not BUILD_ID.match(build_id) or not packages:
        die("the WSL tree gave no build number or no packages")
    if not loader_sha or not re.fullmatch(r"[0-9a-f]{64}", loader_sha):
        die("the WSL tree has no EFI loader (haiku_loader.efi)")

    # Only for the log and the list: the X1 compares the loader itself.
    previous = read_current(folder)
    loader_changed = True
    if previous:
        old = json.loads((folder / previous / "channel.json").read_text())
        loader_changed = old.get("loader_sha256") != loader_sha

    listing = {
        "format": 1,
        "build": int(build_id.split("-", 1)[0]),
        "build_id": build_id,
        "version": version or "",
        "loader_changed": loader_changed,
        "loader_sha256": loader_sha,
        "packages": packages,
    }
    target = folder / build_id
    data = (json.dumps(listing, indent=2) + "\n").encode()
    (target / "channel.json").write_bytes(data)
    signature = openssl("pkeyutl", "-sign", "-inkey", to_wsl(SIGNING_KEY),
        "-rawin", "-in", to_wsl(target / "channel.json"))
    if len(signature) != 64:
        die("OpenSSL gave no Ed25519 signature")
    (target / "channel.sig").write_bytes(signature)
    say(f"published {build_id}: {len(packages)} packages"
        f"{', the loader changed' if loader_changed else ''}")

    if (folder / "paused").exists():
        say("the channel is paused: the X1 keeps its build "
            "(py scripts\\x1-channel.py resume offers this one)")
    else:
        set_current(folder, build_id)
        say(f"the X1 gets {build_id} at its next check")

    current = read_current(folder)
    for old_id in published_builds(folder)[:-KEEP_BUILDS]:
        if old_id != current:
            shutil.rmtree(folder / old_id, ignore_errors=True)


def pause(_: argparse.Namespace) -> None:
    folder = channel_dir()
    (folder / "paused").write_text("paused\n", encoding="ascii")
    say(f"paused: the X1 keeps {read_current(folder) or 'its build'}")


def resume(_: argparse.Namespace) -> None:
    folder = channel_dir()
    (folder / "paused").unlink(missing_ok=True)
    builds = published_builds(folder)
    if builds:
        set_current(folder, builds[-1])
        say(f"resumed: the X1 gets {builds[-1]}")
    else:
        say("resumed; nothing is published yet")


def offer(args: argparse.Namespace) -> None:
    """Offers an earlier published build again: the X1 installs it as a new
    build when it differs from what runs (a forced failed start in QEMU, or
    looking for the build that broke something). Test channel only; the
    product channel never goes back (UpdateService::_Check())."""
    folder = channel_dir()
    builds = published_builds(folder)
    if args.build_id not in builds:
        die(f"{args.build_id} is not published; published: "
            + (", ".join(builds) or "none"))
    (folder / "paused").unlink(missing_ok=True)
    set_current(folder, args.build_id)
    say(f"the X1 gets {args.build_id} at its next check")


def trust(args: argparse.Namespace) -> None:
    key = args.key.strip().lower()
    if not KEY_HEX.match(key):
        die("a log key is 64 hex digits (r5update status shows it on the X1)")
    add_trusted(key)
    say(f"the logs of the X1 with key {key[:16]}... are accepted")


def add_trusted(key: str) -> None:
    CONFIG.mkdir(parents=True, exist_ok=True)
    if key not in trusted_keys():
        with TRUSTED.open("a", encoding="ascii") as file:
            file.write(key + "\n")


# plant (QEMU only)


def qemu_log_key() -> tuple[bytes, str]:
    """The log key of every QEMU guest: 64 bytes (seed, then the public
    key, as LogUpload.cpp reads them) and the public key in hex. Made once,
    kept in CONFIG and trusted, so a QEMU round trip needs no typing."""
    if not QEMU_LOG_KEY.is_file():
        say(f"making the QEMU guests' log key {QEMU_LOG_KEY}")
        openssl("genpkey", "-algorithm", "ED25519", "-out",
            to_wsl(QEMU_LOG_KEY))
    der = openssl("pkey", "-in", to_wsl(QEMU_LOG_KEY), "-outform", "DER")
    if len(der) != len(ED25519_PRIVATE_DER_PREFIX) + 32 \
            or not der.startswith(ED25519_PRIVATE_DER_PREFIX):
        die(f"{QEMU_LOG_KEY} is not an Ed25519 key")
    public = public_key_raw(QEMU_LOG_KEY)
    return der[-32:] + public, public.hex()


def bfs_shell(image: str, commands: list[str]) -> str:
    text = "\n".join(commands + ["quit"]) + "\n"
    result = subprocess.run(["wsl", "-e", "bash", "-c",
        f"{WSL_BFS_SHELL} '{image}'"], input=text.encode(),
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
    return result.stdout.decode(errors="replace")


def plant(args: argparse.Namespace) -> None:
    """Puts the test channel and a trusted log key into a QEMU test's own
    copy of the raw image, with bfs_shell in WSL (as scripts/r5_try_image.py
    plants its marker). QEMU usernet has no mDNS, so the URL names this
    machine by its address."""
    image = args.image
    if not image.startswith("/") or "'" in image:
        die("give the image copy as a full WSL path")
    shared = wsl_text(f"realpath -m {WSL_SHARED_IMAGE}")
    if wsl_text(f"realpath -m '{image}'") == shared:
        die("never the shared r5-os.image: copy it first")
    wsl(f"test -f '{image}' && test -x {WSL_BFS_SHELL}")

    settings = ensure_keys(None, None)
    host = args.host or lan_address()
    secret, public = qemu_log_key()
    TMP.mkdir(parents=True, exist_ok=True)
    token = os.urandom(8).hex()
    channel = TMP / f"{token}.channel"
    key = TMP / f"{token}.log-key"
    try:
        channel.write_text(channel_text(host, settings["port"]),
            encoding="utf-8", newline="\n")
        key.write_bytes(secret)
        folder = "myfs/system/settings/r5-update"
        commands = [
            f"mkdir {folder}",
            f"rm {folder}/channel",
            f"cp :{to_wsl(channel)} {folder}/channel",
            f"chmod 644 {folder}/channel",
            f"rm {folder}/log-key",
            f"cp :{to_wsl(key)} {folder}/log-key",
            f"chmod 600 {folder}/log-key",
        ]
        # mkdir and rm fail when there is nothing to do; bfs_shell goes on.
        output = bfs_shell(image, commands)
    finally:
        channel.unlink(missing_ok=True)
        key.unlink(missing_ok=True)
    listing = bfs_shell(image, [f"ls {folder}"])
    if not re.search(r"\bchannel\b", listing) \
            or not re.search(r"\blog-key\b", listing):
        die("bfs_shell did not plant both files:\n" + output + listing)
    add_trusted(public)
    say(f"planted in {image}: channel https://{host}:{settings['port']},"
        f" log key {public[:16]}... (trusted)")


def plant_recovery(args: argparse.Namespace) -> None:
    """QEMU only (13 Dec 2026): makes a copy of the raw image into a recovery
    system for make_gpt_disk(recovery=...) of scripts/qemu-stability-tests.py,
    by planting the recovery marker system/settings/r5-recovery
    (R5RecoveryPartition.h) with bfs_shell. The update service writes a
    recovery partition only when that marker is there."""
    image = args.image
    if not image.startswith("/") or "'" in image:
        die("give the image copy as a full WSL path")
    shared = wsl_text(f"realpath -m {WSL_SHARED_IMAGE}")
    if wsl_text(f"realpath -m '{image}'") == shared:
        die("never the shared r5-os.image: copy it first")
    wsl(f"test -f '{image}' && test -x {WSL_BFS_SHELL}")

    TMP.mkdir(parents=True, exist_ok=True)
    marker = TMP / f"{os.urandom(8).hex()}.r5-recovery"
    try:
        marker.write_bytes(b"")
        folder = "myfs/system/settings"
        output = bfs_shell(image, [
            f"rm {folder}/r5-recovery",
            f"cp :{to_wsl(marker)} {folder}/r5-recovery",
            f"chmod 644 {folder}/r5-recovery",
        ])
    finally:
        marker.unlink(missing_ok=True)
    listing = bfs_shell(image, [f"ls {folder}"])
    if not re.search(r"\br5-recovery\b", listing):
        die("bfs_shell did not plant the marker:\n" + output + listing)
    say(f"planted the recovery marker in {image}")


def trusted_keys() -> set[str]:
    if not TRUSTED.is_file():
        return set()
    return {line.strip() for line in TRUSTED.read_text().splitlines()
        if KEY_HEX.match(line.strip())}


# serve


def next_boot_dir() -> Path:
    generated = ROOT / "generated"
    highest = 0
    if generated.is_dir():
        for child in generated.iterdir():
            match = re.fullmatch(r"boot-x1-([0-9]+)", child.name)
            if match:
                highest = max(highest, int(match.group(1)))
    return generated / f"boot-x1-{highest + 1}"


def save_logs(body: bytes) -> Path:
    folder = next_boot_dir()
    folder.mkdir(parents=True)
    (folder / "logs.zip").write_bytes(body)
    with zipfile.ZipFile(folder / "logs.zip") as archive:
        for info in archive.infolist():
            name = info.filename
            if info.is_dir() or "/" in name or "\\" in name or ".." in name \
                    or name.startswith(".") or info.file_size > MAX_LOG_SIZE:
                continue
            (folder / name).write_bytes(archive.read(info))
    return folder


class ChannelHandler(http.server.BaseHTTPRequestHandler):
    server_version = "R5-x1-channel"
    folder: Path = Path()
    lock = threading.Lock()
    seen: dict = {}

    def log_message(self, format: str, *args) -> None:
        pass

    def _send(self, code: int, data: bytes = b"",
            content_type: str = "application/octet-stream") -> None:
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if data:
            self.wfile.write(data)

    def _send_file(self, path: Path) -> None:
        size = path.stat().st_size
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(size))
        self.end_headers()
        with path.open("rb") as file:
            shutil.copyfileobj(file, self.wfile, 1024 * 1024)

    def do_GET(self) -> None:
        build_id = read_current(self.folder)
        if not build_id:
            self._send(404)
            return
        build = self.folder / build_id
        client = self.client_address[0]
        if self.path in ("/channel.json", "/channel.sig"):
            if self.path == "/channel.json":
                with self.lock:
                    if self.seen.get(client) != build_id:
                        self.seen[client] = build_id
                        say(f"{client} fetched the list of {build_id}")
            self._send(200, (build / self.path[1:]).read_bytes())
            return
        if self.path.startswith("/packages/"):
            name = self.path[len("/packages/"):]
            listing = json.loads((build / "channel.json").read_text())
            if name not in {p["file"] for p in listing["packages"]}:
                self._send(404)
                return
            say(f"{client} downloads {name}")
            self._send_file(build / "packages" / name)
            return
        self._send(404)

    def do_POST(self) -> None:
        client = self.client_address[0]
        if self.path != "/logs":
            self._send(404)
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = -1
        if length <= 0 or length > MAX_LOG_SIZE:
            self._send(413)
            return
        key = (self.headers.get("X-R5-Key") or "").strip().lower()
        signature = (self.headers.get("X-R5-Signature") or "").strip().lower()
        body = self.rfile.read(length)
        if not KEY_HEX.match(key) or not re.fullmatch(r"[0-9a-f]{128}",
                signature):
            self._send(400)
            return
        if key not in trusted_keys():
            say(f"{client} sent logs with an unknown key {key}")
            say(f"  if it is the X1: py scripts\\x1-channel.py trust {key}")
            self._send(403)
            return
        if not ed25519_verify(bytes.fromhex(key), body,
                bytes.fromhex(signature)):
            say(f"{client} sent logs with a wrong signature; refused")
            self._send(403)
            return
        with self.lock:
            folder = save_logs(body)
        info = (folder / "r5-update.txt")
        summary = ""
        if info.is_file():
            fields = dict(line.split(": ", 1) for line in
                info.read_text(errors="replace").splitlines() if ": " in line)
            summary = f"build {fields.get('build id', '?')}, " \
                f"{fields.get('start', '?')} start"
        say(f"{client} started ({summary}); logs in "
            f"{folder.relative_to(ROOT)}")
        if info.is_file():
            # The X1 names a log file it could not collect (LogUpload.cpp).
            for line in info.read_text(errors="replace").splitlines():
                if line.startswith("not collected: "):
                    say(f"  {line}")
        self._send(200, b"saved\n", "text/plain")


def serve(args: argparse.Namespace) -> None:
    settings = ensure_keys(args.host, args.port)
    print(CHANNEL_FILE.read_text(encoding="utf-8"))
    ChannelHandler.folder = channel_dir()

    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    context.load_cert_chain(str(SERVER_CERT), str(SERVER_KEY))
    server = http.server.ThreadingHTTPServer(("0.0.0.0", settings["port"]),
        ChannelHandler)
    server.socket = context.wrap_socket(server.socket, server_side=True)

    current = read_current(ChannelHandler.folder)
    say(f"serving https://{settings['host']}:{settings['port']} "
        f"(build {current or 'none yet'}"
        f"{', paused' if (ChannelHandler.folder / 'paused').exists() else ''})")
    say("Ctrl+C stops")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        say("stopped")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    command = commands.add_parser("publish",
        help="take the last build into a new channel version")
    command.add_argument("--packages", action="append",
        help="a WSL folder with .hpkg files (default: the jam build's);"
        " give it again to add recipe packages")
    command.set_defaults(run=publish)

    command = commands.add_parser("serve", help="serve the channel")
    command.add_argument("--host",
        help="the name or address the X1 uses for this machine")
    command.add_argument("--port", type=int)
    command.set_defaults(run=serve)

    commands.add_parser("pause", help="the X1 keeps its build") \
        .set_defaults(run=pause)
    commands.add_parser("resume", help="offer the newest published build") \
        .set_defaults(run=resume)

    command = commands.add_parser("offer",
        help="offer an earlier published build again")
    command.add_argument("build_id")
    command.set_defaults(run=offer)

    command = commands.add_parser("plant", help="put the test channel and"
        " a trusted log key into a QEMU test's own image copy")
    command.add_argument("image", help="the image copy, a full WSL path")
    command.add_argument("--host", help="this machine's address as the"
        " guest reaches it (default: its LAN address)")
    command.set_defaults(run=plant)

    command = commands.add_parser("plant-recovery", help="make a QEMU"
        " test's own image copy into a recovery system (the marker)")
    command.add_argument("image", help="the image copy, a full WSL path")
    command.set_defaults(run=plant_recovery)

    command = commands.add_parser("trust", help="accept an X1's logs")
    command.add_argument("key")
    command.set_defaults(run=trust)

    args = parser.parse_args()
    args.run(args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
