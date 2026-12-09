#!/usr/bin/env python3
"""Copy the mail date fix, the POP3 flush fix and the home-layout folders
(POP3, IMAP) into the Haiku tree."""
from __future__ import annotations

import pathlib
import shutil
import sys


FILES = (
    "src/kits/mail/mail_util.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/pop3/POP3.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/pop3/Jamfile",
    "src/add-ons/mail_daemon/inbound_protocols/imap/Jamfile",
    "src/add-ons/mail_daemon/inbound_protocols/imap/Settings.cpp",
    # IMAP move and delete on the server (MOVE, UIDPLUS, SPECIAL-USE).
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Commands.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Commands.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Protocol.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Protocol.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPConnectionWorker.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPConnectionWorker.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPFolder.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPFolder.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPProtocol.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPProtocol.h",
)


def main() -> None:
    root = pathlib.Path(__file__).resolve().parents[1]
    haiku = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else root / "haiku")
    if not haiku.is_dir():
        raise SystemExit(f"haiku tree not found: {haiku}")
    for relative in FILES:
        source = root / "distro" / "mail" / relative
        if not source.is_file():
            raise SystemExit(f"missing {source}")
        destination = haiku / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
        print(f"copied {relative}")


if __name__ == "__main__":
    main()
