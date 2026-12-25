/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12: SkiaOffscreen.h.
 */


#include "SkiaOffscreen.h"

#include "GPUNode.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>

#include <Bitmap.h>
#include <FindDirectory.h>
#include <OS.h>

#include <driver_settings.h>

#include <AutoDeleter.h>

#include <Autolock.h>

#include <map>

#include <GradientLinear.h>

#include "BitmapHWInterface.h"
#include "RenderingBuffer.h"
#include "DrawState.h"
#include "ServerBitmap.h"

#include "SkiaDrawingEngine.h"
#include "SkiaGpu.h"
#include "SkiaPainter.h"

#include "include/effects/SkRuntimeEffect.h"
#include "include/gpu/graphite/Surface.h"


static BLocker sTrackLock("skia offscreen");
static std::map<const ServerBitmap*, SkiaDrawingEngine*> sTracked;
static int32 sTrackedCount = 0;


/*!	6 Dec 2026 (audit 2.11): BitmapHWInterface's own conversion from
	B_RGBA32 rows into the bitmap's colour space, the one Painter's back
	buffer goes through (HWInterface::_CopyToFront()).
*/
class ConvertingInterface : public BitmapHWInterface {
public:
	ConvertingInterface(ServerBitmap* bitmap)
		:
		BitmapHWInterface(bitmap)
	{
	}

	void CopyToBitmap(const uint8* rgba, uint32 bytesPerRow, int32 left,
		int32 top, int32 right, int32 bottom) const
	{
		_CopyToFront((uint8*)rgba, bytesPerRow, left, top, right, bottom);
	}
};


/*!	6 Dec 2026 (audit 2.11): the colour spaces HWInterface::_CopyToFront()
	converts to, besides the 32-bit ones the GPU image has itself.
*/
static bool
converted_space(color_space space)
{
	switch (space) {
		case B_RGB30:
		case B_RGB24:
		case B_RGB16:
		case B_RGB15:
		case B_RGBA15:
		case B_CMAP8:
		case B_GRAY8:
			return true;
		default:
			return false;
	}
}


/*!	A GPU image whose pixels go into a ServerBitmap's memory at each read
	point. Surface pixel (0, 0) is bitmap pixel (0, 0).
	6 Dec 2026 (audit 2.11): a bitmap in another colour space (B_RGB16,
	B_CMAP8, ...) is drawn on the GPU as well, as BitmapHWInterface does
	for Painter: its bytes go up through a B_RGBA32 copy (ImportBits()),
	the drawing comes back converted into the bitmap's space.
*/
class MemoryTarget : public SkiaTarget {
public:
	MemoryTarget(SkiaGpu* gpu, ServerBitmap* bitmap, bool raster)
		:
		SkiaTarget(gpu, raster),
		fBitmap(bitmap),
		fShadow(NULL),
		fConvert(NULL)
	{
		if (bitmap != NULL && converted_space(bitmap->ColorSpace())) {
			fShadow = new(std::nothrow) BBitmap(BRect(0, 0,
				bitmap->Width() - 1, bitmap->Height() - 1),
				B_BITMAP_NO_SERVER_LINK, B_RGBA32);
			fConvert = new(std::nothrow) ConvertingInterface(bitmap);
		}
	}

	virtual ~MemoryTarget()
	{
		// #5633, 14: a raster surface wraps the bitmap's or fShadow's
		// memory, which goes with this object, before ~SkiaTarget()
		// releases it (as ~WindowTarget())
		if (IsRaster())
			ReleaseSurface();
		delete fConvert;
		delete fShadow;
	}

	bool InitCheck() const
	{
		if (fBitmap.Get() == NULL)
			return false;
		color_space space = fBitmap->ColorSpace();
		if (space == B_RGBA32 || space == B_RGB32)
			return true;
		return fShadow != NULL && fShadow->InitCheck() == B_OK
			&& fConvert != NULL && fConvert->FrontBuffer() != NULL
			&& fConvert->FrontBuffer()->InitCheck() == B_OK;
	}

