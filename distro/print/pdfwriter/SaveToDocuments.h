/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Save as PDF (docs/PRINTERS.md): the PDF goes straight into the Documents
 * folder of the account that printed, named after the document, and that
 * account owns it. print_server runs the driver as uid 0 for everyone, so
 * the file is made through an open folder with O_NOFOLLOW and O_EXCL: a
 * link in that folder cannot send the write anywhere else.
 */
#ifndef SAVE_TO_DOCUMENTS_H
#define SAVE_TO_DOCUMENTS_H


#include <DataIO.h>
#include <File.h>
#include <String.h>


class SaveToDocuments : public BDataIO {
public:
								SaveToDocuments();
	virtual						~SaveToDocuments();

			// The job's owner (r5:owner, else the spool file's owner) and
			// its name (_spool/Description).
			status_t			Open(BFile* jobFile);

	virtual	ssize_t				Read(void* buffer, size_t size);
	virtual	ssize_t				Write(const void* buffer, size_t size);

			const BString&		Path() const { return fPath; }
			const BString&		Name() const { return fName; }

			// "Saved as PDF": a click opens the PDF.
			void				Notify();

private:
			BFile				fFile;
			BString				fPath;
			BString				fName;
};


#endif	// SAVE_TO_DOCUMENTS_H
