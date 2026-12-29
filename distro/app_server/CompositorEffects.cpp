/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Compositor window effects: blurred shadows, frosted glass, resize outline,
 * and anti-aliased round corners.
 */


#include "CompositorPrivate.h"

#include "GPUNode.h"


/*!	GPU perf round 1, A7: gpu_shadow_analytic, read once. A window whose
	footprint is at most four rectangles gets its shadow from the shader
	(mode 7) instead of a mask blurred on the CPU.
*/
static bool
shadow_analytic()
{
	static int32 sAnalytic = -1;
	int32 value = atomic_get(&sAnalytic);
	if (value < 0) {
		value = GPUNode::NamedTrue("gpu_shadow_analytic") ? 1 : 0;
		if (atomic_test_and_set(&sAnalytic, value, -1) < 0 && value == 1)
			log_line("compose shadow analytic (setting)");
	}
	return value == 1;
}


/*!	GPU perf round 1, A4: gpu_glass_images, read once. The blur's levels
	are dispatched for all glass rectangles of a window at once, one
	barrier per level; on hardware the levels are images the sampler
	filters, and the kept blur is in the GPU's own memory.
*/
static bool
glass_images()
{
	static int32 sImages = -1;
	int32 value = atomic_get(&sImages);
	if (value < 0) {
		value = GPUNode::NamedTrue("gpu_glass_images") ? 1 : 0;
		if (atomic_test_and_set(&sImages, value, -1) < 0 && value == 1)
			log_line("compose glass images (setting)");
	}
	return value == 1;
}


/*!	GPU perf round 1: reads the switches of A7 and A4 at start, so their
	"(setting)" lines are in the log even when no window needs them.
*/
void
compositor_read_effect_switches()
{
	shadow_analytic();
	glass_images();
}


// A4, gpu_debug: glass rectangles blurred per 10 s, in how many batches,
// with how many barriers, and how many of them through images
static int32 sBlurRects = 0;
static int32 sBlurBatches = 0;
static int32 sBlurBarriers = 0;
static int32 sBlurImageBatches = 0;


// A7, gpu_debug: shadows recorded per 10 s, computed and from a mask; masks
// blurred, stretched in place, into the spare, and into a new buffer
static int32 sShadowAnalytic = 0;
static int32 sShadowMask = 0;
static int32 sMaskBlurred = 0;
static int32 sMaskStretchInPlace = 0;
static int32 sMaskStretchSpare = 0;
static int32 sMaskStretchNew = 0;
static bigtime_t sShadowReport = 0;


//	#pragma mark - effects (M11 step 4, decision 16)


//!	One box blur of radius \a radius along rows or columns, zero outside.
static void
box_blur(uint8* bits, int32 width, int32 height, int32 radius, bool rows,
	uint8* line)
{
	if (width <= 0 || height <= 0 || radius <= 0)
		return;
	int32 divisor = 2 * radius + 1;
	// Fixed-point reciprocal: exact for all sum in [0, 255 * divisor] when
	// divisor <= 64 (avoids hardware integer division on every pixel).
	bool useRecip = divisor <= 64;
	uint32 recip = useRecip
		? ((1u << 20) + (uint32)divisor - 1) / (uint32)divisor : 0;

	if (rows) {
		for (int32 y = 0; y < height; y++) {
			uint8* start = bits + (size_t)y * width;
			memcpy(line, start, width);
			int32 sum = 0;
			int32 initEnd = min_c(radius + 1, width);
			for (int32 i = 0; i < initEnd; i++)
				sum += line[i];
			int32 midStart = min_c(radius + 1, width);
			int32 midEnd = max_c(midStart, width - radius - 1);
			for (int32 i = 0; i < midStart; i++) {
				start[i] = useRecip ? (uint8)(((uint32)sum * recip) >> 20)
					: (uint8)(sum / divisor);
				int32 add = i + radius + 1;
				if (add < width)
					sum += line[add];
			}
			for (int32 i = midStart; i < midEnd; i++) {
				start[i] = useRecip ? (uint8)(((uint32)sum * recip) >> 20)
					: (uint8)(sum / divisor);
				sum += line[i + radius + 1] - line[i - radius];
			}
			for (int32 i = midEnd; i < width; i++) {
				start[i] = useRecip ? (uint8)(((uint32)sum * recip) >> 20)
					: (uint8)(sum / divisor);
				int32 add = i + radius + 1;
				int32 drop = i - radius;
				if (add < width)
					sum += line[add];
				if (drop >= 0)
					sum -= line[drop];
			}
		}
		return;
	}

	// Vertical pass: process 8 columns at a time in row-major order so memory
	// accesses stay cache-friendly and auto-vectorize cleanly under -O3.
	uint8* colBuf = line; // caller allocates at least max(width, height) bytes
	int32 x = 0;
	if (useRecip && height > 2 * radius + 1) {
		for (; x + 8 <= width; x += 8) {
			uint32 sum[8] = {};
			for (int32 y = 0; y <= radius; y++) {
				const uint8* row = bits + (size_t)y * width + x;
				for (int c = 0; c < 8; c++)
					sum[c] += row[c];
			}
			// Keep a rolling window of original values for rows [y - radius..y]
			// so in-place writes do not clobber unread inputs.
			int32 winSize = radius + 1;
			uint8 ring[64][8];
			if (winSize <= 64) {
				for (int32 y = 0; y < height; y++) {
					uint8* dst = bits + (size_t)y * width + x;
					int32 slot = y % winSize;
					uint8 oldDrop[8] = {};
					if (y >= radius) {
						int32 dropSlot = (y - radius) % winSize;
						memcpy(oldDrop, ring[dropSlot], 8);
					}
					memcpy(ring[slot], dst, 8);
					for (int c = 0; c < 8; c++)
						dst[c] = (uint8)((sum[c] * recip) >> 20);
					int32 addY = y + radius + 1;
					if (addY < height) {
						const uint8* addRow = bits + (size_t)addY * width + x;
						for (int c = 0; c < 8; c++)
							sum[c] += addRow[c];
					}
					if (y >= radius) {
						for (int c = 0; c < 8; c++)
							sum[c] -= oldDrop[c];
					}
				}
				continue;
			}
			break;
		}
	}
	for (; x < width; x++) {
		uint8* start = bits + x;
		for (int32 i = 0; i < height; i++)
			colBuf[i] = start[(size_t)i * width];
		int32 sum = 0;
		for (int32 i = 0; i <= radius && i < height; i++)
			sum += colBuf[i];
		for (int32 i = 0; i < height; i++) {
			start[(size_t)i * width] = useRecip
				? (uint8)(((uint32)sum * recip) >> 20)
				: (uint8)(sum / divisor);
			int32 add = i + radius + 1;
			int32 drop = i - radius;
			if (add < height)
				sum += colBuf[add];
			if (drop >= 0)
				sum -= colBuf[drop];
		}
	}
}


