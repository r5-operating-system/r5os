/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The R5 Graphics Kit, libr5graphics.so (docs/design/GRAPHICS-KIT.md).
 * BVideoPicture is one picture of a video, as the decoder made it. It stays
 * where it is: on the GPU when the GPU decoded it, else in memory.
 */
#ifndef _VIDEO_PICTURE_H
#define _VIDEO_PICTURE_H


#include <MediaDefs.h>
#include <SupportDefs.h>


class BBitmap;
class BMediaTrack;


namespace BGraphicsKit {


/*!	Copies of an object stand for the same picture, so a copy costs nothing.
	The decoder gets the memory back with the last one. Do not keep many: a
	decoder on the GPU has room for only a few pictures.

	One object is for one thread at a time. Copies of it can be in others.
*/
class BVideoPicture {
public:
								BVideoPicture();
								BVideoPicture(const BVideoPicture& other);
								~BVideoPicture();
			BVideoPicture&		operator=(const BVideoPicture& other);

			// B_OK when there is a picture, else B_NO_INIT.
			status_t			InitCheck() const;

			// The next picture of a video track, as
			// BMediaTrack::ReadFrames(). The two can be mixed. The track
			// needs a decoded format (BMediaTrack::DecodedFormat()), but its
			// color space and size do not matter here. B_NOT_SUPPORTED when
			// the decoder can only do ReadFrames(). After an error this
			// object is empty.
			status_t			ReadFrom(BMediaTrack* track,
									media_header* header = NULL);
			// A copy of a bitmap, for a video or an image that is one
			// already. This object is empty after an error.
			status_t			SetTo(const BBitmap* bitmap);
			void				Unset();

			// In pixels of the video, and what is to be seen of them.
			uint32				Width() const;
			uint32				Height() const;
			// Width to height as it has to be on the screen. The pixels of a
			// video are not always square.
			float				Aspect() const;
			bool				IsOnGPU() const;

private:
	friend class BVideoView;

			class Private;
			Private*			fPrivate;
			uint32				_reserved[2];
};


} // namespace BGraphicsKit


#endif	// _VIDEO_PICTURE_H
