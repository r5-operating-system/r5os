#!/usr/bin/env python3
"""Copy the mail date fix, the POP3 flush fix, the home-layout folders
(POP3, IMAP) and STARTTLS (IMAP, SMTP, POP3) into the Haiku tree."""
from __future__ import annotations

import pathlib
import shutil
import sys


FILES = (
    "src/kits/mail/mail_util.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/pop3/POP3.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/pop3/Jamfile",
    "src/add-ons/mail_daemon/inbound_protocols/pop3/ConfigView.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/Jamfile",
    "src/add-ons/mail_daemon/inbound_protocols/imap/Settings.cpp",
    # STARTTLS for IMAP, SMTP and POP3 (docs/design/MAIL.md).
    "headers/private/mail/StartTLSSocket.h",
    "src/kits/mail/Jamfile",
    "src/kits/mail/StartTLSSocket.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/ConfigView.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/FolderConfigWindow.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPConnectionWorker.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/Settings.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Protocol.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Protocol.h",
    "src/add-ons/mail_daemon/outbound_protocols/smtp/ConfigView.cpp",
    "src/add-ons/mail_daemon/outbound_protocols/smtp/SMTP.cpp",
    # IMAP IDLE (docs/design/MAIL.md).
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPConnectionWorker.h",
    # IMAP flags: the flag after a reply (docs/design/MAIL.md).
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPFolder.cpp",
    # IMAP move and delete on the server (MOVE, UIDPLUS, SPECIAL-USE).
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Commands.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Commands.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPFolder.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPProtocol.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/IMAPProtocol.h",
    # Mail stays private: folders 0700, messages 0600 (code review).
    "src/kits/mail/HaikuMailFormatFilter.cpp",
    "src/kits/mail/MailMessage.cpp",
    "src/kits/mail/MailSettings.cpp",
    "src/kits/mail/numailkit.cpp",
    # Haiku Mail's drafts are 0600 in a 0700 folder (code review).
    "src/apps/mail/MailWindow.cpp",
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
