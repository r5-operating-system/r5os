/*
 * Copyright 2011, Oliver Tappe <zooey@hirschkaefer.de>
 * Copyright 2013, Rene Gollent <rene@gollent.com>
 * Copyright 2015, Axel Dörfler <axeld@pinc-software.de>
 * Distributed under the terms of the MIT License.
 */
#ifndef _PACKAGE__PRIVATE__FETCH_FILE_JOB_H_
#define _PACKAGE__PRIVATE__FETCH_FILE_JOB_H_


#include <Entry.h>
#include <File.h>
#include <String.h>

#ifdef HAIKU_TARGET_PLATFORM_HAIKU
#	include <UrlProtocolListener.h>
#endif

#include <package/Job.h>

#ifdef HAIKU_TARGET_PLATFORM_HAIKU
using BPrivate::Network::BUrlProtocolListener;
using BPrivate::Network::BUrlRequest;
#endif


namespace BPackageKit {

namespace BPrivate {


#ifdef HAIKU_TARGET_PLATFORM_HAIKU
class FetchFileJob : public BJob, public BUrlProtocolListener {
#else // HAIKU_TARGET_PLATFORM_HAIKU
class FetchFileJob : public BJob {
#endif // HAIKU_TARGET_PLATFORM_HAIKU

	typedef	BJob				inherited;

public:
								FetchFileJob(const BContext& context,
									const BString& title,
									const BString& fileURL,
									const BEntry& targetEntry);
	virtual						~FetchFileJob();

			float				DownloadProgress() const;
			const char*			DownloadURL() const;
			const char*			DownloadFileName() const;
			off_t				DownloadBytes() const;
			off_t				DownloadTotalBytes() const;
			status_t			Stop();

#ifdef HAIKU_TARGET_PLATFORM_HAIKU
	virtual void	DownloadProgress(BUrlRequest*,
						off_t bytesReceived, off_t bytesTotal);
	virtual void 	RequestCompleted(BUrlRequest* request,
						bool success);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual void	HeadersReceived(BUrlRequest* request);
// SPDX-SnippetEnd
#endif

protected:
	virtual	status_t			Execute();
	virtual	void				Cleanup(status_t jobResult);

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifdef HAIKU_TARGET_PLATFORM_HAIKU
			bool				_PrepareRetry(off_t previousSize,
									int32& failedAttempts);
#endif
// SPDX-SnippetEnd
			BString				fFileURL;
			BEntry				fTargetEntry;
			BFile				fTargetFile;
			status_t			fError;
			float				fDownloadProgress;
			off_t				fBytes;
			off_t				fTotalBytes;

#ifdef HAIKU_TARGET_PLATFORM_HAIKU
			BUrlRequest*			fUrlRequest;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				fIsHttpError;
									// the server answered with an error page
// SPDX-SnippetEnd
#endif
};


}	// namespace BPrivate

}	// namespace BPackageKit


#endif // _PACKAGE__PRIVATE__FETCH_FILE_JOB_H_