/*!	The shadow mask of a layer's window: its footprint, blurred three
	times along the rows and three times along the columns. Made again only
	when the footprint, the focus or the step changes (decision 16).
*/
bool
Compositor::_EnsureShadowMask(Layer* layer)
{
	Entry* entry = layer->entry.Get();
	int32 strength = fStrength;
	BRegion local(layer->Whole());
	local.OffsetBy(-layer->left, -layer->top);
	bool same = entry->mask.IsSet() && entry->mask->Generation() == fGeneration
		&& entry->maskSmall == layer->shadowSmall
		&& entry->maskStrength == strength
		&& entry->maskReach == window_shadow_for(strength,
			layer->shadowSmall, layer->scale).reach;
	bool changed = !same || !(entry->maskShape == local);
	// M13 step 4: a footprint that changes again within kShadowSettle of its
	// last change (a resize) gets the mask before it, stretched; it is
	// blurred again once the footprint stayed the same that long.
	bigtime_t now = system_time();
	if (same && !changed) {
		if (!entry->maskStretched || now - entry->maskChanged < kShadowSettle)
			return true;
	} else if (same && now - entry->maskChanged < kShadowSettle
		&& _StretchShadowMask(layer, local)) {
		entry->maskChanged = now;
		return true;
	}

	window_shadow_geometry shadow = window_shadow_for(strength,
		layer->shadowSmall, layer->scale);
	clipping_rect frame = local.FrameInt();
	int32 width = frame.right + 1 + 2 * shadow.reach;
	int32 height = frame.bottom + 1 + 2 * shadow.reach;
	uint64 bytes = (uint64)width * height;
	// 6 Dec 2026 (audit 4.14): the size went to _AllocateBuffer() cut to 32
	// bits (a small buffer, then memset past it), and the rows below index
	// it in int32: a mask over 2 GiB is not made
	uint8* line = bytes <= INT32_MAX
		? (uint8*)malloc(max_c(width, height)) : NULL;
	WindowBuffer* buffer = line != NULL
		? _AllocateBuffer((uint32)((bytes + 3) / 4), 1) : NULL;
	if (buffer == NULL) {
		free(line);
		entry->mask.Unset();
		entry->maskStretched = false;
		if (!fEffectsLogged) {
			fEffectsLogged = true;
			log_line("shadow skipped: window memory");
		}
		return false;
	}
	uint8* bits = (uint8*)buffer->Bits();
	memset(bits, 0, buffer->Bytes());
	for (int32 i = 0; i < local.CountRects(); i++) {
		clipping_rect r = local.RectAtInt(i);
		for (int32 y = r.top; y <= r.bottom; y++) {
			memset(bits + (y + shadow.reach) * width + r.left + shadow.reach,
				255, r.right - r.left + 1);
		}
	}
	for (int32 pass = 0; pass < 3; pass++)
		box_blur(bits, width, height, shadow.radius, true, line);
	for (int32 pass = 0; pass < 3; pass++)
		box_blur(bits, width, height, shadow.radius, false, line);
	free(line);

	entry->mask.SetTo(buffer, true);
	// A7: blurred again; the spare of the stretches goes
	entry->maskSpare.Unset();
	sMaskBlurred++;
	entry->maskWidth = width;
	entry->maskHeight = height;
	entry->maskReach = shadow.reach;
	entry->maskSmall = layer->shadowSmall;
	entry->maskStrength = strength;
	entry->maskShape = local;
	// M13 step 4
	entry->maskStretched = false;
	if (changed)
		entry->maskChanged = now;
	return true;
}


/*!	M13 step 4: the mask for \a local made from the window's mask before it,
	without a blur: the right and bottom 2 * reach of it (the blur around
	those edges) move with the new size, the rest stays where it was, and a
	larger window repeats the last column and row before them, which lie
	inside the old window, away from its edges. Right for a rectangle; for
	the tab and a small window close enough until the blur is made again.
	Stick 2 of GPU round 1, X1 (16 Dec 2026): a window resized from the
	left down to its tab's width and back showed a gray block beside the
	tab, as wide as the window. Its mask had been blurred while the tab
	reached the right edge, and the repeated column then carried the
	tab's shadow over the whole new width. A stretch is made now only
	when each rectangle keeps its place and the ones that end at the
	right or bottom edge are the same ones before and after, with the
	others away from the edge by more than the blur's band; otherwise
	the mask is blurred again (shadow_stretch_fits()).
*/
/*!	Whether \a after can be made from the mask of \a before by
	_StretchShadowMask(): the same rectangles at the same left and top; a
	rectangle that ends at the right (bottom) edge of its footprint does so
	in both and moves with it, any other keeps its right (bottom) and lies
	more than \a band from that edge in both, where the stretch repeats a
	column (row) or moves the band.
*/
static bool
shadow_stretch_fits(const BRegion& before, const BRegion& after, int32 band)
{
	int32 count = before.CountRects();
	if (count == 0 || count != after.CountRects())
		return false;
	clipping_rect oldFrame = before.FrameInt();
	clipping_rect newFrame = after.FrameInt();
	int32 rightLimit = min_c(oldFrame.right, newFrame.right) - band;
	int32 bottomLimit = min_c(oldFrame.bottom, newFrame.bottom) - band;
	for (int32 i = 0; i < count; i++) {
		clipping_rect o = before.RectAtInt(i);
		clipping_rect n = after.RectAtInt(i);
		if (o.left != n.left || o.top != n.top)
			return false;
		bool oldRight = o.right == oldFrame.right;
		if (oldRight != (n.right == newFrame.right))
			return false;
		if (!oldRight && (o.right != n.right || o.right >= rightLimit))
			return false;
		bool oldBottom = o.bottom == oldFrame.bottom;
		if (oldBottom != (n.bottom == newFrame.bottom))
			return false;
		if (!oldBottom && (o.bottom != n.bottom || o.bottom >= bottomLimit))
			return false;
	}
	return true;
}


bool
Compositor::_StretchShadowMask(Layer* layer, const BRegion& local)
{
	Entry* entry = layer->entry.Get();
	window_shadow_geometry shadow = window_shadow_for(entry->maskStrength,
		entry->maskSmall, layer->scale);
	if (local.CountRects() == 0 || shadow.reach != entry->maskReach
		|| entry->mask->Bits() == NULL)
		return false;
	clipping_rect frame = local.FrameInt();
	if (frame.left < 0 || frame.top < 0)
		return false;
	int32 band = 2 * shadow.reach;
	if (!shadow_stretch_fits(entry->maskShape, local, band))
		return false;
	int32 width = frame.right + 1 + band;
	int32 height = frame.bottom + 1 + band;
	int32 oldWidth = entry->maskWidth;
	int32 oldHeight = entry->maskHeight;
	if (oldWidth <= band || oldHeight <= band)
		return false;
	uint64 bytes = (uint64)width * height;

	// A mask large enough is written again in place, from a copy; a larger
	// one gets room to grow. 6 Dec 2026 (audit 1.8): not in place while a
	// frame in flight may still read it (the RADV scanout keeps two); the
	// slot holds the old mask (_HoldFrame()), this one gets a new one.
	BReference<WindowBuffer> target = entry->mask;
	const uint8* source = (const uint8*)entry->mask->Bits();
	uint8* copy = NULL;
	if (bytes <= target->Bytes() && !_AnySlotInFlight()) {
		uint64 oldBytes = (uint64)oldWidth * oldHeight;
		copy = (uint8*)malloc(oldBytes);
		if (copy == NULL)
			return false;
		memcpy(copy, source, oldBytes);
		source = copy;
	} else if (entry->maskSpare.IsSet()
		&& entry->maskSpare->Generation() == fGeneration
		&& entry->maskSpare->Bytes() >= bytes
		&& entry->maskSpare->CountReferences() == 1) {
		// GPU perf round 1, A7: the mask before the last stretch, which no
		// frame in flight holds any more (_HoldFrame() takes a reference)
		target = entry->maskSpare;
		sMaskStretchSpare++;
	} else {
		uint64 room = bytes + bytes / 4;
		if (room > UINT32_MAX)
			return false;
		WindowBuffer* buffer = _AllocateBuffer((uint32)((room + 3) / 4), 1);
		if (buffer == NULL)
			return false;
		target.SetTo(buffer, true);
		sMaskStretchNew++;
	}
	if (copy != NULL)
		sMaskStretchInPlace++;
	uint8* bits = (uint8*)target->Bits();

	int32 keepX = oldWidth - band;
	int32 keepY = oldHeight - band;
	int32 left = width - band;
	int32 direct = min_c(left, keepX);
	for (int32 y = 0; y < height; y++) {
		int32 sourceY = y >= height - band
			? y - (height - oldHeight) : min_c(y, keepY - 1);
		const uint8* from = source + (uint64)sourceY * oldWidth;
		uint8* to = bits + (uint64)y * width;
		memcpy(to, from, direct);
		if (left > direct)
			memset(to + direct, from[keepX - 1], left - direct);
		memcpy(to + left, from + keepX, band);
	}
	free(copy);

	// A7: the mask before is the next stretch's spare
	if (target.Get() != entry->mask.Get())
		entry->maskSpare = entry->mask;
	entry->mask = target;
	entry->maskWidth = width;
	entry->maskHeight = height;
	entry->maskShape = local;
	entry->maskStretched = true;
	return true;
}


