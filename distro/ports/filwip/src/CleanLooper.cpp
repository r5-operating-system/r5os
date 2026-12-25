/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Counts and erases beside the window.
 */


#include "CleanLooper.h"

#include <OS.h>
#include <TypeConstants.h>

#include <errno.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "CleanItems.h"


namespace {


const bigtime_t kProgressDelay = 50000;
const char* const kQueryType = "application/x-vnd.Be-query";


class ItemEraser : public Eraser {
public:
	ItemEraser(const BMessenger& target, const std::atomic<bool>& stop)
		:
		Eraser(geteuid(), stop),
		fTarget(target),
		fBefore(0),
		fNext(0),
		fReport(false)
	{
	}

	// Asks what the places of an item are, and keeps those with something
	// in them.
	Result Count(int32 item, std::vector<CleanTarget>& counted)
	{
		fReport = false;
		std::vector<CleanTarget> targets;
		Result result;
		result.failed = get_item_targets(item, targets);
		counted.clear();
		for (CleanTarget& target : targets) {
			const Result found = Eraser::Count(target.place);
			result.Add(found);
			if (found.files + found.folders > 0)
				counted.push_back(target);
		}
		return result;
	}

	Result Erase(const std::vector<CleanTarget>& counted, int64 before)
	{
		fReport = true;
		Result result;
		for (const CleanTarget& target : counted) {
			fBefore = before + result.files;
			result.Add(Eraser::Erase(target.place));
		}
		return result;
	}

protected:
	// The folder of the queries can hold anything; only queries go.
	virtual int Accept(int folder, const char* name, bool& accepted)
	{
		const int file = openat(folder, name, O_RDONLY | O_NOFOLLOW
			| O_CLOEXEC);
		if (file < 0)
			return errno;
		char type[B_MIME_TYPE_LENGTH] = {};
		const ssize_t size = fs_read_attr(file, "BEOS:TYPE",
			B_MIME_STRING_TYPE, 0, type, sizeof(type) - 1);
		// A file without a type is not a query.
		const int error = size < 0 && errno != ENOENT ? errno : 0;
		close(file);
		accepted = size > 0 && strcasecmp(type, kQueryType) == 0;
		return error;
	}

	virtual void Progress(const Result& result)
	{
		if (!fReport || system_time() < fNext)
			return;
		fNext = system_time() + kProgressDelay;
		BMessage message(kMsgProgress);
		message.AddInt64("files", fBefore + result.files);
		fTarget.SendMessage(&message);
	}

private:
	BMessenger	fTarget;
	int64		fBefore;
	bigtime_t	fNext;
	bool		fReport;
};


}	// namespace


CleanLooper::CleanLooper(const BMessenger& target)
	:
	BLooper("eraser", B_LOW_PRIORITY),
	fTarget(target),
	fStop(false)
{
	// The walk keeps one open for each folder in a folder. More would not fit
	// on this thread's stack: 448 bytes each, of 256 kB.
	struct rlimit limit;
	limit.rlim_cur = 448;
	limit.rlim_max = RLIM_SAVED_MAX;
	setrlimit(RLIMIT_NOFILE, &limit);
}


void
CleanLooper::Start(BMessage message)
{
	fStop = false;
	if (Lock()) {
		fReport = BMessage();
		Unlock();
	}
	PostMessage(&message);
}


void
CleanLooper::Stop()
{
	fStop = true;
}


void
CleanLooper::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgCount:
			_Count();
			break;
		case kMsgErase:
			_Erase(message);
			break;
		default:
			BLooper::MessageReceived(message);
	}
}


void
CleanLooper::_Count()
{
	ItemEraser eraser(fTarget, fStop);
	for (int32 item = 0; item < kItemCount && !fStop; item++) {
		const Eraser::Result result = eraser.Count(item, fCounted[item]);
		if (fStop)
			break;
		BMessage message(kMsgCounted);
		message.AddInt32("item", item);
		message.AddInt64("files", result.files);
		message.AddInt64("folders", result.folders);
		message.AddInt64("bytes", result.bytes);
		message.AddInt64("failed", result.failed);
		bool isOther = false;
		for (const CleanTarget& target : fCounted[item])
			isOther = isOther || target.isOtherDisk;
		for (const CleanTarget& target : fCounted[item]) {
			if (isOther)
				message.AddString("disk", target.disk);
		}
		fTarget.SendMessage(&message);
	}
	fTarget.SendMessage(kMsgCountDone);
}


void
CleanLooper::_Erase(const BMessage* message)
{
	ItemEraser eraser(fTarget, fStop);
	Eraser::Result total;
	BString open;
	int32 item;
	for (int32 i = 0; message->FindInt32("item", i, &item) == B_OK
			&& !fStop; i++) {
		if (item < 0 || item >= kItemCount)
			continue;
		// It can have been opened since the person was asked.
		const BString program = item_blocked_by(item);
		if (program.Length() > 0) {
			open = program;
			continue;
		}
		total.Add(eraser.Erase(fCounted[item], total.files));
	}

	BMessage done(kMsgErased);
	done.AddInt64("files", total.files);
	done.AddInt64("folders", total.folders);
	done.AddInt64("bytes", total.bytes);
	done.AddInt64("failed", total.failed);
	done.AddString("path", total.firstFailed.c_str());
	done.AddInt32("error", total.firstError);
	done.AddString("open", open);
	fReport = done;
	fTarget.SendMessage(&done);
}
