/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "VideoDecoders.h"

#include <string.h>


VideoDecoders::VideoDecoders()
{
	memset(fEntries, 0, sizeof(fEntries));
}


/*!	\a team is the one that the kernel named. A report without a size says that
	the decoder is gone.
*/
void
VideoDecoders::Report(team_id team, const server_video_decoder_command& report)
{
	Entry* entry = NULL;
	Entry* unused = NULL;
	for (int32 i = 0; i < kMaxVideoDecoders; i++) {
		Entry& candidate = fEntries[i];
		if (!_IsCurrent(candidate)) {
			if (unused == NULL)
				unused = &candidate;
		} else if (candidate.info.team == team
			&& candidate.decoder == report.decoder) {
			entry = &candidate;
			break;
		}
	}

	if (report.width <= 0 || report.height <= 0) {
		if (entry != NULL)
			entry->time = 0;
		return;
	}

	if (entry == NULL)
		entry = unused;
	if (entry == NULL)
		return;

	entry->decoder = report.decoder;
	entry->time = system_time();
	entry->info.team = team;
	entry->info.hardware = report.hardware;
	entry->info.width = report.width;
	entry->info.height = report.height;
	memcpy(entry->info.format, report.format, sizeof(entry->info.format));
	entry->info.format[sizeof(entry->info.format) - 1] = '\0';
}


int32
VideoDecoders::Get(server_video_decoder* list, int32 maxCount) const
{
	int32 count = 0;
	for (int32 i = 0; i < kMaxVideoDecoders && count < maxCount; i++) {
		if (_IsCurrent(fEntries[i]))
			list[count++] = fEntries[i].info;
	}
	return count;
}


/*static*/ bool
VideoDecoders::_IsCurrent(const Entry& entry)
{
	// Two reports may be missed, when the port was full or a picture was late.
	return entry.time != 0
		&& system_time() - entry.time < 3 * kVideoDecoderReportInterval;
}