/*!	M13 step 4: once a stretched mask's window stayed the same for
	kShadowSettle, its shadow is damaged, so the next frame blurs the mask
	again even when nothing else changes. Says whether it damaged one.
*/
bool
Compositor::_ShadowSettleDamage(bigtime_t now)
{
	if (fShadowDue == 0 || now < fShadowDue)
		return false;
	fShadowDue = 0;
	BRegion area;
	{
		BAutolock _(fLayerLock);
		for (int32 i = 0; i < fLayers->CountItems(); i++) {
			Layer* source = fLayers->ItemAt(i);
			Entry* entry = source->entry.Get();
			if (entry != NULL && source->shadow && entry->mask.IsSet()
				&& entry->maskStretched
				&& now - entry->maskChanged >= kShadowSettle)
				area.Include(&source->shadowArea);
		}
	}
	if (area.CountRects() == 0)
		return false;
	Damage(area);
	return true;
}


/*!	9 Dec 2026: this frame does not record the blur _PrepareEffects() asked
	for \a layer (it opens, has no pixels yet, nothing of it is drawn, or
	the frame was not submitted). That part stays to be blurred: the next
	frame that draws the window blurs it, even without damage below.
	Compose thread, as the other kept-blur fields.
*/
void
Compositor::_KeepBlurStale(Layer* layer)
{
	if (layer == NULL || layer->blurRegion.CountRects() == 0)
		return;
	layer->entry->glassStale.Include(&layer->blurRegion);
	layer->blurRegion.MakeEmpty();
}


//!	A kept blur buffer as large as the glass of the window.
bool
Compositor::_EnsureGlassCache(Layer* layer, const BRegion& glass)
{
	Entry* entry = layer->entry.Get();
	uint64 pixels = 0;
	for (int32 i = 0; i < glass.CountRects(); i++) {
		clipping_rect r = glass.RectAtInt(i);
		pixels += (uint64)(r.right - r.left + 1) * (r.bottom - r.top + 1);
	}
	if (pixels == 0 || pixels > UINT32_MAX)
		return false;
	if (!entry->glass.IsSet() || entry->glass->Generation() != fGeneration
		|| entry->glass->Width() < pixels) {
		entry->glass.Unset();
		// GPU perf round 1, A4: only the GPU reads and writes the kept blur
		WindowBuffer* buffer = glass_images() && !fOnLavapipe
			? _AllocateDeviceBuffer((uint32)pixels)
			: _AllocateBuffer((uint32)pixels, 1);
		if (buffer == NULL) {
			entry->glassValid = false;
			if (!fEffectsLogged) {
				fEffectsLogged = true;
				log_line("frosted skipped: window memory");
			}
			return false;
		}
		entry->glass.SetTo(buffer, true);
	}
	entry->glassShape = glass;
	entry->glassLeft = layer->left;
	entry->glassTop = layer->top;
	entry->glassStrength = fStrength;
	entry->glassScale = layer->scale;
	entry->glassBelow = layer->belowHash;
	entry->glassValid = true;
	return true;
}


//!	The levels of the Dual Kawase blur, for a frame of the current size.
bool
Compositor::_EnsureScratch()
{
	CompositorVulkan* vk = fVulkan;
	uint64 bytes = 0;
	for (int32 k = 1; k <= 4; k++) {
		bytes += 2 * (uint64)((fFrameWidth >> k) + 2)
			* ((fFrameHeight >> k) + 2) * 4;
	}
	if (vk->scratch != VK_NULL_HANDLE && vk->scratchBytes >= bytes)
		return true;
	if (vk->scratch != VK_NULL_HANDLE) {
		// 6 Dec 2026 (audit 1.8): a frame in flight may still use it; the
		// frames end first (this runs in the compose slot), and a GPU that
		// stays busy keeps it
		if (_AnySlotInFlight())
			_DrainComposeSlots();
		if (atomic_get(&fGpuBusy) != 0)
			return false;
		vk->vkDestroyBuffer(vk->device, vk->scratch, NULL);
		vk->vkFreeMemory(vk->device, vk->scratchMemory, NULL);
		vk->scratch = VK_NULL_HANDLE;
		vk->scratchMemory = VK_NULL_HANDLE;
		vk->scratchBytes = 0;
	}
	// audit P7: only the GPU reads and writes the blur levels
	if (!compositor_allocate_device_buffer(vk, bytes, &vk->scratch,
			&vk->scratchMemory))
		return false;
	vk->scratchBytes = bytes;
	return true;
}


