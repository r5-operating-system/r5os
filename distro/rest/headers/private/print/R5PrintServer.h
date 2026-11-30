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
// "mode" (R5_PSRV_DEFAULT_FIXED or R5_PSRV_DEFAULT_LAST_USED), "printer"
// (for fixed). For the sender's own account.
#define R5_PSRV_SET_MY_DEFAULT		'r5pM'
// Reply: "mode", "printer" (the fixed choice), "last used", "effective"
// (the printer that a print job of the sender gets now), "system default".
#define R5_PSRV_GET_MY_DEFAULT		'r5pG'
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

#endif	// _R5_PRINT_SERVER_H
