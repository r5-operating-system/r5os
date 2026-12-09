#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Print the product update channel file as one line of JSON, or nothing.

The channel file (docs/LIBR5.md, "Update service") is
distro/update/product-channel.json plus "public_key": the R5 release key's
public half from distro/release/r5-release-key.pem, as 64 hex digits. While
that key is not in the tree, this prints nothing and the image gets no
channel file, so the update service stays off. apply-overlay.sh puts the
line into the late image script, which writes
/boot/system/settings/r5-update/channel.
"""
import base64
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
KEY = ROOT / "distro" / "release" / "r5-release-key.pem"
TEMPLATE = ROOT / "distro" / "update" / "product-channel.json"
# SubjectPublicKeyInfo of an Ed25519 key, before the 32 key bytes.
ED25519_DER_PREFIX = bytes.fromhex("302a300506032b6570032100")


def main() -> int:
    if not KEY.is_file():
        return 0
    lines = KEY.read_text(encoding="ascii").split()
    if lines[:3] != ["-----BEGIN", "PUBLIC", "KEY-----"] \
            or lines[-3:] != ["-----END", "PUBLIC", "KEY-----"]:
        sys.exit(f"{KEY} is not a PEM public key")
    der = base64.b64decode("".join(lines[3:-3]))
    if len(der) != len(ED25519_DER_PREFIX) + 32 \
            or not der.startswith(ED25519_DER_PREFIX):
        sys.exit(f"{KEY} is not an Ed25519 public key")
    channel = json.loads(TEMPLATE.read_text(encoding="utf-8"))
    channel["public_key"] = der[-32:].hex()
    line = json.dumps(channel, separators=(",", ":"))
    # The late image script holds it between single quotes.
    if "'" in line:
        sys.exit("the channel file must not contain a single quote")
    print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