/*!	Before the compose: the shadow masks, the kept blur of each glass
	window, and the damage grown so the blur gets fresh input. The blur of
	a window is made again only where something below it changed (grown by
	the blur's reach), or all of it when the window moved, changed its
	glass or the windows below it, or the step changed.
*/
bool
Compositor::_PrepareEffects(BRegion& damage, const LayerList& layers,
	const BRegion& generic)
{
	BRegion screen(BRect(0, 0, (float)fFrameWidth - 1,
		(float)fFrameHeight - 1));
	int32 strength = fStrength;

	// M13 (owner, 17 Nov 2026): the blur is made only for the glass that
	// shows; what the windows above cover with their plain pixels is left
	// out. The kept blur there is made again when it shows, because that
	// is damage below the glass.
	std::vector<BRegion>& hidden = fVulkan->scratchPools->hidden;
	hidden.resize(layers.CountItems());
	for (size_t i = 0; i < hidden.size(); i++)
		hidden[i].MakeEmpty();
	{
		BRegion over;
		for (int32 i = layers.CountItems() - 1; i >= 0; i--) {
			hidden[i] = over;
			Layer* upper = layers.ItemAt(i);
			// Display scaling: shown once more beside it (_RecordSeams())
			for (size_t j = 0; j < upper->seams.size(); j++) {
				BRegion source(upper->seams[j].Source());
				hidden[i].Exclude(&source);
			}
			if (!upper->HasPixels() || upper->visible >= 0)
				continue;
			BRegion plain(upper->shape);
			BRegion pixels(upper->PixelRect());
			plain.IntersectWith(&pixels);
			plain.Exclude(&upper->glassFixed);
			plain.Exclude(&upper->glassAlpha);
			over.Include(&plain);
		}
	}
	bool scratch = _EnsureScratch();
	// M13 step 4: set again below for each mask still stretched
	fShadowDue = 0;

	BRegion below(generic);
	uint32 belowHash = 0;
	BRegion grown;
	for (int32 i = 0; i < layers.CountItems(); i++) {
		Layer* layer = layers.ItemAt(i);
		Entry* entry = layer->entry.Get();
		layer->belowHash = belowHash;
		layer->blurRegion.MakeEmpty();

		// GPU perf round 1, A7: a footprint of at most four rectangles gets
		// its shadow from the shader; on hardware only (on Lavapipe the
		// shader runs on the CPU every frame, the mask once per shape)
		layer->shadowAnalytic = layer->shadow && shadow_analytic()
			&& !fOnLavapipe && layer->Whole().CountRects() > 0
			&& layer->Whole().CountRects() <= 4;
		if (layer->shadowAnalytic) {
			// a frame in flight holds its own reference to the mask
			entry->mask.Unset();
			entry->maskSpare.Unset();
			entry->maskStretched = false;
		} else if (layer->shadow && !_EnsureShadowMask(layer))
			layer->shadow = false;
		// M13 step 4: when the stretched mask is blurred again
		if (layer->shadow && entry->maskStretched) {
			bigtime_t due = entry->maskChanged + kShadowSettle;
			if (fShadowDue == 0 || due < fShadowDue)
				fShadowDue = due;
		}

		window_glass_geometry glassGeometry = window_glass_for(strength,
			layer->scale);
		BRegion glass(layer->glassFixed);
		glass.Include(&layer->glassAlpha);
		glass.IntersectWith(&screen);
		if (glass.CountRects() > 0 && layer->buffer.IsSet() && scratch) {
			bool valid = entry->glassValid && entry->glass.IsSet()
				&& entry->glass->Generation() == fGeneration
				&& entry->glassShape == glass
				&& entry->glassLeft == layer->left
				&& entry->glassTop == layer->top
				&& entry->glassStrength == strength
				&& entry->glassScale == layer->scale
				&& entry->glassBelow == belowHash;
			if (!valid) {
				if (_EnsureGlassCache(layer, glass))
					layer->blurRegion = glass;
				else {
					layer->glassFixed.MakeEmpty();
					layer->glassAlpha.MakeEmpty();
				}
				entry->glassStale.MakeEmpty();
			} else {
				layer->blurRegion = grow_region(below, glassGeometry.reach);
				layer->blurRegion.Include(&entry->glassStale);
				layer->blurRegion.IntersectWith(&glass);
			}
			BRegion skipped(layer->blurRegion);
			skipped.IntersectWith(&hidden[i]);
			layer->blurRegion.Exclude(&hidden[i]);
			entry->glassStale.Include(&skipped);
			entry->glassStale.Exclude(&layer->blurRegion);
			// 9 Dec 2026: _Compose() blurs only a window it draws with its
			// effects: one with pixels that is not opening. Otherwise the
			// kept blur counted as made while it held nothing, and only
			// what changed below it later was blurred again: a window whose
			// glass was set before its first pixels (set before Show(), a
			// menu) showed the glass tint over black, an opaque gray.
			if (!layer->HasPixels() || layer->visible >= 0)
				_KeepBlurStale(layer);
			// The blur is made per glass rectangle, for the box around
			// what is new in it; its input must be composed fresh.
			for (int32 g = 0; g < glass.CountRects()
					&& layer->blurRegion.CountRects() > 0; g++) {
				BRegion part(layer->blurRegion);
				BRegion rectangle;
				rectangle.Set(glass.RectAtInt(g));
				part.IntersectWith(&rectangle);
				if (part.CountRects() == 0)
					continue;
				BRegion box(part.Frame());
				BRegion input = grow_region(box, glassGeometry.reach);
				grown.Include(&input);
			}
		} else if (glass.CountRects() > 0) {
			layer->glassFixed.MakeEmpty();
			layer->glassAlpha.MakeEmpty();
		}

		below.Include(&layer->contentDamage);
		belowHash = belowHash * 31 + (uint32)((addr_t)entry >> 4);
	}
	damage.Include(&grown);
	damage.IntersectWith(&screen);
	return true;
}



/*!	Dual Kawase over what is composed below the window (the frame now),
	into the window's kept blur: per glass rectangle, the box around what is
	new in it, down the step's levels and up again (a quarter of the
	resolution with two levels).
*/
void
Compositor::_RecordBlur(Layer* layer, uint64 frame, uint32 frameStride)
{
	// GPU perf round 1, A4
	if (glass_images()) {
		_RecordBlurBatched(layer, frame, frameStride);
		return;
	}
	CompositorVulkan* vk = fVulkan;
	Entry* entry = layer->entry.Get();
	window_glass_geometry geometry = window_glass_for(entry->glassStrength,
		entry->glassScale);
	VkBuffer frameBuffer = (VkBuffer)frame;
	VkBuffer cache = (VkBuffer)entry->glass->VulkanBuffer();
	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);

	uint32 cacheOffset = 0;
	const BRegion& glass = entry->glassShape;
	for (int32 g = 0; g < glass.CountRects(); g++) {
		clipping_rect area = glass.RectAtInt(g);
		uint32 areaWidth = area.right - area.left + 1;
		uint32 areaPixels = areaWidth * (area.bottom - area.top + 1);
		BRegion part(layer->blurRegion);
		BRegion rectangle;
		rectangle.Set(area);
		part.IntersectWith(&rectangle);
		if (part.CountRects() == 0) {
			cacheOffset += areaPixels;
			continue;
		}
		clipping_rect box = part.FrameInt();
		clipping_rect input;
		input.left = max_c(box.left - geometry.reach, 0);
		input.top = max_c(box.top - geometry.reach, 0);
		input.right = min_c(box.right + geometry.reach,
			(int32)fFrameWidth - 1);
		input.bottom = min_c(box.bottom + geometry.reach,
			(int32)fFrameHeight - 1);

		uint32 width[5];
		uint32 height[5];
		uint32 down[5];
		uint32 up[5];
		width[0] = input.right - input.left + 1;
		height[0] = input.bottom - input.top + 1;
		uint32 next = 0;
		for (int32 k = 1; k <= geometry.levels; k++) {
			width[k] = (width[k - 1] + 1) / 2;
			height[k] = (height[k - 1] + 1) / 2;
			down[k] = next;
			next += width[k] * height[k];
			up[k] = next;
			next += width[k] * height[k];
		}

		effect_rect effect;
		memset(&effect, 0, sizeof(effect));
		effect.offset = geometry.offset;
		for (int32 k = 1; k <= geometry.levels; k++) {
			effect.mode = kEffectDown;
			effect.width = width[k];
			effect.height = height[k];
			effect.targetX = down[k];
			effect.targetY = 0;
			effect.targetStride = width[k];
			if (k == 1) {
				effect.sourceX = input.left;
				effect.sourceY = input.top;
				effect.sourceStride = frameStride;
				push_effect_buffers(vk, frameBuffer, vk->scratch, frameBuffer);
			} else {
				effect.sourceX = down[k - 1];
				effect.sourceY = 0;
				effect.sourceStride = width[k - 1];
				push_effect_buffers(vk, vk->scratch, vk->scratch, frameBuffer);
			}
			effect.sourceWidth = width[k - 1];
			effect.sourceHeight = height[k - 1];
			effect.auxX = 0;
			effect.auxY = 0;
			dispatch_effect(vk, effect);
			effect_barrier(vk);
		}
		for (int32 k = geometry.levels; k >= 1; k--) {
			effect.mode = kEffectUp;
			effect.sourceX = k == geometry.levels ? down[k] : up[k];
			effect.sourceY = 0;
			effect.sourceStride = width[k];
			effect.sourceWidth = width[k];
			effect.sourceHeight = height[k];
			if (k > 1) {
				effect.width = width[k - 1];
				effect.height = height[k - 1];
				effect.targetX = up[k - 1];
				effect.targetY = 0;
				effect.targetStride = width[k - 1];
				effect.auxX = 0;
				effect.auxY = 0;
				push_effect_buffers(vk, vk->scratch, vk->scratch, frameBuffer);
			} else {
				// the last level writes only the box, into the kept blur
				effect.width = box.right - box.left + 1;
				effect.height = box.bottom - box.top + 1;
				effect.targetX = cacheOffset + (box.left - area.left);
				effect.targetY = box.top - area.top;
				effect.targetStride = areaWidth;
				effect.auxX = box.left - input.left;
				effect.auxY = box.top - input.top;
				push_effect_buffers(vk, vk->scratch, cache, frameBuffer);
			}
			dispatch_effect(vk, effect);
			effect_barrier(vk);
		}
		cacheOffset += areaPixels;
	}
}


