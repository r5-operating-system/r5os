/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Written from the standards:
 * - ITU-R BT.2100: what the numbers of PQ and HLG mean
 * - ITU-R BT.2390, "EETF": a large range of brightness on a smaller one. What
 *   is dark stays as it is, and only what is bright is pressed together.
 * - ITU-R BT.2408: white of an ordinary film is at 203 cd/m2
 * - ITU-R BT.2407: the colors of BT.2020 on a screen of BT.709, where the ones
 *   that the screen does not have are cut off
 * - ITU-R BT.1886: the numbers of an ordinary film
 */


#include "HDRColors.h"

#include <math.h>

#include <algorithm>

#ifdef __SSE2__
#	include <emmintrin.h>
#endif


// The fractions between two places of the table. With 10 bits both are exact.
static const int kLumaBits = 7;
static const int kChromaBits = 5;


/*!	PQ, 0 to 1, to cd/m2. Below 0 it goes on, mirrored. */
static float
pq_to_light(float value)
{
	const float root = powf(std::min(fabsf(value), 1.0f), 32 / 2523.0f);
	const float light = powf(std::max(root - 0.8359375f, 0.0f)
		/ (18.8515625f - 18.6875f * root), 8192 / 1305.0f) * 10000;
	return copysignf(light, value);
}


static float
light_to_pq(float light)
{
	const float root = powf(std::max(light, 0.0f) / 10000, 1305 / 8192.0f);
	return powf((0.8359375f + 18.8515625f * root) / (1 + 18.6875f * root),
		2523 / 32.0f);
}


/*!	HLG, 0 to 1, to the light of the scene, 0 to 1. */
static float
hlg_to_scene(float value)
{
	const float a = 0.17883277;
	const float b = 0.28466892;
	const float c = 0.55991073;
	const float size = std::min(fabsf(value), 1.0f);
	return copysignf(size <= 0.5f ? size * size / 3
		: (expf((size - c) / a) + b) / 12, value);
}


/*!	The EETF of BT.2390 for a screen with black at 0. */
static float
press_together(float pq, float sourcePeak, float targetPeak)
{
	const float most = targetPeak / sourcePeak;
	const float value = std::min(pq / sourcePeak, 1.0f);
	const float knee = 1.5f * most - 0.5f;
	if (most >= 1 || value <= knee)
		return std::min(pq, targetPeak);
	const float t = (value - knee) / (1 - knee);
	const float t2 = t * t;
	const float t3 = t2 * t;
	return ((2 * t3 - 3 * t2 + 1) * knee
		+ (t3 - 2 * t2 + t) * (1 - knee)
		+ (-2 * t3 + 3 * t2) * most) * sourcePeak;
}


static void
invert(const double m[3][3], double result[3][3])
{
	const double determinant
		= m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
		- m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
		+ m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) {
			const int a = (j + 1) % 3, b = (j + 2) % 3;
			const int c = (i + 1) % 3, d = (i + 2) % 3;
			result[i][j] = (m[a][c] * m[b][d] - m[a][d] * m[b][c])
				/ determinant;
		}
	}
}


/*!	From red, green and blue light to X, Y and Z (SMPTE RP 177). */
static void
primaries_to_xyz(const float primaries[4][2], double result[3][3])
{
	double columns[3][3];
	for (int i = 0; i < 3; i++) {
		const double x = primaries[i][0], y = primaries[i][1];
		columns[0][i] = x / y;
		columns[1][i] = 1;
		columns[2][i] = (1 - x - y) / y;
	}
	double inverse[3][3];
	invert(columns, inverse);
	const double x = primaries[3][0], y = primaries[3][1];
	const double white[3] = {x / y, 1, (1 - x - y) / y};
	for (int i = 0; i < 3; i++) {
		double part = 0;
		for (int j = 0; j < 3; j++)
			part += inverse[i][j] * white[j];
		for (int j = 0; j < 3; j++)
			result[j][i] = columns[j][i] * part;
	}
}


// #pragma mark -


float
hdr_peak(float screenPeak, float brightestPixel)
{
	// Files with nonsense here are common, such as 0 or 65535.
	const bool hasScreen = screenPeak >= kHDRWhite
		&& screenPeak <= kHDRMaxPeak;
	const bool hasPixel = brightestPixel >= 1 && brightestPixel <= kHDRMaxPeak;
	float peak = hasScreen ? screenPeak : kHDRDefaultPeak;
	if (hasPixel && (!hasScreen || brightestPixel < screenPeak))
		peak = brightestPixel;
	return std::max(peak, kHDRWhite);
}


