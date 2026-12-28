/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * MediaPlayer's ProxyVideoSupplier: it gives each frame as pixels or as a
 * picture of the graphics card, and the view may change its mind at any frame.
 * scripts/test-media-encoder.sh runs this.
 */
#include "GraphicsHostKit.h"
#include "MediaHostKit.h"

#include "ProxyVideoSupplier.h"
#include "VideoPicture.h"
#include "VideoPicturePrivate.h"
#include "VideoTrackSupplier.h"

#include <stdio.h>

#include <string>


using BGraphicsKit::BVideoPicture;

static const int64 kFrames = 40;
static const int64 kKeyFrames = 8;
static int sFailures = 0;


static void
check(bool condition, const std::string& what)
{
	if (condition)
		return;
	printf("FAIL %s\n", what.c_str());
	sFailures++;
}


/*!	Each frame has its number as pixels. Seeking goes to a key frame. */
class Track : public VideoTrackSupplier {
public:
	virtual	const media_format&	Format() const { return fFormat; }
	virtual	status_t			GetEncodedFormat(media_format* format) const
									{ return B_ERROR; }
	virtual	status_t			GetCodecInfo(media_codec_info* info) const
									{ return B_ERROR; }
	virtual	status_t			FindKeyFrameForFrame(int64* frame)
									{ return B_OK; }
	virtual	status_t			SeekToTime(bigtime_t* time)
									{ return B_ERROR; }
	virtual	bigtime_t			Position() const { return 0; }
	virtual	bigtime_t			Duration() const { return 0; }
	virtual	int64				CurrentFrame() const { return next; }
	virtual	int32				TrackIndex() const { return 0; }

	virtual	status_t			SeekToFrame(int64* frame)
								{
									*frame -= *frame % kKeyFrames;
									next = *frame;
									seeks++;
									return B_OK;
								}

	virtual	status_t			ReadFrame(void* buffer, bigtime_t* time,
									const media_raw_video_format& format,
									bool& wasCached)
								{
									if (next >= kFrames)
										return B_LAST_BUFFER_ERROR;
									*(uint32*)buffer = next++;
									reads++;
									return B_OK;
								}

	virtual	status_t			ReadPicture(BVideoPicture& picture,
									bigtime_t* time)
								{
									if (!hasPictures)
										return B_NOT_SUPPORTED;
									if (next >= kFrames)
										return B_LAST_BUFFER_ERROR;
									BBitmap bitmap(BRect(0, 0, 0, 0), B_RGB32);
									*(uint32*)bitmap.Bits() = next++;
									reads++;
									return picture.SetTo(&bitmap);
								}

			int64				next = 0;
			int					seeks = 0;
			int					reads = 0;
			bool				hasPictures = true;

private:
			media_format		fFormat = {};
};


/*!	What the producer does for one frame. Returns the number that the view gets,
	-1 for "the same as before", or -2 for an error.
*/
static int64
fill(ProxyVideoSupplier& proxy, int64 frame, bool wantsPicture, bool force,
	bool* _isPicture = NULL)
{
	uint32 pixel = 12345;
	media_raw_video_format format = {};
	BVideoPicture picture;
	bool wasCached = false;
	status_t status = B_NOT_SUPPORTED;
	if (wantsPicture)
		status = proxy.FillPicture(frame, picture, force, wasCached);
	const bool isPicture = status == B_OK;
	if (status == B_NOT_SUPPORTED)
		status = proxy.FillBuffer(frame, &pixel, format, force, wasCached);
	if (_isPicture != NULL)
		*_isPicture = isPicture;
	if (status != B_OK)
		return -2;
	if (wasCached)
		return -1;
	if (isPicture) {
		check(picture.InitCheck() == B_OK, "an empty picture");
		return *(const uint32*)picture.fPrivate->picture.planes[0].data;
	}
	return pixel;
}


int
main()
{
	{
		// Without seeking, however often the view changes its mind.
		Track track;
		ProxyVideoSupplier proxy;
		check(fill(proxy, 0, true, false) == -2, "no track");
		proxy.SetSupplier(&track);
		for (int64 i = 0; i < kFrames; i++) {
			bool isPicture;
			const bool wanted = i % 7 > 2;
			check(fill(proxy, i, wanted, false, &isPicture) == i && isPicture == wanted,
				"frame " + std::to_string(i));
		}
		check(track.seeks == 0 && track.reads == kFrames, "it seeks while it plays");
		check(fill(proxy, kFrames, true, false) == -2, "a picture after the end");
	}

	for (bool first : {false, true}) {
		// The film stands still, and the view asks for the other kind.
		Track track;
		ProxyVideoSupplier proxy;
		proxy.SetSupplier(&track);
		for (int64 i = 0; i <= 15; i++)
			fill(proxy, i, first, false);
		check(fill(proxy, 15, first, true) == -1 && track.seeks == 0,
			"the same frame again is read again");
		bool isPicture;
		proxy.DeleteCaches();
		check(fill(proxy, 15, !first, true, &isPicture) == 15 && isPicture == !first,
			"the same frame as the other kind");
		check(track.seeks == 1 && track.next == 16, "that needs one seek");
		check(fill(proxy, 15, !first, true) == -1, "and is known then");
		// a new device, the same kind
		proxy.DeleteCaches();
		check(fill(proxy, 15, !first, true) == 15 && track.seeks == 2, "after a lost device");
		check(fill(proxy, 16, !first, false) == 16 && track.seeks == 2, "the next frame");
	}

	{
		// A jump. 5 frames to catch up is the most, unless it has to.
		Track track;
		ProxyVideoSupplier proxy;
		proxy.SetSupplier(&track);
		check(fill(proxy, 21, true, false) == 21, "a jump to 21");
		check(fill(proxy, 14, true, false) == -2, "6 frames to catch up");
		check(fill(proxy, 14, true, true) == 14, "6 frames, but it has to");
	}

	{
		// A track without pictures: it is asked once, and nothing is lost.
		Track track;
		track.hasPictures = false;
		ProxyVideoSupplier proxy;
		proxy.SetSupplier(&track);
		bool isPicture;
		for (int64 i = 0; i < 10; i++) {
			check(fill(proxy, i, true, false, &isPicture) == i && !isPicture,
				"no pictures, frame " + std::to_string(i));
		}
		check(fill(proxy, 9, true, true) == -1, "no pictures, the same frame");
		check(track.seeks == 0 && track.reads == 10, "no pictures, it seeks");

		Track other;
		proxy.SetSupplier(&other);
		check(fill(proxy, 0, true, false, &isPicture) == 0 && isPicture,
			"the next film has pictures");
	}

	printf("%s\n", sFailures == 0 ? "video supplier: ok" : "video supplier: failed");
	return sFailures == 0 ? 0 : 1;
}