/*!	GPU perf round 1, A4: the level images for a frame of the current size
	(CompositorVulkan::levelImages). Made again when the size changes, as
	the scratch is; false when they cannot be made (the buffer path then).
*/
bool
Compositor::_EnsureLevelImages()
{
	CompositorVulkan* vk = fVulkan;
	if (vk->levelImages[0] != VK_NULL_HANDLE
		&& vk->levelFrameWidth == fFrameWidth
		&& vk->levelFrameHeight == fFrameHeight)
		return true;
	if (vk->levelImages[0] != VK_NULL_HANDLE) {
		// a frame in flight may still use them, as with the scratch
		if (_AnySlotInFlight())
			_DrainComposeSlots();
		if (atomic_get(&fGpuBusy) != 0)
			return false;
		compositor_destroy_level_images(vk);
	}
	for (int32 i = 0; i < kLevelImages; i++) {
		// down 1..4 at 0..3, up 1..3 at 4..6 (7 stays empty)
		int32 k = i < 4 ? i + 1 : i - 3;
		if (i == 7)
			break;
		uint32 width = (fFrameWidth >> k) + 2;
		uint32 height = (fFrameHeight >> k) + 2;
		if (!compositor_create_level_image(vk, width, height,
				&vk->levelImages[i], &vk->levelMemory[i],
				&vk->levelViews[i])) {
			compositor_destroy_level_images(vk);
			if (!fEffectsLogged) {
				fEffectsLogged = true;
				log_line("glass images skipped: no image memory");
			}
			return false;
		}
	}
	vk->levelFrameWidth = fFrameWidth;
	vk->levelFrameHeight = fFrameHeight;
	vk->levelFresh = true;
	return true;
}


namespace {

// GPU perf round 1, A4: one glass rectangle's part of a batched blur
struct blur_job {
	clipping_rect	area;
	clipping_rect	box;
	clipping_rect	input;
	uint32			cacheOffset;
	uint32			areaWidth;
	uint32			width[5];
	uint32			height[5];
	// level k's place: in the scratch (x: the word offset, y 0) or in the
	// level images (down and up share it)
	uint32			downX[5];
	uint32			downY[5];
	uint32			upX[5];
	uint32			upY[5];
};


// A shelf of each level image: where the next level of a batch goes.
struct level_shelves {
	uint32			x[5];
	uint32			y[5];
	uint32			shelf[5];
};

}	// namespace


/*!	GPU perf round 1, A4 (gpu_glass_images): _RecordBlur() for all glass
	rectangles of \a layer together: each level of every rectangle, then
	one barrier, instead of a barrier per level and rectangle. The levels of
	a batch lie side by side, in the scratch or (on hardware) in the level
	images, which the sampler filters. A batch that does not fit is
	recorded, and the next one starts.
*/
void
Compositor::_RecordBlurBatched(Layer* layer, uint64 frame, uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	Entry* entry = layer->entry.Get();
	window_glass_geometry geometry = window_glass_for(entry->glassStrength,
		entry->glassScale);
	int32 levels = geometry.levels;
	VkBuffer frameBuffer = (VkBuffer)frame;
	VkBuffer cache = (VkBuffer)entry->glass->VulkanBuffer();
	bool images = !fOnLavapipe && _EnsureLevelImages();
	if (images && vk->levelFresh) {
		compositor_level_images_to_general(vk, vk->levelImages,
			kLevelImages);
		vk->levelFresh = false;
	}
	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);

	uint32 levelWidth[5];
	uint32 levelHeight[5];
	for (int32 k = 1; k <= 4; k++) {
		levelWidth[k] = (fFrameWidth >> k) + 2;
		levelHeight[k] = (fFrameHeight >> k) + 2;
	}
	uint64 scratchWords = vk->scratchBytes / 4;

	std::vector<blur_job> jobs;
	uint64 next = 0;
	level_shelves shelves = {};

	// records the batch in jobs, level by level
	auto record = [&]() {
		if (jobs.empty())
			return;
		sBlurBatches++;
		if (images)
			sBlurImageBatches++;
		effect_rect effect;
		memset(&effect, 0, sizeof(effect));
		effect.offset = geometry.offset;
		for (int32 k = 1; k <= levels; k++) {
			effect.mode = kEffectDown;
			if (images) {
				effect.mode |= kEffectLevelTarget;
				if (k == 1) {
					push_effect_buffers(vk, frameBuffer, frameBuffer,
						frameBuffer, VK_NULL_HANDLE, vk->levelViews[0]);
				} else {
					effect.mode |= kEffectLevelSource;
					push_effect_buffers(vk, frameBuffer, frameBuffer,
						frameBuffer, vk->levelViews[k - 2],
						vk->levelViews[k - 1], true);
				}
			} else if (k == 1)
				push_effect_buffers(vk, frameBuffer, vk->scratch, frameBuffer);
			else
				push_effect_buffers(vk, vk->scratch, vk->scratch, frameBuffer);
			for (size_t j = 0; j < jobs.size(); j++) {
				const blur_job& job = jobs[j];
				effect.width = job.width[k];
				effect.height = job.height[k];
				effect.targetX = job.downX[k];
				effect.targetY = job.downY[k];
				effect.targetStride = job.width[k];
				if (k == 1) {
					effect.sourceX = job.input.left;
					effect.sourceY = job.input.top;
					effect.sourceStride = frameStride;
				} else {
					effect.sourceX = job.downX[k - 1];
					effect.sourceY = job.downY[k - 1];
					effect.sourceStride = job.width[k - 1];
				}
				effect.sourceWidth = job.width[k - 1];
				effect.sourceHeight = job.height[k - 1];
				effect.auxX = 0;
				effect.auxY = 0;
				dispatch_effect(vk, effect);
			}
			effect_barrier(vk);
			sBlurBarriers++;
		}
		for (int32 k = levels; k >= 1; k--) {
			// the level read: the last one down, or the one up before
			bool fromDown = k == levels;
			effect.mode = kEffectUp;
			if (images) {
				effect.mode |= kEffectLevelSource;
				VkImageView source = fromDown ? vk->levelViews[k - 1]
					: vk->levelViews[3 + k];
				if (k > 1) {
					effect.mode |= kEffectLevelTarget;
					push_effect_buffers(vk, frameBuffer, frameBuffer,
						frameBuffer, source, vk->levelViews[3 + k - 1], true);
				} else {
					push_effect_buffers(vk, frameBuffer, cache, frameBuffer,
						source, VK_NULL_HANDLE, true);
				}
			} else if (k > 1)
				push_effect_buffers(vk, vk->scratch, vk->scratch, frameBuffer);
			else
				push_effect_buffers(vk, vk->scratch, cache, frameBuffer);
			for (size_t j = 0; j < jobs.size(); j++) {
				const blur_job& job = jobs[j];
				effect.sourceX = fromDown ? job.downX[k] : job.upX[k];
				effect.sourceY = fromDown ? job.downY[k] : job.upY[k];
				effect.sourceStride = job.width[k];
				effect.sourceWidth = job.width[k];
				effect.sourceHeight = job.height[k];
				if (k > 1) {
					effect.width = job.width[k - 1];
					effect.height = job.height[k - 1];
					effect.targetX = job.upX[k - 1];
					effect.targetY = job.upY[k - 1];
					effect.targetStride = job.width[k - 1];
					effect.auxX = 0;
					effect.auxY = 0;
				} else {
					// the last level writes only the box, into the kept blur
					effect.width = job.box.right - job.box.left + 1;
					effect.height = job.box.bottom - job.box.top + 1;
					effect.targetX = job.cacheOffset
						+ (job.box.left - job.area.left);
					effect.targetY = job.box.top - job.area.top;
					effect.targetStride = job.areaWidth;
					effect.auxX = job.box.left - job.input.left;
					effect.auxY = job.box.top - job.input.top;
				}
				dispatch_effect(vk, effect);
			}
			effect_barrier(vk);
			sBlurBarriers++;
		}
		jobs.clear();
		next = 0;
		memset(&shelves, 0, sizeof(shelves));
	};

	// places level 1 to levels of job in the level images; false when a
	// level does not fit next to the batch's
	auto placeImages = [&](blur_job& job, level_shelves& place) {
		for (int32 k = 1; k <= levels; k++) {
			uint32 w = job.width[k];
			uint32 h = job.height[k];
			if (place.x[k] + w > levelWidth[k]) {
				place.y[k] += place.shelf[k];
				place.x[k] = 0;
				place.shelf[k] = 0;
			}
			if (w > levelWidth[k] || place.y[k] + h > levelHeight[k])
				return false;
			job.downX[k] = job.upX[k] = place.x[k];
			job.downY[k] = job.upY[k] = place.y[k];
			place.x[k] += w;
			if (h > place.shelf[k])
				place.shelf[k] = h;
		}
		return true;
	};

	uint32 cacheOffset = 0;
	const BRegion& glass = entry->glassShape;
	for (int32 g = 0; g < glass.CountRects(); g++) {
		blur_job job;
		job.area = glass.RectAtInt(g);
		job.areaWidth = job.area.right - job.area.left + 1;
		uint32 areaPixels = job.areaWidth
			* (job.area.bottom - job.area.top + 1);
		job.cacheOffset = cacheOffset;
		cacheOffset += areaPixels;
		BRegion part(layer->blurRegion);
		BRegion rectangle;
		rectangle.Set(job.area);
		part.IntersectWith(&rectangle);
		if (part.CountRects() == 0)
			continue;
		sBlurRects++;
		job.box = part.FrameInt();
		job.input.left = max_c(job.box.left - geometry.reach, 0);
		job.input.top = max_c(job.box.top - geometry.reach, 0);
		job.input.right = min_c(job.box.right + geometry.reach,
			(int32)fFrameWidth - 1);
		job.input.bottom = min_c(job.box.bottom + geometry.reach,
			(int32)fFrameHeight - 1);
		job.width[0] = job.input.right - job.input.left + 1;
		job.height[0] = job.input.bottom - job.input.top + 1;
		uint64 needed = 0;
		for (int32 k = 1; k <= levels; k++) {
			job.width[k] = (job.width[k - 1] + 1) / 2;
			job.height[k] = (job.height[k - 1] + 1) / 2;
			needed += 2 * (uint64)job.width[k] * job.height[k];
		}
		if (images) {
			level_shelves place = shelves;
			if (!placeImages(job, place)) {
				record();
				place = shelves;
				if (!placeImages(job, place))
					continue;
			}
			shelves = place;
		} else {
			if (next + needed > scratchWords) {
				record();
				if (needed > scratchWords)
					continue;
			}
			for (int32 k = 1; k <= levels; k++) {
				job.downX[k] = (uint32)next;
				job.downY[k] = 0;
				next += (uint64)job.width[k] * job.height[k];
				job.upX[k] = (uint32)next;
				job.upY[k] = 0;
				next += (uint64)job.width[k] * job.height[k];
			}
		}
		jobs.push_back(job);
	}
	record();

	if (fDebug) {
		static bigtime_t sReport = 0;
		bigtime_t now = system_time();
		if (sReport == 0)
			sReport = now;
		else if (now - sReport >= 10000000) {
			log_line("compose glass blur rects %" B_PRId32 " batches %"
				B_PRId32 " (images %" B_PRId32 ") barriers %" B_PRId32,
				sBlurRects, sBlurBatches, sBlurImageBatches, sBlurBarriers);
			sBlurRects = sBlurBatches = sBlurImageBatches = sBlurBarriers = 0;
			sReport = now;
		}
	}
}


