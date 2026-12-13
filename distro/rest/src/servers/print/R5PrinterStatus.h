/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads the status of network (IPP) printers and writes it on the printer
 * folder (R5_PSRV_PRINTER_ATTR_*, <R5PrintServer.h>). It asks a printer
 * every 30 seconds while that printer has a job, and every printer while
 * the Printers page watches (R5_PSRV_WATCH_STATUS); otherwise not at all.
 */
#ifndef R5_PRINTER_STATUS_H
#define R5_PRINTER_STATUS_H


#include <Looper.h>
#include <MessageRunner.h>
#include <Message.h>
#include <OS.h>
#include <String.h>


/*!	Asks the network printers how they are: a BLooper of its own with a
	BMessageRunner tick, so a slow printer never holds up print_server.
*/
class R5PrinterStatus : public BLooper {
public:
								R5PrinterStatus();

			status_t			Start();
			// Stops the ticks and quits the looper, which deletes it.
			void				Stop();

			// Poll every network printer now and for the next minute.
			void				Watch();

	virtual	void				MessageReceived(BMessage* message);

	// Asks one printer for its attributes (Get-Printer-Attributes). B_OK
	// with "ipp" filled when the printer answered. "folder" is the printer's
	// folder, where an ipps:// printer's certificate is kept; NULL for a
	// printer that is not added yet.
	static	status_t			ReadAttributes(const char* url,
									BMessage& ipp,
									const char* folder = NULL);

private:
			void				_Check();
			void				_Poll(const BString& name,
									const BString& folder,
									const BString& url);
			void				_Notify(const BString& name,
									const BString& folder,
									const BMessage& ipp, bool reachable,
									const BString& oldReasons,
									const BString& newReasons);

			BMessageRunner*		fRunner;
			bigtime_t			fWatchUntil;
			BMessage			fLastPoll;
				// printer name -> bigtime_t of the last poll
};


#endif	// R5_PRINTER_STATUS_H
