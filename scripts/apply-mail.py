#!/usr/bin/env python3
"""Copy the mail date fix, the POP3 flush fix, the home-layout folders
(POP3, IMAP), STARTTLS (IMAP, SMTP, POP3) and the R5 parts for Settings >
Online accounts into the Haiku tree. The mail provider list goes into the
haiku package (distro/desktop/build/jam/packages/Haiku, #5175)."""
from __future__ import annotations

import pathlib
import shutil
import sys


FILES = (
    "src/kits/mail/mail_util.cpp",
    # The mail rules (Haiku #18491).
    "headers/private/mail/mail_util.h",
    "src/add-ons/mail_daemon/inbound_filters/match_header/RuleFilter.cpp",
    "src/add-ons/mail_daemon/inbound_filters/match_header/RuleFilter.h",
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
    # The provider list knows STARTTLS ("SSL" 2) and iCloud (#5175), and
    # every provider whose own page was found is encrypted (#5313).
    "src/preferences/mail/ProviderInfo/Jamfile",
    "src/preferences/mail/ProviderInfo/ReadMe",
    "src/preferences/mail/ProviderInfo/aol.com.rdef",
    "src/preferences/mail/ProviderInfo/arcor.de.rdef",
    "src/preferences/mail/ProviderInfo/free.fr.rdef",
    "src/preferences/mail/ProviderInfo/freenet.de.rdef",
    "src/preferences/mail/ProviderInfo/gmx.de.rdef",
    "src/preferences/mail/ProviderInfo/gmx.net.rdef",
    "src/preferences/mail/ProviderInfo/googlemail.com.rdef",
    "src/preferences/mail/ProviderInfo/icloud.com.rdef",
    "src/preferences/mail/ProviderInfo/laposte.net.rdef",
    "src/preferences/mail/ProviderInfo/lycos.de.rdef",
    "src/preferences/mail/ProviderInfo/mac.com.rdef",
    "src/preferences/mail/ProviderInfo/me.com.rdef",
    "src/preferences/mail/ProviderInfo/mymail.ch.rdef",
    "src/preferences/mail/ProviderInfo/netcologne.de.rdef",
    "src/preferences/mail/ProviderInfo/o2online.de.rdef",
    "src/preferences/mail/ProviderInfo/physik.rwth-aachen.de.rdef",
    "src/preferences/mail/ProviderInfo/rediffmail.com.rdef",
    "src/preferences/mail/ProviderInfo/rwth-aachen.de.rdef",
    "src/preferences/mail/ProviderInfo/shaw.ca.rdef",
    "src/preferences/mail/ProviderInfo/t-online.de.rdef",
    "src/preferences/mail/ProviderInfo/telus.net.rdef",
    "src/preferences/mail/ProviderInfo/web.de.rdef",
    "src/preferences/mail/ProviderInfo/yahoo.de.rdef",
    # A safe file name for every attachment (#6722).
    "src/kits/mail/MailAttachment.cpp",
    # Haiku Mail's drafts are 0600 in a 0700 folder (code review).
    "src/apps/mail/MailWindow.cpp",
    # UTF-8 as the default character set is really used (#3606).
    "src/apps/mail/MailApp.cpp",
    # Zoom() beside the Deskbar: links libr5ui.so.
    "src/apps/mail/Jamfile",
    # Sendan's send later: mail_daemon waits for MAIL:send_at.
    "src/servers/mail/MailDaemonApplication.cpp",
    "src/servers/mail/MailDaemonApplication.h",
    # IMAP responses: limits for a hostile server (code review S5).
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Response.cpp",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/Response.h",
    # IMAP: a moved message keeps its file (COPYUID).
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/CopyUID.h",
    "src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib/MessageHeader.h",
    # IMAP: only a message that was stored here can have been deleted here.
    "src/add-ons/mail_daemon/inbound_protocols/imap/StoredUIDs.h",
    # POP3: only a message that was in the Trash can have been deleted.
    "src/add-ons/mail_daemon/inbound_protocols/pop3/DeletedMessages.h",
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
