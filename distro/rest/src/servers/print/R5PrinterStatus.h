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


#include <Message.h>
#include <OS.h>
#include <String.h>


class R5PrinterStatus {
public:
								R5PrinterStatus();
								~R5PrinterStatus();

			status_t			Start();
			void				Stop();

			// Poll every network printer now and for the next minute.
			void				Watch();

	// Asks one printer for its attributes (Get-Printer-Attributes). B_OK
	// with "ipp" filled when the printer answered.
	static	status_t			ReadAttributes(const char* url,
									BMessage& ipp);

private:
	static	status_t			_Thread(void* data);
			void				_Loop();
			void				_Poll(const BString& name,
									const BString& folder,
									const BString& url);
			void				_Notify(const BString& name,
									const BString& folder,
									const BMessage& ipp, bool reachable,
									const BString& oldReasons,
									const BString& newReasons);

			thread_id			fThread;
			sem_id				fWake;
	volatile bool				fQuit;
	volatile bigtime_t			fWatchUntil;
			BMessage			fLastPoll;
				// printer name -> bigtime_t of the last poll
};


#endif	// R5_PRINTER_STATUS_H
