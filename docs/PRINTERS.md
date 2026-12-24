# Printers

How R5 prints, for more than one account, and without a printer's own
driver. The design and the owner's choices are in
`generated/PRINTERS-DESIGN.md` (issue #4725). The Settings page is in
`docs/SETTINGS.md`.

## Where printers live

Printers belong to the computer. `find_directory(B_USER_PRINTERS_DIRECTORY)`
is `/boot/system/settings/printers` for every account (build 10012,
`docs/MULTIUSER.md`). Login keeps that folder root:admin, folders 0775
(`distro/users/AccountAdmin.cpp`, `refresh_machine_settings_access`).

`print_server` (`application/x-vnd.Be-PSRV`) is a system service, uid 0, one
for everyone. Since 30 Nov 2026 it starts with the system, because it
watches for USB printers: the job in `distro/print/launch/print_server`
(installed by `scripts/apply-zeroconf.py`) runs `launch_roster start
x-vnd.be-psrv`. The service itself is not defined a second time: launch_daemon
then counts its init target twice and refuses the job as a cyclic dependency.
A message still starts it when it is not running.

## Print jobs

`BPrintJob::BeginJob()` writes the job in the person's own
`~/config/cache/print-spool` (mode 0700), not in the printer folder, where
only an administrator may write. `CommitJob()` names the file in
`PSRV_PRINT_SPOOLED_JOB`. print_server moves it into the printer folder
(`PrintServerApp::R5AdoptSpoolFile()`), but only a plain file with one link,
in that very folder of the account that owns it, with the spool file type and
an existing printer. It writes the owner in `r5:owner` (int32 uid). Before
this, a standard account could not print at all.

A job an older program wrote straight into the printer folder (an
administrator's) is printed as before.

## Who runs what

Everything a person sees or answers while printing runs as that person
(9 Dec 2026). print_server is uid 0 and keeps only what needs it: the spool,
the queue, the status, and sending a job to a USB, parallel or serial
device or over the network (LPR needs port 721, which only root may use).
Haiku's design stays: the dialogs come from driver add-ons loaded by
`print_addon_server`, and the add-on interface (`config_page`, `config_job`,
`default_settings`, `take_job`, `init_transport`) is unchanged. What changed
is who starts `print_addon_server`.

| Step | Runs in | As |
|---|---|---|
| Page setup and Print setup window, the printer menu | `print_addon_server` started by the person's `BPrintJob` (`ConfigWindow`, moved from print_server) | the person |
| The driver's page and job dialogs | the same `print_addon_server` | the person |
| "There are no printers set up. Set one up now?", then Settings | the same `print_addon_server` | the person |
| The preview ("Show preview before printing") | `print_addon_server` started by `BPrintJob::CommitJob()`, before the job is sent | the person |
| A "Print To File" printer: the save panel, the driver and the file | the same `print_addon_server`; the job never reaches print_server | the person |
| Adopting the spool file, the queue, status, notifications | print_server | uid 0 |
| Driver defaults (no window) | `print_addon_server` started by print_server | uid 0 |
| Sending a job to a device or a network printer | `print_addon_server` started by print_server | uid 0 |
| Adding a printer (the transport's and driver's setup windows) | `print_addon_server` started by print_server for an administrator's `R5_PSRV_ADD_PRINTER` | uid 0 |
| Save as PDF (PDF Writer without a transport) | `print_addon_server` started by print_server, writes into the owner's Documents (`SaveToDocuments.cpp`) | uid 0 |

A program it starts runs as the person, and app_server puts its windows
on that person's desktop. So the uid comes from the kernel, not from a
message: no return address is trusted and no uid is changed.

- **Messages.** `kMessageR5PageSetup`, `kMessageR5PrintSetup` and
  `kMessageR5CommitJob`, at the end of `PrintAddOnServerProtocol.h`
  (`distro/rest/headers/private/print`). `BPrintJob::ConfigPage()` and
  `ConfigJob()` still ask print_server which printer (`PSRV_GET_ACTIVE_PRINTER`
  with the person's own choice), then send the setup message to their own
  `print_addon_server` and wait for the answer, as they waited for
  print_server before. `CommitJob()` sends `kMessageR5CommitJob` when the
  printer's transport is "Print To File" or the job asks for a preview, and
  does not wait. Otherwise the job goes to print_server directly, as before.
- **The save panel of "Print To File"** (`print_to_file` in `distro/rest`)
  opens in the person's Documents (`r5_find_documents_directory()`). When the
  file cannot be made, an alert names the file and the reason, and the person
  can choose another place. When writing fails halfway, the rest of the job is
  dropped, the half file is removed and one alert says why.
- **The person's job file.** `kMessageR5CommitJob` takes only a plain file
  with one link, owned by the person, directly in the person's own
  `B_USER_CACHE_DIRECTORY/print-spool`, which must be a real folder of
  the person that nobody else may write. A link is refused at every step.
- **Settings per person.** The page and job settings made last are kept per
  printer in `r5-settings/print-setup` in `B_USER_SETTINGS_DIRECTORY` (a
  flattened `BMessage`, one `printer` message with `name`, `page`, `job`). Before,
  print_server kept one copy for every account. A driver that also writes
  its last settings on the printer folder (libprint) cannot do so for a
  standard account (the folder is root:admin, 0775); libprint ignores that.
- **print_server refuses.** `PSRV_SHOW_PAGE_SETUP` and `PSRV_SHOW_PRINT_SETUP`
  get `B_NOT_ALLOWED`. A job for a "Print To File" printer that reaches
  print_server (an older program that writes into the printer folder, a
  hand-made `PSRV_PRINT_SPOOLED_JOB`) fails ("Could not print").
- **uid 0 print_addon_server refuses.** Any program can send a message to
  the `print_addon_server` that print_server started. As uid 0 it does only a
  printer's own work, for a printer folder directly in the printer folder
  (checked by device and node, not by name): adding a printer, its
  defaults, and a job whose file is in that printer folder, never for a
  "Print To File" printer. It refuses the setup windows, the driver's job
  dialogs and the R5 messages. libprint shows no preview as uid 0
  (`PrinterDriver::TakeJob()`).
- **Compatibility.** A program that sends `PSRV_SHOW_PAGE_SETUP` or
  `PSRV_SHOW_PRINT_SETUP` to print_server itself, not through `BPrintJob`,
  now gets `B_NOT_ALLOWED` instead of a dialog that ran as root. No Haiku or
  BeOS program is known to do so; every one uses `BPrintJob`. Migration:
  call `BPrintJob::ConfigPage()` or `ConfigJob()`. The scripting property
  "UseConfigWindow" of print_server still answers but changes nothing.
- **Still uid 0, no file access.** libprint's progress window while a job is
  sent to a device or network printer (Cancel only), and the setup windows
  of a transport or driver while an administrator adds a printer.
- **Translations.** The setup window keeps its English texts and the context
  `ConfigWindow`; the "no printers" question keeps `PrintServerApp`. They are
  now in print_addon_server's catalog (`x-vnd.haiku-print-addon-server`,
  `DoCatalogs`). After the first build, `catalogs.py export --add
  servers/print_addon` makes its folder in `distro/catalogs`, and Haiku's
  translations of the same texts are taken over there.

## Requests

Changes go through print_server's admin port (`r5_admin_send()`,
`<R5Admin.h>`), so the kernel names the sender, never the message's return
address. The codes and fields are in `<R5PrintServer.h>`
(`headers/private/print`, from `distro/rest/headers/private/print`).

| Request | Who |
|---|---|
| `R5_PSRV_ADD_PRINTER`, `R5_PSRV_REMOVE_PRINTER`, `R5_PSRV_RENAME_PRINTER`, `R5_PSRV_SET_DRIVER`, `R5_PSRV_SET_SYSTEM_DEFAULT`, `R5_PSRV_TRUST_CERTIFICATE` | An administrator (`r5_admin_sender_allowed()`) |
| `R5_PSRV_CANCEL_JOB` | The job's owner, or an administrator |
| `R5_PSRV_LIST_USB` | Every account (a program cannot read USB printers itself) |

`R5_PSRV_WATCH_STATUS` is a plain message: it only makes print_server ask
the network printers sooner.

The old ways to add or remove a printer (`PSRV_MAKE_PRINTER`, scripting
`B_CREATE_PROPERTY` and `B_DELETE_PROPERTY` "Printer") are refused: they do
not say who sent them. The Printers page uses the requests above (the Printers program only opens that page since 10 Dec 2026).
Setting "ActivePrinter" by scripting, or `PSRV_MAKE_PRINTER_ACTIVE`, changes
nothing: print_server does not write in a person's home. Each person chooses
on the Printers page.

## Default printer

Each account has its own: a fixed printer, or "the printer I used last".
It is kept in the account's own settings,
`~/config/settings/r5-settings/printers` (a flattened `BMessage`: "mode",
"printer", "last used"), as the R5Book asks for a setting a person changes
for themselves. The Printers page writes "mode" and "printer"; the person's
own `BPrintJob` writes "last used" after a job is spooled, and puts the
chosen printer in every request it sends (field "printer"). print_server
takes the printer a request names, else the default for everyone; it does
not need to know who sent a request (AGENTS.md: never decide by the return
address) and never reads a home. An account
that has not chosen gets the default the administrator set for everyone. A
renamed or removed printer is not followed into the homes: an account that
had chosen it gets the default for everyone until it chooses again. A
print job, the print and page setup dialogs, and `PSRV_GET_ACTIVE_PRINTER`
all use the sender's own default. The printer per application that
print_server used to remember (for every account at once) is no longer read.

"Last used" is the printer of the last job that account really printed, not
a printer it only chose in the dialog. Save as PDF does not count.

## Status

For a network (IPP) printer, print_server asks *Get-Printer-Attributes* every
30 seconds while that printer has a job, and every printer while the Printers
page watches; otherwise never. It writes on the printer folder:

| Attribute | Type | Meaning |
|---|---|---|
| `r5:state` | string | `ready`, `printing`, `stopped`, `offline` |
| `r5:reasons` | string | IPP `printer-state-reasons` without `-error`, `-warning`, `-report`, comma separated; `offline` when it did not answer |
| `r5:ipp` | message | Every attribute it reported: ink (`marker-*`), model, paper, resolutions, colour, sides, formats |
| `r5:checked` | int64 | When, in microseconds of real time |

A USB printer reports no status to R5 yet: the page shows "Status unknown".

## Notifications

print_server sends them; the registrar shows a uid 0 sender's notification to
the person who is signed in. A click opens Settings on the Printers page
(`--page printers --printer <name>`, or `--add <transport> <port>`).
Notifications have no buttons in R5: a click is the action.

| When | Title | Text |
|---|---|---|
| A USB printer that is not added is plugged in | Printer found | "%printer% is connected with USB. Add it?" |
| A job was handed to the printer | Printed | "%job%, %pages% pages, on %printer%." |
| A job failed | Could not print | "%job% could not be printed on %printer%." |
| Out of paper | Out of paper | "%printer% needs paper. %job% waits." |
| Paper jam | Paper jam | "%printer% has a paper jam. Clear it to go on." |
| No answer while a job waits | Printer offline | "%printer% does not answer. %job% waits until it is back." |
| Ink or toner at or below the printer's own low mark, once per colour until it is above it again | Ink is low | "%printer%: %color% is at %level% %." |

"Printed" means the printer took the job; R5 does not yet follow the job at
the printer until the paper is out.

## Printing without a driver

The AirPrint driver (`distro/print/airprint`) prints to IPP Everywhere and
AirPrint printers:

- what the printer can do comes from `r5:ipp`: paper (`media-supported`,
  `media-default`), resolution (`pwg-raster-document-resolution-supported`,
  or `RS` in `urf-supported`), colour and grey, two-sided
  (`sides-supported`, `DM` in `urf-supported`). Before the printer answered
  once, A4, Letter, Legal, A5, 300 and 600 dpi, colour and grey are offered;
- PWG raster (PWG 5102.4) when the printer takes `image/pwg-raster`, else
  Apple raster (`image/urf`): sRGB 24-bit or sGray 8-bit, compressed (line
  repeat and runs), the whole sheet with white around the printable area,
  the PWG media name;
- the IPP transport names the format from the data (`RaS2`, `UNIRAST`,
  `%PDF`, `%!PS`) in `document-format`;
- `ipps://` (IPP over TLS): `IppTls.cpp`, `BSecureSocket`. See "Printer
  certificates" below.
- a chunked reply (`Transfer-Encoding: chunked`) is decoded
  (`HttpURLConnection.cpp`), for print jobs and for print_server's status
  check. Each chunk size is checked; a reply larger than 8 MB is refused.
  Any other transfer coding (`gzip, chunked`) is refused with a clear
  error.
- one read from the printer waits at most 60 seconds
  (`kSocketReadTimeout`, `transports/shared/Socket.h`), over a plain
  connection and over TLS. A printer that stops answering fails the job
  instead of holding the queue. A write has no limit: a printer without
  paper stops reading until the tray is filled. The LPR transport uses the
  same socket code and gets the same read limit.

## Printer certificates

An `ipps://` printer almost always signs its own certificate, so no
certificate authority vouches for it. R5 trusts it on first use, as CUPS
does (issue #5272):

- The first time print_server connects to the printer (a job or a status
  check), it keeps the certificate's fingerprint on the printer's folder as
  `r5:cert`.
- Later it compares. The same certificate: the connection goes on. Another
  one: nothing is sent, the fingerprint is kept as `r5:cert-new`, the job
  fails with a message that points to Settings › Printers, and syslog says
  so.
- Settings › Printers shows "Certificate changed" on the card and a line with
  "Trust new certificate…" (gray until the lock is open). That asks with the
  old and the new fingerprint, then sends `R5_PSRV_TRUST_CERTIFICATE`:
  `r5:cert-new` becomes `r5:cert`. Details shows both fingerprints.
- When the printer shows its old certificate again, `r5:cert-new` goes away
  by itself.
- A certificate that a certificate authority does vouch for is accepted
  without this check, as before.
- While a printer is being added it has no folder yet, so its certificate is
  accepted and kept at the first job or status check after that.

The fingerprint is SHA-256, in groups of two hex digits, of the certificate
as `BCertificate::String()` prints it (version, serial, issuer, subject,
dates, public key and signature). `BCertificate` gives no access to the
encoded certificate, so it is not the number a browser or the printer's own
web page shows. It does change whenever the certificate changes.

Before 11 Dec 2026, `PrinterSecureSocket` connected in its constructor,
before its own `CertificateVerificationFailed()` was in place, so
BSecureSocket's default refused every self-signed printer. It now connects
after it is made.

## Printers that do not speak IPP

Not every network printer offers IPP. Many Epson inkjets (the XP-2200
series, for example) announce only `_pdl-datastream._tcp` (port 9100) and
`_printer._tcp` (LPD), with `pdl=application/vnd.epson.escpr`. Since 9 Dec
2026:

- the Printers page and Settings › Network › Discovery look for
  `_ipp._tcp`, `_ipps._tcp`, `_pdl-datastream._tcp` and `_printer._tcp`,
  one entry per printer name. IPP wins when a printer offers it; else port
  9100 (HP JetDirect transport, `host:port`); else LPD (LPR transport,
  `host/queue` with the queue from `rp`);
- the driver follows the `pdl` key, whole words only: ESC/P-R gives
  Epson Inkjet, PCL XL gives PCL6, PCL gives PCL5, PostScript gives PS.
  Before, "EPSON" was read as PostScript because it contains "PS";
- `gethostbyname()` answers `.local` names through mDNS, as
  `getaddrinfo()` already did, so the JetDirect transport reaches
  `EPSON3D879B.local`;
- an LPR printer added from the page gets its server and queue
  (`_lpr/server_name`, `_lpr/queue_name`).

The Epson Inkjet driver (`distro/print/escpr`) sends each page through
Epson's own ESC/P-R library (GPL-2.0-or-later, `README.R5.md`): 360 dpi,
3 mm borders, the 18 page sizes of the XP-2200 series (A4 to A6, B5, B6,
Letter, Legal, 16K, photo sizes from 9 x 13 cm to 8 x 10 in, the postcard
and three envelopes), colour or black ink, eight paper types and two
qualities.

`r5_mdns_browse()` (libnetwork, `distro/zeroconf/r5_mdns.c`) was audited
at the same time: it now asks on every network interface, waits for the
full answer time instead of stopping at the first reply, reads answers up
to 9000 bytes, ignores goodbye records, handles names with dots in them,
answers subtype browses, and gives the TXT record to the caller
(`r5_mdns_txt_value()`).

## IPP on x86_64

Haiku's IPP code read an integer as `sizeof(long)` bytes, eight on x86_64,
and lost its place in every response after the first integer; ranges and
resolutions were read as three separate values. All three follow RFC 8010
now (`IppContent.cpp`). Before, R5 could read nothing back from an IPP
printer.

## Tested

QEMU, 30 Nov 2026, with a pretend IPP printer on the host (usernet,
10.0.2.2:8631): print_server runs 30 seconds after start; it asks the printer
every 30 seconds while a job waits; `r5:state` is `ready`, `r5:reasons` is
`media-empty,marker-supply-low`, `r5:ipp` has every attribute (model, ink,
formats, paper, sides, colour, 300x300dpi), and the yellow cartridge at 10 %
under a low mark of 15 % is noted once.

## Limits

- Printing itself, a real printer's status, USB and TLS (with the
  certificate check) are not tested: they need a real printer (QEMU usernet
  is not a LAN).
- Apple raster follows CUPS's writer; no AirPrint-only printer was tried.
- Landscape pages are not checked against a printer.
- A job already at the printer cannot be cancelled from R5.
- A USB printer that has only an output endpoint is still not seen by the
  USB transport (a Haiku limit, unchanged).

## Print queue

As Windows' print queue (30 Nov 2026): an administrator pauses and resumes a
printer (`R5_PSRV_PAUSE_PRINTER`; the folder gets `r5:paused` and
`Printer::HandleSpooledJob()` sends nothing while it is there); a person
restarts their own failed job (`R5_PSRV_RESTART_JOB`) and cancels all their
own waiting jobs at once (`R5_PSRV_CANCEL_ALL`), an administrator anyone's.
print_server asks a printer for `printer-more-info`, its own web page.
