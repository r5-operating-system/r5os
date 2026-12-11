#!/usr/bin/env python3
"""Copy the mail date fix, the POP3 flush fix, the home-layout folders
(POP3, IMAP), STARTTLS (IMAP, SMTP, POP3) and the R5 parts for Settings >
Online accounts into the Haiku tree, and put the mail provider list in the
system data folder of the regular image too."""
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
    # Settings > Online accounts: the password from the key store.
    "src/add-ons/mail_daemon/outbound_protocols/smtp/Jamfile",
    "src/preferences/mail/AutoConfig.cpp",
    "src/preferences/mail/AutoConfig.h",
    # The provider list knows STARTTLS ("SSL" 2) and iCloud (#5175).
    "src/preferences/mail/ProviderInfo/Jamfile",
    "src/preferences/mail/ProviderInfo/ReadMe",
    "src/preferences/mail/ProviderInfo/gmx.de.rdef",
    "src/preferences/mail/ProviderInfo/gmx.net.rdef",
    "src/preferences/mail/ProviderInfo/icloud.com.rdef",
    "src/preferences/mail/ProviderInfo/mac.com.rdef",
    "src/preferences/mail/ProviderInfo/me.com.rdef",
    "src/preferences/mail/ProviderInfo/web.de.rdef",
    # Haiku Mail's drafts are 0600 in a 0700 folder (code review).
    "src/apps/mail/MailWindow.cpp",
    # Sendan's send later: mail_daemon waits for MAIL:send_at.
    "src/servers/mail/MailDaemonApplication.cpp",
    "src/servers/mail/MailDaemonApplication.h",
    # IMAP responses: limits for a hostile server (code review S5).
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Response.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Response.h",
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
    add_provider_infos_to_system(haiku)


def add_provider_infos_to_system(haiku: pathlib.Path) -> None:
    """Haiku puts the mail provider list only in the image account's home.
    Settings > Online accounts reads it for every account from the system
    data folder too (AutoConfig.cpp, R5 snippet). Idempotent image hook."""
    path = haiku / "build" / "jam" / "images" / "definitions" / "regular"
    text = path.read_text(encoding="utf-8")
    anchor = ("AddFilesToHaikuImage home config settings Mail ProviderInfo :\n"
        "\t$(HAIKU_PROVIDER_INFOS) ;\n")
    line = ("AddFilesToHaikuImage system data Mail ProviderInfo :\n"
        "\t$(HAIKU_PROVIDER_INFOS) ;\n")
    if text.count(line) == 1:
        print("already regular (ProviderInfo in system data)")
        return
    if text.count(line) > 1 or text.count(anchor) != 1:
        raise SystemExit(f"pattern not found once in {path} (ProviderInfo)")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print("patched regular (ProviderInfo in system data)")


if __name__ == "__main__":
    main()
