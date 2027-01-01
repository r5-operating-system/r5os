/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _VIDEO_DECODERS_H
#define _VIDEO_DECODERS_H


#include "ServerInterface.h"


/*!	The films that programs decode now. A decoder reports itself while it gives
	pictures. A film that is paused, or a program that is gone, stops reporting
	and drops out by itself.
	Only used in the control thread of the media server.
*/
class VideoDecoders {
public:
								VideoDecoders();

			void				Report(team_id team,
									const server_video_decoder_command& report);
			int32				Get(server_video_decoder* list,
									int32 maxCount) const;

private:
			struct Entry {
				server_video_decoder	info;
				int32					decoder;
				bigtime_t				time;
					// of the last report, 0 for a free entry
			};

	static	bool				_IsCurrent(const Entry& entry);

			Entry				fEntries[kMaxVideoDecoders];
};


#endif	// _VIDEO_DECODERS_H
