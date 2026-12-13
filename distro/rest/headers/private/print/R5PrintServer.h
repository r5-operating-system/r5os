/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5 requests to print_server and the attributes it writes on a printer
 * folder. A request that changes something goes through the admin port
 * (r5_admin_send(), <R5Admin.h>), so the kernel names the sender: adding,
 * removing, renaming a printer and changing its driver need an
 * administrator; choosing one's own default printer and cancelling one's
 * own job do not. docs/PRINTERS.md describes the contract.
 */
#ifndef _R5_PRINT_SERVER_H
#define _R5_PRINT_SERVER_H


// Requests, sent with r5_admin_send() to print_server
// (PSRV_SIGNATURE_TYPE). The reply has "status" (int32).

// "name", "driver", "transport", "transport path", optional "connection"
// ("Local" or "Network"), optional "make default" (bool). Administrator.
#define R5_PSRV_ADD_PRINTER			'r5pA'
// "name". Administrator. Waiting jobs are cancelled.
#define R5_PSRV_REMOVE_PRINTER		'r5pR'
// "name", "new name". Administrator.
#define R5_PSRV_RENAME_PRINTER		'r5pN'
// "name", "driver". Administrator.
#define R5_PSRV_SET_DRIVER			'r5pD'
// "name": the default printer for accounts that have not chosen one.
// Administrator.
#define R5_PSRV_SET_SYSTEM_DEFAULT	'r5pS'
// "printer", "job" (the spool file name). The sender's own job, or any job
// for an administrator.
#define R5_PSRV_CANCEL_JOB			'r5pC'
// No fields. Asks print_server to read the status of every network
// printer now, and to keep doing so for a minute. The Printers page sends
// it while it is shown.
#define R5_PSRV_WATCH_STATUS		'r5pW'
// No fields. Reply: one "printer" message per USB printer that is plugged
// in: "port", "transport" ("USB Port"), "name", "make", "model",
// "languages" (the IEEE 1284 command set, for example "PCL,PJL") and
// "added" (bool). A program cannot read USB printers itself.
#define R5_PSRV_LIST_USB			'r5pL'

// The account's own default printer is not kept by print_server: the
// Printers page writes it in ~/config/settings/r5-settings/printers ("mode",
// "printer"), the account's own BPrintJob adds "last used", and
// print_server only reads that file. The values of "mode":
#define R5_PSRV_DEFAULT_FIXED		"fixed"
#define R5_PSRV_DEFAULT_LAST_USED	"last used"


// Attributes print_server writes on a printer folder.

// The account (uid, int32) that sent a spooled job; on the spool file.
#define R5_PSRV_SPOOL_ATTR_OWNER	"r5:owner"

// Short status for a card: "ready", "printing", "stopped", "offline",
// "unknown" (B_STRING_TYPE).
#define R5_PSRV_PRINTER_ATTR_STATE	"r5:state"
// The printer's own words, as IPP keywords separated by commas, for
// example "media-empty,toner-low" (B_STRING_TYPE). Empty when none.
#define R5_PSRV_PRINTER_ATTR_REASONS	"r5:reasons"
// Everything the printer reported, as a flattened BMessage
// (B_MESSAGE_TYPE): one field per IPP attribute name, strings as strings,
// integers and enums as int32, booleans as bool, resolutions as
// "<x>x<y>dpi" strings. Read by the page (ink, model) and by the AirPrint
// driver (paper, resolution, colour, duplex, formats).
#define R5_PSRV_PRINTER_ATTR_IPP	"r5:ipp"
// When the status was read last (bigtime_t, real time in microseconds).
#define R5_PSRV_PRINTER_ATTR_CHECKED	"r5:checked"

// Added 30 Nov 2026: the print queue, as Windows' (issue #4725).

// "name", bool "paused". Administrator. A paused printer keeps its jobs and
// sends none to the printer until it is resumed.
#define R5_PSRV_PAUSE_PRINTER		'r5pP'
// "printer", "job": a failed job is tried again. The sender's own job, or
// any job for an administrator.
#define R5_PSRV_RESTART_JOB			'r5pT'
// "printer": every waiting job the sender may cancel (its own, or all for
// an administrator). Reply: int32 "cancelled".
#define R5_PSRV_CANCEL_ALL			'r5pK'
// On a printer folder while it is paused (int32 1).
#define R5_PSRV_PRINTER_ATTR_PAUSED	"r5:paused"

// Added 11 Dec 2026: trust on first use for ipps:// printers (issue #5272).

// The fingerprint of the TLS certificate an ipps:// printer showed the first
// time, kept by print_server (B_STRING_TYPE, SHA-256 in groups of two hex
// digits, of the certificate as BCertificate::String() prints it).
#define R5_PSRV_PRINTER_ATTR_CERT		"r5:cert"
// The fingerprint of a different certificate the printer showed later
// (B_STRING_TYPE). print_server refuses such a connection and keeps this
// until the certificate is trusted, or until the printer shows its old one
// again.
#define R5_PSRV_PRINTER_ATTR_CERT_NEW	"r5:cert-new"
// "name": R5_PSRV_PRINTER_ATTR_CERT_NEW becomes the trusted certificate.
// Administrator. B_ENTRY_NOT_FOUND when the printer has no changed
// certificate.
#define R5_PSRV_TRUST_CERTIFICATE	'r5pF'

#endif	// _R5_PRINT_SERVER_H