void
hdr_make_table(const hdr_source& source, int16_t* table)
{
	// BT.709 has the same white (D65) as all that HDR films use.
	static const float kScreen[4][2] = {
		{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}, {0.3127, 0.3290}
	};
	double film[3][3];
	double screen[3][3];
	double back[3][3];
	primaries_to_xyz(source.primaries, film);
	primaries_to_xyz(kScreen, screen);
	invert(screen, back);
	float matrix[3][3];
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) {
			matrix[i][j] = back[i][0] * film[0][j] + back[i][1] * film[1][j]
				+ back[i][2] * film[2][j];
		}
	}

	const float peak = light_to_pq(source.hlg ? 1000 : source.peak);
	const float white = light_to_pq(kHDRWhite);
	const float step = 1.0f / (kHDRTableSize - 1);
	int16_t* target = table;
	for (int cr = 0; cr < kHDRTableSize; cr++) {
		for (int cb = 0; cb < kHDRTableSize; cb++) {
			for (int y = 0; y < kHDRTableSize; y++) {
				float light[3];
				for (int i = 0; i < 3; i++) {
					const float* row = source.toColors[i];
					// A little outside is there for the places in between.
					const float value = std::max(-0.1f, std::min(1.0f,
						row[0] * y * step + row[1] * cb * step
							+ row[2] * cr * step + row[3]));
					light[i] = source.hlg ? hlg_to_scene(value)
						: pq_to_light(value);
				}
				if (source.hlg) {
					// The curve of a screen of 1000 cd/m2.
					const float scene = std::max(0.2627f * light[0]
						+ 0.6780f * light[1] + 0.0593f * light[2], 0.000001f);
					const float gain = 1000 * powf(scene, 0.2);
					for (int i = 0; i < 3; i++)
						light[i] *= gain;
				}

				// Each of the three by itself: a very bright color gets
				// nearer to white, as on film, and there are no edges in the
				// table.
				for (int i = 0; i < 3; i++) {
					light[i] = copysignf(pq_to_light(press_together(
						light_to_pq(fabsf(light[i])), peak, white))
							/ kHDRWhite, light[i]);
				}
				// A grey is exactly that, whatever the rounding does.
				const float most = std::max(light[0],
					std::max(light[1], light[2]));
				const float least = std::min(light[0],
					std::min(light[1], light[2]));
				const bool grey = most - least <= 0.001f * most;
				for (int i = 2; i >= 0; i--) {
					const float color = grey ? most
						: matrix[i][0] * light[0] + matrix[i][1] * light[1]
							+ matrix[i][2] * light[2];
					const float number = copysignf(powf(fabsf(color),
						1 / 2.4f), color);
					*target++ = (int16_t)lrintf(std::max(-1.0f,
						std::min(2.0f, number)) * kHDRTableOne);
				}
				*target++ = kHDRTableOne;
			}
		}
	}
}


// #pragma mark - pictures


namespace {


/*!	One row of a picture. */
struct Row {
	const uint8_t*	luma;
	const uint8_t*	cb;
	const uint8_t*	cr;
	int				up;
	int				mask;
	int				chromaStep;
	int				chromaShift;

	Row(const hdr_planes& planes, int y)
		:
		luma(planes.data[0] + (ptrdiff_t)y * planes.bytesPerRow[0]),
		cb(NULL),
		cr(NULL),
		up(16 - planes.depth - planes.shift),
		mask(((1 << planes.depth) - 1) << (16 - planes.depth)),
		chromaStep(planes.chromaStep),
		chromaShift(planes.chromaShiftX)
	{
		if (planes.data[1] != NULL) {
			const ptrdiff_t line = y >> planes.chromaShiftY;
			cb = planes.data[1] + line * planes.bytesPerRow[1];
			cr = planes.data[2] + line * planes.bytesPerRow[2];
		}
	}

	/*!	A number as one of 16 bits. A damaged file does not get outside of the
		table.
	*/
	template<typename Sample>
	int Get(const uint8_t* row, int x) const
	{
		return ((const Sample*)row)[x] << up & mask;
	}
};


/*!	Which place of the table is at or before a number of 16 bits. */
inline int
place_of(int value)
{
	return value >> (16 - kHDRTableBits);
}


/*!	How far it is from there to the next place, in "bits" bits. */
inline int
part_of(int value, int bits)
{
	return value >> (16 - kHDRTableBits - bits) & ((1 << bits) - 1);
}


/*!	The mean of the eight places around a color. */
struct PlainMixer {
	const int16_t*	corner[4];
	int				weight[4];

	PlainMixer()
		:
		corner(),
		weight()
	{
	}

	void SetColor(const int16_t* place, int cb, int cr)
	{
		const int one = 1 << kChromaBits;
		corner[0] = place;
		corner[1] = place + kHDRTableSize * 4;
		corner[2] = place + kHDRTableSize * kHDRTableSize * 4;
		corner[3] = corner[2] + kHDRTableSize * 4;
		weight[0] = (one - cb) * (one - cr);
		weight[1] = cb * (one - cr);
		weight[2] = (one - cb) * cr;
		weight[3] = cb * cr;
	}