	// part 6, point 2: the first drawing after a read point starts from
	// the memory, which the program may have written itself
	virtual bool UploadSource(const uint8** _bits, uint32* _bytesPerRow)
	{
		if (fBitmap.Get() == NULL)
			return false;
		if (fShadow != NULL) {
			if (fShadow->ImportBits(fBitmap->Bits(), fBitmap->BitsLength(),
					fBitmap->BytesPerRow(), 0, fBitmap->ColorSpace()) < B_OK)
				return false;
			*_bits = (const uint8*)fShadow->Bits();
			*_bytesPerRow = fShadow->BytesPerRow();
			return true;
		}
		*_bits = fBitmap->Bits();
		*_bytesPerRow = fBitmap->BytesPerRow();
		return true;
	}

	// GPU perf round 1, A14: the program's own bytes, as it writes them
	// #5587: not a bitmap in another colour space. Its conversion writes
	// the memory itself, so the rows' hashes cannot follow it; it is
	// uploaded after every read point.
	virtual bool MemorySource(const uint8** _bits, size_t* _bytesPerRow,
		int32* _rows)
	{
		if (fBitmap.Get() == NULL || fBitmap->Bits() == NULL
			|| fConvert != NULL)
			return false;
		*_bits = fBitmap->Bits();
		*_bytesPerRow = fBitmap->BytesPerRow();
		*_rows = fBitmap->Height();
		return true;
	}

	ServerBitmap* Bitmap() const { return fBitmap.Get(); }

	// 7 Dec 2026 (Skia CPU): raster draws into the bitmap's memory, or
	// into the B_RGBA32 copy of a bitmap in another colour space
	virtual bool WrapsBits() const { return IsRaster(); }

	// 7 Dec 2026 (Skia CPU): at a read point the copy goes into the
	// bitmap's colour space, as a run's delivery does
	virtual void RasterFinish()
	{
		if (fConvert == NULL || fShadow == NULL || fBitmap.Get() == NULL
			|| Width() <= 0 || Height() <= 0)
			return;
		clipping_rect frame;
		frame.left = Left();
		frame.top = Top();
		frame.right = Left() + Width() - 1;
		frame.bottom = Top() + Height() - 1;
		BRegion all;
		all.Set(frame);
		Deliver(this, all, frame, (const uint8*)fShadow->Bits(),
			fShadow->BytesPerRow());
	}

	virtual void* PrepareDelivery()
	{
		// #5587: no pointer, only the number of the image
		return (void*)(addr_t)ImageUploads();
	}

	virtual void Deliver(void* cookie, const BRegion& damage,
		const clipping_rect& frame, const uint8* bits, uint32 bytesPerRow)
	{
		ServerBitmap* bitmap = fBitmap.Get();
		if (bitmap == NULL)
			return;
		BRegion copy(damage);
		BRegion inside(BRect(Left(), Top(), Left() + bitmap->Width() - 1,
			Top() + bitmap->Height() - 1));
		copy.IntersectWith(&inside);
		if (fConvert != NULL) {
			for (int32 i = 0; i < copy.CountRects(); i++) {
				clipping_rect r = copy.RectAtInt(i);
				fConvert->CopyToBitmap(bits + (r.top - frame.top) * bytesPerRow
						+ (r.left - frame.left) * 4, bytesPerRow,
					r.left - Left(), r.top - Top(), r.right - Left(),
					r.bottom - Top());
			}
			return;
		}
		uint8* to = bitmap->Bits();
		uint32 toRow = bitmap->BytesPerRow();
		// #5587: a write of the program beside the drawing is noticed,
		// whenever it comes (MemoryRows.h)
		BAutolock _(fKnownLock);
		if ((uint32)(addr_t)cookie != fUploads)
			fKnownRows.Forget();
		std::vector<size_t> pieces;
		int32 count = copy.CountRects();
		for (int32 i = 0; i < count;) {
			// the rectangles of a BRegion with the same rows follow each
			// other; those rows are written, and looked at, once
			clipping_rect band = copy.RectAtInt(i);
			pieces.clear();
			for (; i < count; i++) {
				clipping_rect r = copy.RectAtInt(i);
				if (r.top != band.top || r.bottom != band.bottom)
					break;
				pieces.push_back((size_t)(r.left - Left()) * 4);
				pieces.push_back((size_t)(r.right - r.left + 1) * 4);
			}
			for (int32 y = band.top; y <= band.bottom; y++) {
				fKnownRows.WriteRow(to + (y - Top()) * toRow, toRow, y - Top(),
					pieces, bits + (y - frame.top) * bytesPerRow
						+ (band.left - frame.left) * 4,
					(size_t)(band.left - Left()) * 4);
			}
		}
	}