//!	The shadow under the window, where the damage touches it.
void
Compositor::_RecordShadow(Layer* layer, const BRegion& damage, uint64 frame,
	uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	Entry* entry = layer->entry.Get();
	BRegion part(damage);
	part.IntersectWith(&layer->shadowArea);
	// GPU perf round 1, A7
	if (fDebug) {
		bigtime_t now = system_time();
		if (sShadowReport == 0)
			sShadowReport = now;
		else if (now - sShadowReport >= 10000000) {
			log_line("compose shadows analytic %" B_PRId32 " mask %" B_PRId32
				", masks blurred %" B_PRId32 " stretched in place %" B_PRId32
				" spare %" B_PRId32 " new %" B_PRId32, sShadowAnalytic,
				sShadowMask, sMaskBlurred, sMaskStretchInPlace,
				sMaskStretchSpare, sMaskStretchNew);
			sShadowAnalytic = sShadowMask = sMaskBlurred = 0;
			sMaskStretchInPlace = sMaskStretchSpare = sMaskStretchNew = 0;
			sShadowReport = now;
		}
	}
	if (part.CountRects() > 0 && layer->shadowAnalytic) {
		_RecordShadowAnalytic(layer, part, frame, frameStride);
		return;
	}
	if (part.CountRects() == 0 || !entry->mask.IsSet())
		return;
	sShadowMask++;
	window_shadow_geometry shadow = window_shadow_for(entry->maskStrength,
		entry->maskSmall, layer->scale);
	// Deskbar styles: a window against a screen edge, no offset
	if (layer->shadowFlat)
		shadow.offset = 0;
	int32 maskLeft = layer->left - shadow.reach;
	int32 maskTop = layer->top - shadow.reach + shadow.offset;

	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);
	push_effect_buffers(vk, (VkBuffer)entry->mask->VulkanBuffer(),
		(VkBuffer)frame, (VkBuffer)frame);
	effect_rect effect;
	memset(&effect, 0, sizeof(effect));
	effect.mode = kEffectShadow;
	effect.targetStride = frameStride;
	effect.sourceStride = entry->maskWidth;
	effect.amount = shadow.strength;
	for (int32 i = 0; i < part.CountRects(); i++) {
		clipping_rect r = part.RectAtInt(i);
		// the mask covers the whole shadow area by construction
		if (r.left < maskLeft || r.top < maskTop
			|| r.right >= maskLeft + entry->maskWidth
			|| r.bottom >= maskTop + entry->maskHeight)
			continue;
		effect.width = r.right - r.left + 1;
		effect.height = r.bottom - r.top + 1;
		effect.targetX = r.left;
		effect.targetY = r.top;
		effect.sourceX = r.left - maskLeft;
		effect.sourceY = r.top - maskTop;
		dispatch_effect(vk, effect);
	}
	effect_barrier(vk);
}