	void Mix(int place, int part, uint8_t* target) const
	{
		for (int i = 0; i < 4; i++) {
			int near = 0;
			int far = 0;
			for (int j = 0; j < 4; j++) {
				near += corner[j][place * 4 + i] * weight[j];
				far += corner[j][place * 4 + 4 + i] * weight[j];
			}
			near >>= 2 * kChromaBits;
			far >>= 2 * kChromaBits;
			const int sum = near * ((1 << kLumaBits) - part) + far * part;
			const int shift = kLumaBits + 6;
			target[i] = std::max(0, std::min(255,
				(sum + (1 << (shift - 1))) >> shift));
		}
	}
};


#ifdef __SSE2__


/*!	The same numbers as PlainMixer. */
struct FastMixer {
	const int16_t*	corner[4];
	__m128i			weights[2];
	__m128i			pair;
	int				pairPlace;
		// Pixels next to each other are often between the same two places.

	FastMixer()
		:
		corner(),
		weights{_mm_setzero_si128(), _mm_setzero_si128()},
		pair(_mm_setzero_si128()),
		pairPlace(-1)
	{
	}

	void SetColor(const int16_t* place, int cb, int cr)
	{
		PlainMixer plain;
		plain.SetColor(place, cb, cr);
		for (int i = 0; i < 4; i++)
			corner[i] = plain.corner[i];
		for (int i = 0; i < 2; i++) {
			weights[i] = _mm_set1_epi32(plain.weight[2 * i]
				| plain.weight[2 * i + 1] << 16);
		}
		pairPlace = -1;
	}

	void SetPlace(int place)
	{
		// two places of Y in each
		__m128i c[4];
		for (int i = 0; i < 4; i++)
			c[i] = _mm_loadu_si128((const __m128i*)(corner[i] + place * 4));
		const __m128i near = _mm_add_epi32(
			_mm_madd_epi16(_mm_unpacklo_epi16(c[0], c[1]), weights[0]),
			_mm_madd_epi16(_mm_unpacklo_epi16(c[2], c[3]), weights[1]));
		const __m128i far = _mm_add_epi32(
			_mm_madd_epi16(_mm_unpackhi_epi16(c[0], c[1]), weights[0]),
			_mm_madd_epi16(_mm_unpackhi_epi16(c[2], c[3]), weights[1]));
		const __m128i both = _mm_packs_epi32(
			_mm_srai_epi32(near, 2 * kChromaBits),
			_mm_srai_epi32(far, 2 * kChromaBits));
		pair = _mm_unpacklo_epi16(both, _mm_srli_si128(both, 8));
		pairPlace = place;
	}

	void Mix(int place, int part, uint8_t* target)
	{
		if (place != pairPlace)
			SetPlace(place);
		const __m128i sum = _mm_madd_epi16(pair,
			_mm_set1_epi32(((1 << kLumaBits) - part) | part << 16));
		const int shift = kLumaBits + 6;
		const __m128i words = _mm_srai_epi32(_mm_add_epi32(sum,
			_mm_set1_epi32(1 << (shift - 1))), shift);
		const __m128i shorts = _mm_packs_epi32(words, words);
		*(int32_t*)target = _mm_cvtsi128_si32(
			_mm_packus_epi16(shorts, shorts));
	}
};


#endif	// __SSE2__


template<typename Mixer, typename Sample>
void
convert_row(const int16_t* table, const Row& row, int width, uint8_t* target)
{
	Mixer mixer;
	int last = -1;
	for (int x = 0; x < width; x++) {
		const int chroma = row.cb != NULL ? x >> row.chromaShift : 0;
		if (chroma != last) {
			last = chroma;
			int cb = 0x8000;
			int cr = cb;
			if (row.cb != NULL) {
				cb = row.Get<Sample>(row.cb, chroma * row.chromaStep);
				cr = row.Get<Sample>(row.cr, chroma * row.chromaStep);
			}
			mixer.SetColor(table + (place_of(cr) * kHDRTableSize
					+ place_of(cb)) * kHDRTableSize * 4,
				part_of(cb, kChromaBits), part_of(cr, kChromaBits));
		}
		const int luma = row.Get<Sample>(row.luma, x);
		mixer.Mix(place_of(luma), part_of(luma, kLumaBits), target + x * 4);
	}
}


template<typename Mixer>
void
convert(const int16_t* table, const hdr_planes& planes, int width, int first,
	int end, uint8_t* target, int bytesPerRow)
{
	for (int y = first; y < end; y++) {
		const Row row(planes, y);
		uint8_t* line = target + (ptrdiff_t)y * bytesPerRow;
		if (planes.depth > 8)
			convert_row<Mixer, uint16_t>(table, row, width, line);
		else
			convert_row<Mixer, uint8_t>(table, row, width, line);
	}
}


}	// namespace


void
hdr_convert(const int16_t* table, const hdr_planes& planes, int width,
	int first, int end, uint8_t* target, int bytesPerRow)
{
#ifdef __SSE2__
	convert<FastMixer>(table, planes, width, first, end, target, bytesPerRow);
#else
	convert<PlainMixer>(table, planes, width, first, end, target, bytesPerRow);
#endif
}


void
hdr_convert_plain(const int16_t* table, const hdr_planes& planes, int width,
	int first, int end, uint8_t* target, int bytesPerRow)
{
	convert<PlainMixer>(table, planes, width, first, end, target, bytesPerRow);
}