	virtual void DeliveryFailed(void* cookie)
	{
		// the image has a drawing the memory did not get
		ForgetKnown();
	}

private:
	BReference<ServerBitmap>	fBitmap;
	BBitmap*					fShadow;
	ConvertingInterface*		fConvert;
};


/* Opt-in. The first Skia warm-up on the 5625U starts in the same
 * second as the USB and Bluetooth drivers. This waits that out. The
 * default warm-up does not. */
static void
warm_up_settle()
{
	// I7 (#5335): the settings of the render node's driver
	void* settings = load_driver_settings(GPUNode::Driver());
	if (settings == NULL)
		return;
	bool settle = get_driver_boolean_parameter(settings, "gpu_draw_settle",
		false, false);
	unload_driver_settings(settings);
	if (!settle)
		return;
	const bigtime_t kSettleUs = 8000000;
	snooze(kSettleUs);
	fprintf(stderr, "app_server: gpu draw warm up settled %" B_PRId64
		" ms\n", kSettleUs / 1000);
	syslog(LOG_INFO, "app_server: gpu draw warm up settled %" B_PRId64
		" ms\n", kSettleUs / 1000);
}


static void
measure_mesa_cache(const char* path, int32& _files, uint64& _bytes)
{
	DIR* dir = opendir(path);
	if (dir == NULL)
		return;
	struct dirent* ent;
	while ((ent = readdir(dir)) != NULL) {
		if (ent->d_name[0] == '.'
			&& (ent->d_name[1] == '\0'
				|| (ent->d_name[1] == '.' && ent->d_name[2] == '\0')))
			continue;
		char child[B_PATH_NAME_LENGTH];
		snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
		struct stat st;
		if (lstat(child, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
			measure_mesa_cache(child, _files, _bytes);
		else if (S_ISREG(st.st_mode)) {
			_files++;
			_bytes += (uint64)st.st_size;
		}
	}
	closedir(dir);
}


void
skia_warm_up()
{
	// 7 Dec 2026 (Skia CPU): raster has no shaders to compile; the splash
	// only waits for the compositor's own warm-up (owner, 6 Dec)
	SkiaGpu* current = SkiaGpu::Current();
	if (current != NULL && current->OnCpu() && SkiaDrawingEngine::Raster()) {
		syslog(LOG_INFO, "app_server: gpu draw raster, no draw warm up\n");
		current->SetWarmUpDone();
		return;
	}

	warm_up_settle();

	// On Lavapipe, precompile the common Skia shaders immediately while the
	// compositor holds the pulsing boot splash (lavapipe-warmup-next), in 8
	// parts so any window draw waits for one part at most. Measure the Mesa
	// disk shader cache before and after warm-up. RADV is unchanged.
	SkiaGpu* gpu = SkiaGpu::Current();
	bool onCpu = gpu != NULL && gpu->OnCpu();
	// X1 boot i7 (14 Dec 2026): a GPU other than AMD without a pipeline
	// cache on disk (SkiaGpu::ColdStart()) warms up in parts too, so a
	// window draw waits for one part at most (its compiles run on the draw
	// thread, or on the executor's threads
	// with gpu_draw_parallel_compile)
	bool inParts = onCpu || (gpu != NULL && gpu->ColdStart());
	// X1 boot i7d (14 Dec 2026): on such a first start the warm-up begins
	// after the first desktop frame, so the welcome screen and Sign in
	// compile their own pipelines first and the splash does not wait for
	// it (on ANV it held the splash 28.9 s). Lavapipe keeps warming up
	// under the splash. At most kDesktopWait; then it starts anyway.
	if (!onCpu && gpu != NULL && gpu->ColdStart()) {
		const bigtime_t kDesktopWait = 60000000;
		bigtime_t waitStart = system_time();
		while (!SkiaGpu::DesktopShown() && !gpu->IsShutDown()
			&& system_time() - waitStart < kDesktopWait) {
			snooze(50000);
		}
		syslog(LOG_INFO, "app_server: gpu draw warm up starts after %s, "
			"%" B_PRId64 " ms\n", SkiaGpu::DesktopShown()
				? "the first desktop frame" : "the wait for it",
			(system_time() - waitStart) / 1000);
	}
	char mesaCacheDir[B_PATH_NAME_LENGTH];
	mesaCacheDir[0] = '\0';
	int32 cacheFilesBefore = 0;
	uint64 cacheBytesBefore = 0;
	// Walking the shader-cache directory is a census for the log. It is not
	// part of drawing. Do it only when Skia debugging is on, so a large
	// cache does not delay the first frame.
	if (onCpu && SkiaGpu::Debug()) {
		if (find_directory(B_SYSTEM_CACHE_DIRECTORY, -1, false, mesaCacheDir,
				sizeof(mesaCacheDir)) == B_OK) {
			strlcat(mesaCacheDir, "/app_server/mesa", sizeof(mesaCacheDir));
			measure_mesa_cache(mesaCacheDir, cacheFilesBefore,
				cacheBytesBefore);
		}
	}

	bigtime_t start = system_time();
	int64 profBefore[SkiaGpu::kProfileCount];
	if (inParts && SkiaGpu::Debug())
		SkiaGpu::PeekProfile(profBefore);
	BReference<UtilityBitmap> bitmap(new(std::nothrow) UtilityBitmap(
		BRect(0, 0, 63, 63), B_RGBA32, 0), true);
	if (bitmap == NULL) {
		if (gpu != NULL)
			gpu->SetWarmUpDone();
		return;
	}
	BitmapHWInterface lock(bitmap);
	lock.Initialize();
	ObjectDeleter<DrawingEngine> engine(skia_offscreen_engine(&lock, bitmap,
		IntRect(0, 0, 63, 63)));
	if (!engine.IsSet()) {
		if (gpu != NULL)
			gpu->SetWarmUpDone();
		return;
	}
	BReference<UtilityBitmap> image(new(std::nothrow) UtilityBitmap(
		BRect(0, 0, 7, 7), B_RGBA32, 0), true);
	BRegion clip(BRect(0, 0, 63, 63));
	DrawState state;
	BGradientLinear gradient(BPoint(0, 0), BPoint(0, 63));
	gradient.AddColor((rgb_color){ 255, 0, 0, 255 }, 0);
	gradient.AddColor((rgb_color){ 0, 0, 255, 128 }, 255);
	static const drawing_mode kModes[] = { B_OP_COPY, B_OP_OVER, B_OP_ALPHA,
		B_OP_ALPHA };
	// M13 step 4: the first Finish() status that is not B_OK
	status_t finishStatus = B_OK;
	const bigtime_t kPartTimeout = 30000000;
	int32 parts = 0;
	bigtime_t longestPart = 0;
	bigtime_t partMs[8] = {};
	// On Lavapipe, Pass 1 (SetOpaque(false)) compiled 0 new pipelines in
	// measurement (1 ms per part cold and warm), while Pass 0 omitted opaque
	// alpha=255 solid fills (setColor fast path). Skip Pass 1 on Lavapipe and
	// keep 4 Finish() calls in Pass 0 so no single cold-boot part exceeds
	// kPartTimeout (30 s); within each part, PipelineExecutor compiles the
	// pipelines in parallel across CPU cores. RADV keeps the original 2-pass
	// loop unchanged.
	int passLimit = onCpu ? 1 : 2;
	for (int pass = 0; pass < passLimit; pass++) {
		// pass 0: an opaque image (Skia's own blending), 1: not opaque
		static_cast<SkiaDrawingEngine*>(engine.Get())->SetOpaque(pass == 0);
		for (int m = 0; m < 4; m++) {
			engine->SetDrawState(&state);
			engine->ConstrainClippingRegion(&clip);
			engine->SetDrawingMode(kModes[m]);
			engine->SetBlendingMode(B_PIXEL_ALPHA,
				m == 3 ? B_ALPHA_COMPOSITE : B_ALPHA_OVERLAY);
			if (onCpu && m == 0) {
				// Warm up opaque alpha=255 setColor paths used by desktop UI
				engine->SetHighColor((rgb_color){ 20, 40, 60, 255 });
				engine->FillRect(BRect(2, 2, 30, 30));
				engine->DrawRoundRect(BRect(4, 4, 50, 40), 6, 6, true);
				engine->StrokeLine(BPoint(1, 1), BPoint(60, 50));
				engine->DrawString("Aa", 2, BPoint(4, 40));
			}
			engine->SetHighColor((rgb_color){ 20, 40, 60, 160 });
			engine->FillRect(BRect(2, 2, 30, 30));
			engine->DrawEllipse(BRect(3, 3, 40, 30), true);
			engine->DrawEllipse(BRect(3, 3, 40, 30), false);
			engine->DrawRoundRect(BRect(4, 4, 50, 40), 6, 6, true);
			engine->StrokeLine(BPoint(1, 1), BPoint(60, 50));
			BPoint points[3] = { BPoint(2, 60), BPoint(30, 2), BPoint(60, 60) };
			engine->DrawPolygon(points, 3, BRect(2, 2, 60, 60), true, true);
			engine->DrawString("Aa", 2, BPoint(4, 40));
			engine->FillRect(BRect(0, 0, 63, 63), gradient);
			// GPU perf round 1, A13: a gradient in an antialiased shape is
			// another pipeline than in a rectangle (decorator tabs, buttons,
			// the Deskbar); every gradient type is the same shader
			engine->DrawEllipse(BRect(3, 3, 40, 30), true, gradient);
			engine->DrawRoundRect(BRect(4, 4, 50, 40), 6, 6, true, gradient);
			if (image != NULL) {
				engine->DrawBitmap(image, image->Bounds(), BRect(8, 8, 15, 15));
				engine->DrawBitmap(image, image->Bounds(), BRect(8, 8, 31, 31),
					B_FILTER_BITMAP_BILINEAR);
			}
			if (m == 3) {
				// 14 Dec 2026 (performance audit P1): the R5 shader comes in
				// four sizes; the draws above use the fill and bitmap ones,
				// this one the shader with the compOps. Subpixel text has a
				// small one of its own, made when such text is first drawn.
				engine->SetBlendingMode(B_PIXEL_ALPHA,
					B_ALPHA_COMPOSITE_SOURCE_IN);
				engine->FillRect(BRect(2, 2, 30, 30));
			}
			if (inParts) {
				bigtime_t partStart = system_time();
				status_t status = static_cast<SkiaDrawingEngine*>(
					engine.Get())->Finish(kPartTimeout);
				bigtime_t elapsed = system_time() - partStart;
				if (parts < 8)
					partMs[parts] = elapsed / 1000;
				longestPart = max_c(longestPart, elapsed);
				parts++;
				if (status != B_OK && finishStatus == B_OK)
					finishStatus = status;
			}
		}
		status_t status = skia_offscreen_finish(engine.Get());
		if (status != B_OK && finishStatus == B_OK)
			finishStatus = status;
	}
	if (gpu != NULL)
		gpu->SetWarmUpDone();
	// as Compositor.cpp's log_line(): stderr and the syslog
	bigtime_t took = (system_time() - start) / 1000;
	fprintf(stderr, "app_server: gpu draw warm up %" B_PRId64 " ms\n", took);
	syslog(LOG_INFO, "app_server: gpu draw warm up %" B_PRId64 " ms\n", took);
	if (inParts) {
		int32 cacheFilesAfter = 0;
		uint64 cacheBytesAfter = 0;
		if (mesaCacheDir[0] != '\0' && SkiaGpu::Debug())
			measure_mesa_cache(mesaCacheDir, cacheFilesAfter, cacheBytesAfter);
		// "warm-up", so the checks that read the line above skip this one
		fprintf(stderr, "app_server: gpu draw warm-up parts %" B_PRId32
			", longest %" B_PRId64 " ms (%" B_PRId64 " %" B_PRId64 " %" B_PRId64
			" %" B_PRId64 " | %" B_PRId64 " %" B_PRId64 " %" B_PRId64
			" %" B_PRId64 ")\n", parts, longestPart / 1000,
			partMs[0], partMs[1], partMs[2], partMs[3],
			partMs[4], partMs[5], partMs[6], partMs[7]);
		syslog(LOG_INFO, "app_server: gpu draw warm-up parts %" B_PRId32
			", longest %" B_PRId64 " ms (%" B_PRId64 " %" B_PRId64 " %" B_PRId64
			" %" B_PRId64 " | %" B_PRId64 " %" B_PRId64 " %" B_PRId64
			" %" B_PRId64 ")\n", parts, longestPart / 1000,
			partMs[0], partMs[1], partMs[2], partMs[3],
			partMs[4], partMs[5], partMs[6], partMs[7]);
		if (onCpu) {
			fprintf(stderr, "app_server: lavapipe mesa cache before %" B_PRId32
				" files (%" B_PRIu64 " KB) after %" B_PRId32 " files (%"
				B_PRIu64 " KB)\n", cacheFilesBefore, cacheBytesBefore / 1024,
				cacheFilesAfter, cacheBytesAfter / 1024);
			syslog(LOG_INFO, "app_server: lavapipe mesa cache before %"
				B_PRId32 " files (%" B_PRIu64 " KB) after %" B_PRId32
				" files (%" B_PRIu64 " KB)\n", cacheFilesBefore,
				cacheBytesBefore / 1024, cacheFilesAfter,
				cacheBytesAfter / 1024);
		}
		if (SkiaGpu::Debug()) {
			int64 profAfter[SkiaGpu::kProfileCount];
			SkiaGpu::PeekProfile(profAfter);
			int64 dPipes = profAfter[SkiaGpu::kCountPipelines]
				- profBefore[SkiaGpu::kCountPipelines];
			int64 dPipeMs = (profAfter[SkiaGpu::kTimePipelines]
				- profBefore[SkiaGpu::kTimePipelines]) / 1000;
			int64 dShad = profAfter[SkiaGpu::kCountShaders]
				- profBefore[SkiaGpu::kCountShaders];
			int64 dShadMs = (profAfter[SkiaGpu::kTimeShaders]
				- profBefore[SkiaGpu::kTimeShaders]) / 1000;
			int64 dSnapMs = (profAfter[SkiaGpu::kTimeSnap]
				- profBefore[SkiaGpu::kTimeSnap]) / 1000;
			int64 dFenceMs = (profAfter[SkiaGpu::kTimeFenceWait]
				- profBefore[SkiaGpu::kTimeFenceWait]) / 1000;
			fprintf(stderr, "app_server: gpu draw warm-up detail"
				" pipelines %" B_PRId64 " (%" B_PRId64 " ms)"
				" shaders %" B_PRId64 " (%" B_PRId64 " ms)"
				" snap %" B_PRId64 " ms fence_wait %" B_PRId64 " ms\n",
				dPipes, dPipeMs, dShad, dShadMs, dSnapMs, dFenceMs);
			syslog(LOG_INFO, "app_server: gpu draw warm-up detail"
				" pipelines %" B_PRId64 " (%" B_PRId64 " ms)"
				" shaders %" B_PRId64 " (%" B_PRId64 " ms)"
				" snap %" B_PRId64 " ms fence_wait %" B_PRId64 " ms\n",
				dPipes, dPipeMs, dShad, dShadMs, dSnapMs, dFenceMs);
		}
	}
	if (finishStatus != B_OK) {
		// M13 step 4: a timeout is late, not failed (M11 decision 14)
		fprintf(stderr, "app_server: gpu draw warm up status %s\n",
			strerror(finishStatus));
		syslog(LOG_INFO, "app_server: gpu draw warm up status %s\n",
			strerror(finishStatus));
	}
}


bool
skia_gpu_drawing()
{
	SkiaGpu* gpu = SkiaGpu::Current();
	return gpu != NULL && !gpu->IsShutDown();
}


static SkiaDrawingEngine*
make_offscreen_engine(HWInterface* lockInterface, ServerBitmap* bitmap,
	const IntRect& origin, bool track, bool onCpu)
{
	SkiaGpu* gpu = SkiaGpu::Current();
	if (gpu == NULL || gpu->IsShutDown() || bitmap == NULL
		|| !bitmap->IsValid())
		return NULL;
	// 32-bit memory, or (6 Dec 2026, audit 2.11) a colour space
	// BitmapHWInterface converts for Painter's back buffer, converted the
	// same way; any other has no conversion in Painter either
	if (bitmap->ColorSpace() != B_RGBA32 && bitmap->ColorSpace() != B_RGB32
		&& !converted_space(bitmap->ColorSpace()))
		return NULL;
	// 7 Dec 2026 (Skia CPU); a bitmap larger than the device's images
	// (audit A3-1, A2-3) draws with Skia raster as well, not Painter.
	// 7 Dec 2026 (audit 1.15): so does a bitmap in a converted colour
	// space on the GPU, whose pixels are its converted memory: a window
	// that draws it reads that memory without waiting for a GPU run.
	bool raster = onCpu || (gpu->OnCpu() && SkiaDrawingEngine::Raster())
		|| !SkiaGpu::ImageFits(bitmap->Width(), bitmap->Height())
		|| converted_space(bitmap->ColorSpace());
	MemoryTarget* target = new(std::nothrow) MemoryTarget(gpu, bitmap,
		raster);
	if (target == NULL)
		return NULL;
	if (!target->InitCheck()) {
		delete target;
		return NULL;
	}
	const uint8* initialBits = bitmap->Bits();
	uint32 initialBytesPerRow = bitmap->BytesPerRow();
	if (!target->UploadSource(&initialBits, &initialBytesPerRow)) {
		delete target;
		return NULL;
	}
	SkiaDrawingEngine* engine = new(std::nothrow) SkiaDrawingEngine(
		lockInterface, target);
	if (engine == NULL) {
		delete target;
		return NULL;
	}
	if (!engine->AttachSurface(bitmap->Width(), bitmap->Height(),
			origin.left, origin.top, initialBits, initialBytesPerRow)) {
		delete engine;
		return NULL;
	}
	engine->SetPixelBitmap(bitmap);
	if (track) {
		BAutolock _(sTrackLock);
		sTracked[bitmap] = engine;
		atomic_set(&sTrackedCount, (int32)sTracked.size());
		engine->SetTrackedBitmap(bitmap);
	}
	return engine;
}


DrawingEngine*
skia_offscreen_engine(HWInterface* lockInterface, ServerBitmap* bitmap,
	const IntRect& origin, bool track)
{
	return make_offscreen_engine(lockInterface, bitmap, origin, track, false);
}


DrawingEngine*
skia_screen_engine(HWInterface* lockInterface, ServerBitmap* bitmap,
	const IntRect& origin, const r5_scale_map& map)
{
	SkiaDrawingEngine* engine = make_offscreen_engine(lockInterface, bitmap,
		origin, false, true);
	if (engine != NULL) {
		engine->SetOpaque(true);
		engine->SetMap(map);
	}
	return engine;
}


void
skia_offscreen_set_map(DrawingEngine* _engine, const r5_scale_map& map)
{
	SkiaDrawingEngine* engine = dynamic_cast<SkiaDrawingEngine*>(_engine);
	if (engine != NULL)
		engine->SetMap(map);
}


void
skia_offscreen_untrack(const ServerBitmap* bitmap)
{
	BAutolock _(sTrackLock);
	sTracked.erase(bitmap);
	atomic_set(&sTrackedCount, (int32)sTracked.size());
}


void
skia_offscreen_sync(const ServerBitmap* bitmap)
{
	// Fast path: when no offscreen GPU bitmaps are tracked, avoid taking
	// sTrackLock on every DrawBitmap().
	if (atomic_get(&sTrackedCount) == 0)
		return;
	// 7 Dec 2026 (audit 1.15): never a wait for the GPU here, since the
	// caller holds its window's lock. A window that draws on the GPU reads
	// the bitmap's GPU image itself (skia_offscreen_lock_source()); any
	// other reads the memory as the last run left it, which AS_SYNC (the
	// program's Sync(), outside the window locks) brings up to date. A
	// bitmap drawn with Skia raster is in memory at once.
	BAutolock _(sTrackLock);
	auto found = sTracked.find(bitmap);
	if (found == sTracked.end() || !found->second->OnGpu()
		|| !found->second->IsRaster())
		return;
	// 7 Dec 2026 (Skia CPU): a converted bitmap gets its pixels, and the
	// next drawing starts from its memory
	SkiaTarget* target = found->second->Target();
	status_t status = found->second->Finish();
	if (target->Lock()) {
		target->SetUploadPending(status == B_OK);
		target->Unlock();
	}
}


/*!	7 Dec 2026 (audit 1.15): what DrawBitmap() makes in memory of a B_RGB32
	bitmap it does not draw as it is (ImportBits() into B_RGBA32, then
	_TransparentMagicToAlpha()), made on the GPU from an offscreen window's
	image: alpha 255, and 0 on B_TRANSPARENT_MAGIC_RGBA32 unless opaque.
*/
sk_sp<SkImage>
skia_convert_source_image(SkiaTarget* target, sk_sp<SkImage> image,
	bool opaque)
{
	static sk_sp<SkRuntimeEffect> sEffect = SkRuntimeEffect::MakeForShader(
		SkString(
			"uniform shader image;\n"
			"uniform int opaque;\n"
			"half4 main(float2 p) {\n"
			"  half4 c = image.eval(p);\n"
			"  half3 d = abs(c.rgb - half3(116.0, 116.0, 119.0) / 255.0);\n"
			"  bool magic = max(max(d.r, d.g), d.b) < 0.5 / 255.0\n"
			"    && abs(c.a - 119.0 / 255.0) < 0.5 / 255.0;\n"
			"  return half4(c.rgb, opaque == 0 && magic ? 0.0 : 1.0);\n"
			"}\n")).effect;
	if (sEffect == nullptr || target->Recorder() == NULL)
		return nullptr;
	int32 width = image->width();
	int32 height = image->height();
	sk_sp<SkSurface> surface = SkSurfaces::RenderTarget(target->Recorder(),
		SkImageInfo::Make(width, height, kBGRA_8888_SkColorType,
			kPremul_SkAlphaType, nullptr));
	if (surface == nullptr)
		return nullptr;
	SkRuntimeShaderBuilder builder(sEffect);
	builder.child("image") = image->makeShader(SkSamplingOptions());
	builder.uniform("opaque") = opaque ? 1 : 0;
	SkPaint paint;
	paint.setBlendMode(SkBlendMode::kSrc);
	paint.setShader(builder.makeShader());
	surface->getCanvas()->drawPaint(paint);
	// a new GPU image until its run, like an uploaded texture
	target->AddPendingBytes(width, height);
	return SkSurfaces::AsImage(surface);
}



SkiaTarget*
skia_offscreen_lock_source(const ServerBitmap* bitmap, SkiaTarget* reader)
{
	if (atomic_get(&sTrackedCount) == 0 || reader == NULL
		|| reader->IsRaster() || reader->Gpu() == NULL)
		return NULL;
	// Neither lock is waited for: the caller holds reader's lock, and a
	// thread in skia_offscreen_sync() holds the track lock while it waits
	// for a target's lock. Busy means the memory, as before the GPU.
	if (sTrackLock.LockWithTimeout(0) != B_OK)
		return NULL;
	SkiaTarget* source = NULL;
	auto found = sTracked.find(bitmap);
	if (found != sTracked.end() && found->second->OnGpu()
		&& !found->second->IsRaster()) {
		source = found->second->Target();
		if (source == reader || source->Gpu() != reader->Gpu()
			|| !source->TryLock())
			source = NULL;
	}
	// the engine's destructor locks the target after it untracked it, so
	// the target stays while it is locked here
	sTrackLock.Unlock();
	if (source == NULL)
		return NULL;
	SkSurface* surface = source->Surface();
	if (surface == NULL || source->IsRaster()
		|| surface->width() != bitmap->Width()
		|| surface->height() != bitmap->Height()) {
		source->Unlock();
		return NULL;
	}
	// the program may have written the memory after a read point
	source->UploadIfPending();
	// its drawing goes into the next run, before reader's (RunWork)
	source->MarkDrawn();
	reader->SetReadsTargets();
	return source;
}


status_t
skia_offscreen_finish(DrawingEngine* _engine)
{
	SkiaDrawingEngine* engine = dynamic_cast<SkiaDrawingEngine*>(_engine);
	if (engine == NULL || !engine->OnGpu())
		return B_OK;
	// what was drawn is copied out (each drawing call added its damage);
	// afterwards the next drawing starts from the memory again (point 2)
	SkiaTarget* target = engine->Target();
	// GPU perf round 1, A14: unless the memory is still the image then
	status_t status = engine->Finish();
	if (status == B_OK && target->Lock()) {
		target->SetUploadPending(true);
		target->Unlock();
	}
	return status;
}


status_t
skia_offscreen_upload(DrawingEngine* _engine)
{
	SkiaDrawingEngine* engine = dynamic_cast<SkiaDrawingEngine*>(_engine);
	if (engine == NULL || !engine->OnGpu())
		return B_OK;
	MemoryTarget* target = dynamic_cast<MemoryTarget*>(engine->Target());
	if (target == NULL || target->Bitmap() == NULL)
		return B_BAD_VALUE;
	if (!target->Lock())
		return B_ERROR;
	// 7 Dec 2026: through UploadSource(), so a bitmap in another colour
	// space (audit 2.11) goes up as its B_RGBA32 copy, not as raw bytes
	const uint8* bits;
	uint32 bytesPerRow;
	status_t status = target->UploadSource(&bits, &bytesPerRow)
		&& target->Upload(bits, bytesPerRow) ? B_OK : B_ERROR;
	target->Unlock();
	return status;
}