/*!	GPU perf round 1, A7: the shadow of \a layer in \a part (screen
	coordinates, inside its shadow area) from the shader: the footprint's
	rectangles, moved down by the offset, blurred as the mask is (a box of
	2r + 1 three times, here its continuous form).
*/
void
Compositor::_RecordShadowAnalytic(Layer* layer, const BRegion& part,
	uint64 frame, uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	window_shadow_geometry shadow = window_shadow_for(fStrength,
		layer->shadowSmall, layer->scale);
	if (layer->shadowFlat)
		shadow.offset = 0;
	const BRegion& footprint = layer->Whole();
	int32 count = footprint.CountRects();
	if (count <= 0 || count > 4)
		return;
	sShadowAnalytic++;

	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);
	// no mask: every binding the frame
	push_effect_buffers(vk, (VkBuffer)frame, (VkBuffer)frame,
		(VkBuffer)frame);
	effect_rect effect;
	memset(&effect, 0, sizeof(effect));
	effect.mode = kEffectShadowAnalytic;
	effect.targetStride = frameStride;
	effect.amount = shadow.strength;
	effect.offset = (float)(2 * shadow.radius + 1);
	effect.auxStride = count;
	for (int32 i = 0; i < count; i++) {
		clipping_rect r = footprint.RectAtInt(i);
		effect.shape[i * 4 + 0] = r.left;
		effect.shape[i * 4 + 1] = r.top + shadow.offset;
		effect.shape[i * 4 + 2] = r.right;
		effect.shape[i * 4 + 3] = r.bottom + shadow.offset;
	}
	for (int32 i = 0; i < part.CountRects(); i++) {
		clipping_rect r = part.RectAtInt(i);
		effect.width = r.right - r.left + 1;
		effect.height = r.bottom - r.top + 1;
		effect.targetX = r.left;
		effect.targetY = r.top;
		dispatch_effect(vk, effect);
	}
	effect_barrier(vk);
}


/*!	M13 step 4 (owner, 17 Nov 2026): the outline of a resize on Lavapipe,
	where the damage is. The shadow pass with a mask of one row of 255 and
	a row stride of 0 darkens the outline's pixels; no shader of its own.
	False when nothing was recorded (the caller binds the compose pipeline
	again otherwise).
*/
bool
Compositor::_RecordOutline(Layer* layer, const BRegion& damage, uint64 frame,
	uint32 frameStride)
{
	// one row of the mask; wider than any screen this compositor runs on
	static const uint32 kOutlineMaskWidth = 16384;
	// how dark: 160 of 255, about the shadow's darkest
	static const uint32 kOutlineAmount = 160;

	CompositorVulkan* vk = fVulkan;
	BRegion part(damage);
	part.IntersectWith(&layer->outline);
	if (part.CountRects() == 0)
		return false;
	if (!fOutlineMask.IsSet() || fOutlineMask->Generation() != fGeneration) {
		fOutlineMask.Unset();
		WindowBuffer* mask = _AllocateBuffer(kOutlineMaskWidth / 4, 1, true);
		if (mask == NULL)
			return false;
		memset(mask->Bits(), 255, mask->Bytes());
		fOutlineMask.SetTo(mask, true);
	}

	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);
	push_effect_buffers(vk, (VkBuffer)fOutlineMask->VulkanBuffer(),
		(VkBuffer)frame, (VkBuffer)frame);
	effect_rect effect;
	memset(&effect, 0, sizeof(effect));
	effect.mode = kEffectShadow;
	effect.targetStride = frameStride;
	effect.sourceStride = 0;
	effect.amount = kOutlineAmount;
	for (int32 i = 0; i < part.CountRects(); i++) {
		clipping_rect r = part.RectAtInt(i);
		if (r.right - r.left + 1 > (int32)kOutlineMaskWidth)
			r.right = r.left + kOutlineMaskWidth - 1;
		effect.width = r.right - r.left + 1;
		effect.height = r.bottom - r.top + 1;
		effect.targetX = r.left;
		effect.targetY = r.top;
		dispatch_effect(vk, effect);
	}
	effect_barrier(vk);
	return true;
}


//!	The window's glass pixels over its kept blur, where the damage is.
void
Compositor::_RecordGlass(Layer* layer, const BRegion& damage, uint64 frame,
	uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	Entry* entry = layer->entry.Get();
	if (!entry->glass.IsSet())
		return;
	window_glass_geometry geometry = window_glass_for(entry->glassStrength,
		entry->glassScale);
	// Dark glass (a theme's dark colours) shows a third of the blur through
	// the view colour (both fixed glass like inactive tabs and alpha glass
	// like the Deskbar): over a light wallpaper the dark surface stays a deep
	// slate instead of a flat grey (mockup B1).
	bool darkGlass = atomic_get(&fDarkGlass) != 0;
	int32 seeThrough = darkGlass ? (geometry.seeThrough + 2) / 3
		: geometry.seeThrough;
	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);
	// M13 step 2: a window that Skia draws is read from its image
	bool fromImage = layer->image.IsSet();
	push_effect_buffers(vk, fromImage
			? (VkBuffer)frame : (VkBuffer)layer->buffer->VulkanBuffer(),
		(VkBuffer)frame, (VkBuffer)entry->glass->VulkanBuffer(),
		fromImage ? (VkImageView)layer->image->View() : VK_NULL_HANDLE);
	effect_rect effect;
	memset(&effect, 0, sizeof(effect));
	effect.mode = kEffectGlass | (fromImage ? kEffectFromImage : 0);
	// 9 Dec 2026: the area and colour of each glass view
	// (_UpdateGlassTints()), later ones on top; the effect blends the
	// edges of what is drawn on a glass view over that view's colour
	// (shape[2].x in effects.comp, 0 for none)
	// 14 Dec 2026 (performance audit P25): copied into the compose
	// thread's own list, which keeps its memory from frame to frame,
	// instead of a new glass_tint (and its region) per view and frame
	std::vector<glass_tint> ownTints;
	std::vector<glass_tint>& tints = vk->scratchPools != NULL
		? vk->scratchPools->tints : ownTints;
	int32 tintTotal = 0;
	{
		BAutolock _(fTintLock);
		int32 count = entry->glassTints.CountItems();
		try {
			if ((int32)tints.size() < count)
				tints.resize(count);
			tintTotal = count;
		} catch (...) {
			tintTotal = min_c(count, (int32)tints.size());
		}
		for (int32 i = 0; i < tintTotal; i++)
			tints[i] = *entry->glassTints.ItemAt(i);
	}
	effect.targetStride = frameStride;
	effect.sourceStride = layer->buffer->Width();
	BRect pixelRect = layer->PixelRect();
	effect.sourceWidth = pixelRect.IntegerWidth() + 1;
	effect.sourceHeight = pixelRect.IntegerHeight() + 1;
	BRegion pixels(pixelRect);

	uint32 cacheOffset = 0;
	const BRegion& glass = entry->glassShape;
	for (int32 g = 0; g < glass.CountRects(); g++) {
		clipping_rect area = glass.RectAtInt(g);
		uint32 areaWidth = area.right - area.left + 1;
		for (int32 kind = 0; kind < 2; kind++) {
			BRegion part(damage);
			BRegion rectangle;
			rectangle.Set(area);
			part.IntersectWith(&rectangle);
			if (kind == 0)
				part.IntersectWith(&layer->glassFixed);
			else
				part.IntersectWith(&layer->glassAlpha);
			part.IntersectWith(&pixels);
			effect.amount = seeThrough
				| (kind == 0 ? kEffectFixedGlass : 0)
				| (darkGlass ? kEffectDarkGlass : 0);
			effect.auxStride = areaWidth;
			// The round outline: glass in a corner's square is drawn with
			// that corner (index c), the rest plain (c = -1).
			BRegion rest(part);
			for (int32 c = -1; c < layer->round.cornerCount; c++) {
				BRegion here;
				if (c < 0) {
					here = rest;
					here.Exclude(&layer->round.area);
					effect.shape[3] = 0;
				} else {
					BRegion square;
					square.Set(layer->round.corners[c].square);
					here = rest;
					here.IntersectWith(&square);
					set_corner(effect, layer->round.corners[c],
						layer->round);
				}
				rest.Exclude(&here);
				// 9 Dec 2026: alpha glass piece by piece, each glass view
				// with its own colour, the topmost first; the rest (and
				// the fixed glass) without one
				BRegion left(here);
				int32 tintCount = kind == 1 ? tintTotal : 0;
				for (int32 t = tintCount; t >= 0; t--) {
					BRegion piece(left);
					if (t > 0) {
						piece.IntersectWith(&tints[t - 1].region);
						left.Exclude(&piece);
						effect.shape[8] = (int32)tints[t - 1].word;
					} else
						effect.shape[8] = 0;
					for (int32 i = 0; i < piece.CountRects(); i++) {
						clipping_rect r = piece.RectAtInt(i);
						effect.width = r.right - r.left + 1;
						effect.height = r.bottom - r.top + 1;
						effect.targetX = r.left;
						effect.targetY = r.top;
						effect.sourceX = r.left - layer->SourceLeft();
						effect.sourceY = r.top - layer->SourceTop();
						effect.auxX = cacheOffset + (r.left - area.left);
						effect.auxY = r.top - area.top;
						dispatch_effect(vk, effect);
					}
				}
			}
		}
		cacheOffset += areaWidth * (area.bottom - area.top + 1);
	}
}


