/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SkiaStartCheck.h"

#include <string.h>
#include <syslog.h>

#include <OS.h>

#include "SkiaGpu.h"
#include "SkiaPainter.h"
#include "StartPicture.h"

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/gpu/graphite/Image.h"

#include <r5_start_calls.h>


// A run of the card gives up after 15 seconds, and says so.
static const bigtime_t kPatience = 20000000;
// the first person; root and the servers are below it
static const uid_t kFirstPerson = 1000;


/*!	An image of Graphite's, read back into memory of the caller. */
class StartTarget : public SkiaTarget {
public:
	StartTarget(SkiaGpu* gpu, uint8* bits)
		:
		SkiaTarget(gpu),
		fBits(bits),
		fGot(false)
	{
	}

	bool Render();
	bool Got() const { return fGot; }

	virtual void* PrepareDelivery() { return this; }
	virtual void DeliveryFailed(void* /*cookie*/) {}

	virtual void Deliver(void* /*cookie*/, const BRegion& /*screenDamage*/,
		const clipping_rect& frame, const uint8* bits, uint32 bytesPerRow)
	{
		if (frame.left != 0 || frame.top != 0
			|| frame.right != kStartPictureSide - 1
			|| frame.bottom != kStartPictureSide - 1)
			return;
		for (int32 y = 0; y < kStartPictureSide; y++) {
			memcpy(fBits + y * kStartPictureSide * 4, bits + y * bytesPerRow,
				kStartPictureSide * 4);
		}
		fGot = true;
	}

private:
	uint8*		fBits;
	bool		fGot;
};


static void
fill(SkCanvas* canvas, const start_picture_rect& rect)
{
	SkPaint paint;
	paint.setAntiAlias(false);
	paint.setColor(rect.color);
	canvas->drawRect(SkRect::MakeXYWH(rect.left, rect.top, rect.width,
		rect.height), paint);
}


/*!	Under the lock. */
bool
StartTarget::Render()
{
	if (!SetSurface(kStartPictureSide, kStartPictureSide, 0, 0, NULL, 0))
		return false;

	uint8 image[kStartImageSide * kStartImageSide * 4];
	start_picture_image(image);
	SkPixmap pixmap(SkImageInfo::Make(kStartImageSide, kStartImageSide,
		kBGRA_8888_SkColorType, kPremul_SkAlphaType, nullptr), image,
		kStartImageSide * 4);
	sk_sp<SkImage> memory = SkImages::RasterFromPixmapCopy(pixmap);
	if (memory == nullptr)
		return false;
	sk_sp<SkImage> texture = SkImages::TextureFromImage(Recorder(), memory.get());
	if (texture == nullptr)
		return false;

	SkCanvas* canvas = Canvas();
	canvas->save();
	canvas->resetMatrix();
	canvas->clear(kStartPictureBack);
	for (size_t i = 0; i < B_COUNT_OF(kStartPictureRects); i++)
		fill(canvas, kStartPictureRects[i]);
	canvas->drawImage(texture, kStartImageLeft, kStartImageTop,
		SkSamplingOptions());
	fill(canvas, kStartPictureGlass);
	canvas->restore();
	AddDamage(BRect(0, 0, kStartPictureSide - 1, kStartPictureSide - 1));
	return true;
}


static start_picture_answer
render_picture(void* cookie, uint8_t* bits)
{
	SkiaGpu* gpu = (SkiaGpu*)cookie;
	StartTarget target(gpu, bits);
	if (target.Recorder() == NULL)
		return START_PICTURE_NOT_MADE;
	bool rendered = false;
	if (target.Lock()) {
		rendered = target.Render();
		target.Unlock();
	}
	if (!rendered)
		return START_PICTURE_NOT_MADE;

	gpu->AddTarget(&target);
	status_t status = gpu->Finish(kPatience);
	gpu->RemoveTarget(&target);
	// A run that failed lets its waiters go before the draw thread gives the
	// device up.
	for (int32 i = 0; i < 50 && status == B_OK && !target.Got()
			&& !gpu->Abandoned(); i++)
		snooze(20000);
	if (status == B_TIMED_OUT || gpu->Abandoned() || gpu->IsShutDown())
		return START_PICTURE_HANGS;
	return status == B_OK && target.Got()
		? START_PICTURE_RENDERED : START_PICTURE_NOT_MADE;
}


bool
start_check_card(SkiaGpu* gpu, uint32 vendor, uint32 device)
{
	// only for a card with the maker's driver, which remembers it for the next start
	if (r5_start_tell(R5_START_CHECK_BEGINS, 0, vendor, device) == 0)
		return true;
	bigtime_t start = system_time();
	int share;
	start_picture_verdict verdict = start_picture_judge(render_picture, gpu, &share);

	const char* words = "could not be made";
	uint32 news = R5_START_NOT_CHECKED;
	switch (verdict) {
		case START_CARD_RENDERS:
			words = "is right";
			news = R5_START_CARD_RENDERS;
			break;
		case START_CARD_WRONG:
			words = "IS WRONG";
			news = R5_START_WRONG_PICTURE;
			break;
		case START_CARD_HANGS:
			words = "was not finished";
			news = R5_START_CARD_HANGS;
			break;
		case START_CARD_NOT_CHECKED:
			break;
	}
	syslog(LOG_INFO, "app_server: start check: the test picture %s, %d.%d%% of the "
		"pixels are wrong, %" B_PRId64 " us\n", words, share / 10, share % 10,
		system_time() - start);
	r5_start_tell(news, 0, vendor, device);
	return verdict == START_CARD_RENDERS || verdict == START_CARD_NOT_CHECKED;
}


void
start_check_desktop(bool onCard, uint32 vendor, uint32 device, uid_t user)
{
	if (onCard)
		r5_start_tell(R5_START_DESKTOP, 1, vendor, device);
	else
		r5_start_tell(R5_START_DESKTOP, 0, 0, 0);
	if (user >= kFirstPerson)
		r5_start_tell(R5_START_PERSON, 0, 0, 0);
}
