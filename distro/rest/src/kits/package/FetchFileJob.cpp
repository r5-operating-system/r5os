/*
 * Copyright 2011-2021, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler <axeld@pinc-software.de>
 *		Rene Gollent <rene@gollent.com>
 *		Oliver Tappe <zooey@hirschkaefer.de>
 *		Stephan Aßmus <superstippi@gmx.de>
 */


#include "FetchFileJob.h"

#include <stdio.h>
#include <sys/wait.h>

#include <Path.h>

#ifdef HAIKU_TARGET_PLATFORM_HAIKU
#	include <HttpRequest.h>
#	include <UrlRequest.h>
#	include <UrlProtocolRoster.h>
using namespace BPrivate::Network;
#endif

#include "FetchUtils.h"


namespace BPackageKit {

namespace BPrivate {


#ifdef HAIKU_TARGET_PLATFORM_HAIKU

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A download that gets no further stops after this many attempts.
static const int32 kMaxFailedAttempts = 5;
static const bigtime_t kFirstRetryDelay = 1000000;
// SPDX-SnippetEnd


FetchFileJob::FetchFileJob(const BContext& context, const BString& title,
	const BString& fileURL, const BEntry& targetEntry)
	:
	inherited(context, title),
	fFileURL(fileURL),
	fTargetEntry(targetEntry),
	fTargetFile(&targetEntry, B_CREATE_FILE | B_WRITE_ONLY),
	fError(B_ERROR),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fDownloadProgress(0.0),
	fBytes(0),
	fTotalBytes(0),
	fUrlRequest(NULL),
	fIsHttpError(false)
	// SPDX-SnippetEnd
{
}


FetchFileJob::~FetchFileJob()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	delete fUrlRequest;
	// SPDX-SnippetEnd
}


float
FetchFileJob::DownloadProgress() const
{
	return fDownloadProgress;
}


const char*
FetchFileJob::DownloadURL() const
{
	return fFileURL.String();
}


const char*
FetchFileJob::DownloadFileName() const
{
	return fTargetEntry.Name();
}


off_t
FetchFileJob::DownloadBytes() const
{
	return fBytes;
}


off_t
FetchFileJob::DownloadTotalBytes() const
{
	return fTotalBytes;
}


status_t
FetchFileJob::Execute()
{
	status_t result = fTargetFile.InitCheck();
	if (result != B_OK)
		return result;

	result = FetchUtils::SetFileType(fTargetFile,
		"application/x-vnd.haiku-package");
	if (result != B_OK) {
		fprintf(stderr, "failed to set file type for '%s': %s\n",
			DownloadFileName(), strerror(result));
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int32 failedAttempts = 0;
	bool tryAgain;
	do {
		fIsHttpError = false;
		delete fUrlRequest;
		fUrlRequest = BUrlProtocolRoster::MakeRequest(fFileURL.String(),
			&fTargetFile, this);
		if (fUrlRequest == NULL)
			return B_BAD_VALUE;

		// Try to resume the download where we left off
		off_t currentPosition = 0;
		if (fTargetFile.GetSize(&currentPosition) != B_OK)
			currentPosition = 0;

		BHttpRequest* http = dynamic_cast<BHttpRequest*>(fUrlRequest);
		if (http == NULL && currentPosition > 0) {
			// Only HTTP can send the rest of a file.
			fTargetFile.SetSize(0);
			currentPosition = 0;
		} else if (currentPosition > 0)
			http->SetRangeStart(currentPosition);
		fTargetFile.Seek(currentPosition, SEEK_SET);

		thread_id thread = fUrlRequest->Run();
		wait_for_thread(thread, NULL);

		if (fIsHttpError) {
			// What came in is the server's error page, not a part of the file.
			fTargetFile.SetSize(currentPosition);
		}

		tryAgain = _PrepareRetry(currentPosition, failedAttempts);
	} while (tryAgain);
	// SPDX-SnippetEnd

	if (fError == B_OK) {
		result = FetchUtils::MarkDownloadComplete(fTargetFile);
		if (result != B_OK) {
			fprintf(stderr, "failed to mark download '%s' as complete: %s\n",
				DownloadFileName(), strerror(result));
		}
	}

	return fError;
}


void
FetchFileJob::DownloadProgress(BUrlRequest*, off_t bytesReceived,
	off_t bytesTotal)
{
	if (bytesTotal != 0) {
		fBytes = bytesReceived;
		fTotalBytes = bytesTotal;
		fDownloadProgress = (float)bytesReceived/bytesTotal;
		NotifyStateListeners();
	}
}


void
FetchFileJob::RequestCompleted(BUrlRequest* request, bool success)
{
	fError = request->Status();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// BHttpRequest gives an error of its own for a 404, with the page written.
	const BHttpResult* answer
		= dynamic_cast<const BHttpResult*>(&request->Result());
	if (answer != NULL) {
		uint16 answerClass = BHttpRequest::StatusCodeClass(answer->StatusCode());
		fIsHttpError = answerClass == B_HTTP_STATUS_CLASS_CLIENT_ERROR
			|| answerClass == B_HTTP_STATUS_CLASS_SERVER_ERROR;
	}
	// SPDX-SnippetEnd

	if (success) {
		const BHttpResult* httpResult = dynamic_cast<const BHttpResult*>
			(&request->Result());
		if (httpResult != NULL) {
			uint16 code = httpResult->StatusCode();
			uint16 codeClass = BHttpRequest::StatusCodeClass(code);

			switch (codeClass) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				case B_HTTP_STATUS_CLASS_CLIENT_ERROR:
					// The same question gets the same answer.
					fError = B_ERROR;
					break;
				case B_HTTP_STATUS_CLASS_SERVER_ERROR:
					fError = B_IO_ERROR;
					break;
				// SPDX-SnippetEnd
				default:
					fError = B_OK;
					break;
			}
			switch (code) {
				case B_HTTP_STATUS_OK:
				case B_HTTP_STATUS_PARTIAL_CONTENT:
					fError = B_OK;
					break;
				case B_HTTP_STATUS_REQUEST_TIMEOUT:
				case B_HTTP_STATUS_GATEWAY_TIMEOUT:
					fError = B_DEV_TIMEOUT;
					break;
				case B_HTTP_STATUS_NOT_IMPLEMENTED:
					fError = B_NOT_SUPPORTED;
					break;
				case B_HTTP_STATUS_UNSUPPORTED_MEDIA_TYPE:
					fError = B_UNKNOWN_MIME_TYPE;
					break;
				case B_HTTP_STATUS_REQUESTED_RANGE_NOT_SATISFIABLE:
					fError = B_RESULT_NOT_REPRESENTABLE; // alias for ERANGE
					break;
				case B_HTTP_STATUS_UNAUTHORIZED:
					fError = B_PERMISSION_DENIED;
					break;
				case B_HTTP_STATUS_FORBIDDEN:
				case B_HTTP_STATUS_METHOD_NOT_ALLOWED:
				case B_HTTP_STATUS_NOT_ACCEPTABLE:
					fError = B_NOT_ALLOWED;
					break;
				case B_HTTP_STATUS_NOT_FOUND:
					fError = B_NAME_NOT_FOUND;
					break;
				case B_HTTP_STATUS_BAD_GATEWAY:
					fError = B_BAD_DATA;
					break;
				default:
					break;
			}
		}
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A server may ignore the range that we asked for, and send the whole file.
	That has to replace what we have, not follow it.
*/
void
FetchFileJob::HeadersReceived(BUrlRequest* request)
{
	const BHttpResult* result
		= dynamic_cast<const BHttpResult*>(&request->Result());
	if (result != NULL && result->StatusCode() == B_HTTP_STATUS_OK) {
		fTargetFile.SetSize(0);
		fTargetFile.Seek(0, SEEK_SET);
	}
}


/*!	Returns whether the download should go on, after a pause. An attempt that
	brought new data doesn't count as failed: a large file over a bad line may
	need many of them.
*/
bool
FetchFileJob::_PrepareRetry(off_t previousSize, int32& failedAttempts)
{
	if (fError == B_RESULT_NOT_REPRESENTABLE && previousSize > 0) {
		// What we have is not a part of this file: start over.
		fTargetFile.SetSize(0);
		return true;
	}

	if (fError != B_IO_ERROR && fError != B_DEV_TIMEOUT)
		return false;

	off_t size;
	if (fTargetFile.GetSize(&size) == B_OK && size > previousSize)
		failedAttempts = 0;
	else if (++failedAttempts >= kMaxFailedAttempts)
		return false;

	snooze(kFirstRetryDelay << failedAttempts);
	return true;
}
// SPDX-SnippetEnd


void
FetchFileJob::Cleanup(status_t jobResult)
{
	if (jobResult != B_OK)
		fTargetEntry.Remove();
}


status_t
FetchFileJob::Stop()
{
	return fUrlRequest->Stop();
}


#else // HAIKU_TARGET_PLATFORM_HAIKU


FetchFileJob::FetchFileJob(const BContext& context, const BString& title,
	const BString& fileURL, const BEntry& targetEntry)
	:
	inherited(context, title),
	fFileURL(fileURL),
	fTargetEntry(targetEntry),
	fTargetFile(&targetEntry, B_CREATE_FILE | B_WRITE_ONLY),
	fDownloadProgress(0.0)
{
}


FetchFileJob::~FetchFileJob()
{
}


float
FetchFileJob::DownloadProgress() const
{
	return fDownloadProgress;
}


const char*
FetchFileJob::DownloadURL() const
{
	return fFileURL.String();
}


const char*
FetchFileJob::DownloadFileName() const
{
	return fTargetEntry.Name();
}


off_t
FetchFileJob::DownloadBytes() const
{
	return fBytes;
}


off_t
FetchFileJob::DownloadTotalBytes() const
{
	return fTotalBytes;
}


status_t
FetchFileJob::Execute()
{
	return B_UNSUPPORTED;
}


status_t
FetchFileJob::Stop()
{
	return B_UNSUPPORTED;
}


void
FetchFileJob::Cleanup(status_t jobResult)
{
	if (jobResult != B_OK)
		fTargetEntry.Remove();
}


#endif // HAIKU_TARGET_PLATFORM_HAIKU

}	// namespace BPrivate

}	// namespace BPackageKit