/*!	The round outline: \a part of the pixels in the corners' squares, drawn
	with the window's edge line carried round the arc and blended over what
	is composed below by their coverage (mode 6, the formula of
	WindowOutline.h). Every such pixel lies in one corner's square; the
	shader gets that corner.
*/
void
Compositor::_RecordCorners(Layer* layer, const BRegion& part, uint64 frame,
	uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	if (!layer->HasPixels() || !layer->round.IsRound())
		return;
	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);
	bool fromImage = layer->image.IsSet();
	push_effect_buffers(vk, fromImage
			? (VkBuffer)frame : (VkBuffer)layer->buffer->VulkanBuffer(),
		(VkBuffer)frame, (VkBuffer)frame,
		fromImage ? (VkImageView)layer->image->View() : VK_NULL_HANDLE);
	effect_rect effect;
	memset(&effect, 0, sizeof(effect));
	effect.mode = kEffectCorner | (fromImage ? kEffectFromImage : 0);
	effect.targetStride = frameStride;
	effect.sourceStride = layer->buffer->Width();
	BRect pixelRect = layer->PixelRect();
	effect.sourceWidth = pixelRect.IntegerWidth() + 1;
	effect.sourceHeight = pixelRect.IntegerHeight() + 1;
	BRegion pixels(pixelRect);
	BRegion rest(part);
	rest.IntersectWith(&pixels);

	for (int32 c = 0; c < layer->round.cornerCount && rest.CountRects() > 0;
			c++) {
		const window_corner& corner = layer->round.corners[c];
		BRegion square;
		square.Set(corner.square);
		BRegion here(rest);
		here.IntersectWith(&square);
		rest.Exclude(&here);
		set_corner(effect, corner, layer->round);
		for (int32 i = 0; i < here.CountRects(); i++) {
			clipping_rect r = here.RectAtInt(i);
			effect.width = r.right - r.left + 1;
			effect.height = r.bottom - r.top + 1;
			effect.targetX = r.left;
			effect.targetY = r.top;
			effect.sourceX = r.left - layer->SourceLeft();
			effect.sourceY = r.top - layer->SourceTop();
			dispatch_effect(vk, effect);
		}
	}
}


/*!	The round outline for a zero-copy Vulkan view that reaches into a
	corner's square: blends the shared view's buffer with the corner's
	coverage and the decorator's edge line (mode 6), matching _RecordCorners().
*/
void
Compositor::_RecordShareCorners(const Layer* layer, const ShareDraw* draw,
	const BRegion& part, uint64 frame, uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	if (!layer->round.IsRound() || part.CountRects() == 0)
		return;
	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);
	push_effect_buffers(vk, draw->buffer, (VkBuffer)frame, (VkBuffer)frame);
	effect_rect effect;
	memset(&effect, 0, sizeof(effect));
	effect.mode = kEffectCorner;
	// #5613: a see-through shared view lies over what is below
	effect.amount = draw->premultiplied ? kEffectPremultiplied : 0;
	if (draw->scale != 1.0f) {
		effect.mode |= kEffectEnlarge;
		effect.offset = draw->scale;
	}
	effect.targetStride = frameStride;
	effect.sourceStride = draw->pitch / 4;
	effect.sourceWidth = draw->width;
	effect.sourceHeight = draw->height;
	BRegion rest(part);

	for (int32 c = 0; c < layer->round.cornerCount && rest.CountRects() > 0;
			c++) {
		const window_corner& corner = layer->round.corners[c];
		BRegion square;
		square.Set(corner.square);
		BRegion here(rest);
		here.IntersectWith(&square);
		rest.Exclude(&here);
		set_corner(effect, corner, layer->round);
		for (int32 i = 0; i < here.CountRects(); i++) {
			clipping_rect r = here.RectAtInt(i);
			effect.width = r.right - r.left + 1;
			effect.height = r.bottom - r.top + 1;
			effect.targetX = r.left;
			effect.targetY = r.top;
			effect.sourceX = r.left - draw->left;
			effect.sourceY = r.top - draw->top;
			dispatch_effect(vk, effect);
		}
	}
}


/*!	#5613: \a part of a see-through shared view (AS_R5_SHARE_ALPHA), whose
	words are premultiplied (VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR),
	over what is composed below it: the window's own pixels under the view,
	and their glass where the view is a glass view (mode 8 of effects.comp,
	below * (1 - alpha) + pixel). An opaque share is copied as before,
	except one that is enlarged (display scaling).
*/
void
Compositor::_RecordShareOver(const ShareDraw* draw, const BRegion& part,
	uint64 frame, uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	if (part.CountRects() == 0)
		return;
	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->effectsPipeline);
	push_effect_buffers(vk, draw->buffer, (VkBuffer)frame, (VkBuffer)frame);
	effect_rect effect;
	memset(&effect, 0, sizeof(effect));
	effect.mode = kEffectOver;
	// display scaling: a view drawn at its logical size
	if (draw->scale != 1.0f) {
		effect.mode |= kEffectEnlarge;
		effect.offset = draw->scale;
		if (!draw->premultiplied)
			effect.amount = kEffectOpaque;
	}
	effect.targetStride = frameStride;
	effect.sourceStride = draw->pitch / 4;
	effect.sourceWidth = draw->width;
	effect.sourceHeight = draw->height;
	for (int32 i = 0; i < part.CountRects(); i++) {
		clipping_rect r = part.RectAtInt(i);
		effect.width = r.right - r.left + 1;
		effect.height = r.bottom - r.top + 1;
		effect.targetX = r.left;
		effect.targetY = r.top;
		effect.sourceX = r.left - draw->left;
		effect.sourceY = r.top - draw->top;
		dispatch_effect(vk, effect);
	}
}


//!	After a restart or the switch to the CPU mode: no mask, no kept blur.
void
Compositor::_DropEffects()
{
	BAutolock _(fEntryLock);
	// M13 step 4: before the device goes, as the masks below
	fOutlineMask.Unset();
	_EndSplash();
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		entry->mask.Unset();
		entry->maskSpare.Unset();
		entry->glass.Unset();
		entry->glassValid = false;
		entry->parts.clear();
	}
	BAutolock animLock(fAnimLock);
	for (int32 i = 0; i < fEntries.CountItems(); i++)
		fEntries.ItemAt(i)->animOpen = false;
	fGhosts.MakeEmpty();
	fSlideActive = false;
	fAnimationsRunning = false;
	delete fFrameGhosts;
	fFrameGhosts = NULL;
}

