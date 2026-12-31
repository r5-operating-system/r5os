/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The colors of HDR films on an ordinary screen (HDRColors.cpp of the FFmpeg
 * add-on): known values from the standards, the whole way in double precision
 * for random colors, and the fast way against the plain one. Run by
 * scripts/quality/host-tests.py.
 *
 * With --time it measures one picture of 1080p and one of 4K instead; compile
 * with -O2 and without sanitizers for that.
 */
#include "HDRColors.h"
#include "HDRColors.cpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <string>
#include <vector>


static int sFailed;


static void
check(bool good, const std::string& what)
{
	if (!good) {
		printf("FAIL %s\n", what.c_str());
		sFailed++;
	}
}


// #pragma mark - the standards, in double


/*!	BT.2100, table 4: cd/m2 to PQ. */
static double
pq(double light)
{
	const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128;
	const double c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32, c3 = 2392.0 / 4096 * 32;
	const double y = pow(light / 10000, m1);
	return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}


static double
pq_inverse(double value)
{
	const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128;
	const double c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32, c3 = 2392.0 / 4096 * 32;
	const double y = pow(value, 1 / m2);
	return 10000 * pow(std::max(y - c1, 0.0) / (c2 - c3 * y), 1 / m1);
}


/*!	BT.2100, table 5: one HLG value to the light of the scene. */
static double
hlg_inverse(double value)
{
	const double a = 0.17883277, b = 1 - 4 * a, c = 0.5 - a * log(4 * a);
	return value <= 0.5 ? value * value / 3 : (exp((value - c) / a) + b) / 12;
}


/*!	BT.2390, 5.4.1, with black at 0. */
static double
eetf(double light, double peak)
{
	if (peak <= 203)
		return std::min(light, 203.0);
	const double e1 = std::min(pq(light) / pq(peak), 1.0);
	const double most = pq(203) / pq(peak);
	const double knee = 1.5 * most - 0.5;
	double e2 = e1;
	if (e1 >= knee) {
		const double t = (e1 - knee) / (1 - knee);
		e2 = (2 * t * t * t - 3 * t * t + 1) * knee + (t * t * t - 2 * t * t + t) * (1 - knee)
			+ (-2 * t * t * t + 3 * t * t) * most;
	}
	return pq_inverse(e2 * pq(peak));
}


struct Color {
	double	c[3];
};


/*!	Red, green and blue of an HDR film of BT.2020 to numbers from 0 to 255. */
static Color
expected(const Color& film, bool hlg, double peak)
{
	Color light;
	for (int i = 0; i < 3; i++)
		light.c[i] = hlg ? hlg_inverse(film.c[i]) : pq_inverse(film.c[i]);
	if (hlg) {
		peak = 1000;
		const double scene = 0.2627 * light.c[0] + 0.6780 * light.c[1] + 0.0593 * light.c[2];
		for (double& c : light.c)
			c *= 1000 * pow(scene, 0.2);
	}
	for (double& c : light.c)
		c = eetf(c, peak) / 203;
	// BT.2407, 2.2 (and the inverse of BT.2087)
	const double matrix[3][3] = {
		{1.660491, -0.587641, -0.072850},
		{-0.124550, 1.132900, -0.008349},
		{-0.018151, -0.100579, 1.118730}
	};
	Color result;
	for (int i = 0; i < 3; i++) {
		double sum = 0;
		for (int j = 0; j < 3; j++)
			sum += matrix[i][j] * light.c[j];
		result.c[i] = 255 * pow(std::min(std::max(sum, 0.0), 1.0), 1 / 2.4);
	}
	return result;
}


// #pragma mark - pictures of one row


static const float kBT2020[4][2] = {{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046},
	{0.3127, 0.3290}};


/*!	Y, Cb and Cr of BT.2020 in the limited range. */
static hdr_source
make_source(bool hlg, float peak)
{
	hdr_source source = {};
	source.hlg = hlg;
	source.peak = peak;
	memcpy(source.primaries, kBT2020, sizeof(kBT2020));
	const double y = 256 / 219.0, c = 256 / 224.0;
	const double kr = 0.2627, kb = 0.0593, kg = 1 - kr - kb;
	const double colors[3][2] = {{0, 2 * (1 - kr)},
		{-2 * kb * (1 - kb) / kg, -2 * kr * (1 - kr) / kg}, {2 * (1 - kb), 0}};
	for (int i = 0; i < 3; i++) {
		source.toColors[i][0] = y;
		source.toColors[i][1] = colors[i][0] * c;
		source.toColors[i][2] = colors[i][1] * c;
		source.toColors[i][3] = -16 / 219.0 - (colors[i][0] + colors[i][1]) * c / 2;
	}
	return source;
}


struct Row444 {
	std::vector<uint16_t>	planes[3];

	void Add(double y, double cb, double cr)
	{
		planes[0].push_back(lrint(y));
		planes[1].push_back(lrint(cb));
		planes[2].push_back(lrint(cr));
	}

	/*!	The red, green and blue that the rounded numbers stand for. */
	Color Film(size_t at) const
	{
		const double y = (planes[0][at] - 64) / 876.0;
		const double cb = (planes[1][at] - 512) / 896.0, cr = (planes[2][at] - 512) / 896.0;
		const double kr = 0.2627, kb = 0.0593, kg = 1 - kr - kb;
		Color film = {{y + 2 * (1 - kr) * cr, 0, y + 2 * (1 - kb) * cb}};
		film.c[1] = (y - kr * film.c[0] - kb * film.c[2]) / kg;
		return film;
	}

	void AddFilm(const Color& film)
	{
		const double y = 0.2627 * film.c[0] + 0.6780 * film.c[1] + 0.0593 * film.c[2];
		Add(64 + 876 * y, 512 + 896 * (film.c[2] - y) / 1.8814,
			512 + 896 * (film.c[0] - y) / 1.4746);
	}

	std::vector<uint8_t> Convert(const int16_t* table) const
	{
		hdr_planes source = {};
		for (int i = 0; i < 3; i++)
			source.data[i] = (const uint8_t*)planes[i].data();
		source.chromaStep = 1;
		source.depth = 10;
		std::vector<uint8_t> result(planes[0].size() * 4);
		hdr_convert(table, source, planes[0].size(), 0, 1, result.data(), 0);
		return result;
	}
};


static void
test_known_values()
{
	// BT.2408, table 1: PQ and HLG of the same light
	check(fabs(pq(203) - 0.58) < 0.002 && fabs(pq(100) - 0.508) < 0.001
		&& fabs(pq(1000) - 0.752) < 0.001, "the test itself");

	std::vector<int16_t> table(kHDRTableCount);
	const struct {
		bool	hlg;
		float	peak;
		double	percent;
		double	light;
			// what an ordinary film with white at 203 cd/m2 would have here
		int		off;
	} kKnown[] = {
		// a film that is no brighter than the screen: only the curve
		{false, 203, 0, 0, 0},
		{false, 203, 38, 26, 1},
		{false, 203, 50.8, 100, 1},
		{false, 203, 58, 203, 4},
		{false, 203, 100, 203, 0},
		// what is dark stays, also when the film has bright parts
		{false, 1000, 38, 26, 1},
		{false, 4000, 38, 26, 2},
		{false, 1000, 75.2, 203, 1},
		{false, 1000, 100, 203, 0},
		{false, 4000, 100, 203, 0},
		{false, 10000, 100, 203, 0},
		{true, 0, 0, 0, 0},
		{true, 0, 38, 26, 1},
		{true, 0, 100, 203, 0},
	};
	for (const auto& known : kKnown) {
		hdr_make_table(make_source(known.hlg, known.peak), table.data());
		Row444 row;
		row.Add(64 + 876 * known.percent / 100, 512, 512);
		const std::vector<uint8_t> pixel = row.Convert(table.data());
		const double number = 255 * pow(known.light / 203, 1 / 2.4);
		check(fabs(pixel[0] - number) <= known.off + 0.5 && pixel[0] == pixel[1]
				&& pixel[1] == pixel[2] && pixel[3] == 255,
			std::string(known.hlg ? "HLG " : "PQ ") + std::to_string(known.percent)
				+ "%, film up to " + std::to_string(known.peak) + ": "
				+ std::to_string(pixel[0]) + ", not " + std::to_string(number));
	}
}


static void
test_greys()
{
	std::vector<int16_t> table(kHDRTableCount);
	for (float peak : {0.0f, 203.0f, 400.0f, 617.0f, 1000.0f, 4000.0f, 10000.0f}) {
		const bool hlg = peak == 0;
		hdr_make_table(make_source(hlg, peak), table.data());
		Row444 row;
		for (int y = 0; y < 1024; y++)
			row.Add(y, 512, 512);
		const std::vector<uint8_t> pixels = row.Convert(table.data());
		double worst = 0;
		for (int y = 0; y < 1024; y++) {
			const uint8_t* pixel = &pixels[y * 4];
			check(pixel[0] == pixel[1] && pixel[1] == pixel[2], "a grey with a color");
			check(y == 0 || pixel[0] >= pixel[-4], "a grey that is darker than the one before");
			if (y >= 64 && y <= 940) {
				worst = std::max(worst, fabs(pixel[0]
					- expected(row.Film(y), hlg, peak).c[0]));
			}
		}
		printf("greys, %s %g: at most %.2f of 255 off\n", hlg ? "HLG" : "PQ", peak, worst);
		check(worst < (peak == 203 ? 4 : 1.5), "greys");
	}
}


static void
test_colors()
{
	std::vector<int16_t> table(kHDRTableCount);
	for (int kind = 0; kind < 4; kind++) {
		const bool hlg = kind % 2 == 1;
		const bool ordinary = kind < 2;
		hdr_make_table(make_source(hlg, 1000), table.data());
		// Colors that an ordinary screen has, such as skin, grass and sky, or
		// also the strong ones that it does not have.
		srand(1);
		Row444 row;
		for (int i = 0; i < 100000; i++) {
			const double most = pow(rand() / (double)RAND_MAX, 2) * 600;
			double light[3];
			for (double& c : light)
				c = most * (0.15 + 0.85 * rand() / RAND_MAX);
			if (ordinary) {
				// BT.2087: BT.709 in BT.2020
				const double r = light[0], g = light[1], b = light[2];
				light[0] = 0.6274 * r + 0.3293 * g + 0.0433 * b;
				light[1] = 0.0691 * r + 0.9195 * g + 0.0114 * b;
				light[2] = 0.0164 * r + 0.0880 * g + 0.8956 * b;
			}
			Color film;
			const double scene = 0.2627 * light[0] + 0.6780 * light[1] + 0.0593 * light[2];
			for (int c = 0; c < 3; c++) {
				if (!hlg) {
					film.c[c] = pq(light[c]);
					continue;
				}
				const double value = light[c] / 1000 / pow(scene / 1000, 0.2 / 1.2);
				film.c[c] = value <= 1 / 12.0 ? sqrt(3 * value)
					: 0.17883277 * log(12 * value - 0.28466892) + 0.55991073;
				film.c[c] = std::min(film.c[c], 1.0);
			}
			row.AddFilm(film);
		}
		const std::vector<uint8_t> pixels = row.Convert(table.data());
		int counts[4] = {};
		double worst = 0;
		double worstLight = 0;
		for (int i = 0; i < 100000; i++) {
			const Color right = expected(row.Film(i), hlg, 1000);
			double most = 0;
			for (int c = 0; c < 3; c++) {
				const double got = pixels[i * 4 + 2 - c];
				most = std::max(most, fabs(got - right.c[c]));
				worstLight = std::max(worstLight,
					fabs(pow(got / 255, 2.4) - pow(right.c[c] / 255, 2.4)));
			}
			worst = std::max(worst, most);
			counts[most <= 1 ? 0 : most <= 2 ? 1 : most <= 4 ? 2 : 3]++;
		}
		printf("%s, 100000 %s colors: %.1f%% within 1 of 255, %.1f%% within 2, %.2f%% within 4, "
			"at most %.1f off, %.1f%% of the light of white\n", hlg ? "HLG" : "PQ",
			ordinary ? "ordinary" : "strong", counts[0] / 1000.0,
			(counts[0] + counts[1]) / 1000.0, 100 - counts[3] / 1000.0, worst,
			worstLight * 100);
		// Where a color leaves the ones of the screen, its darkest part goes
		// to 0 between two places of the table.
		check(worstLight < (ordinary ? 0.02 : 0.08) && (!ordinary || (counts[0] + counts[1] > 95000
			&& counts[3] < 1500 && worst < 20)), "colors");
	}
}


static void
test_peak()
{
	const struct {
		float	screen;
		float	pixel;
		float	peak;
	} kPeaks[] = {{0, 0, 1000}, {4000, 0, 4000}, {1000, 600, 600}, {1000, 5000, 1000},
		{0, 5000, 5000}, {65535, 65535, 1000}, {1, 0, 1000}, {1000, 90, 203}, {NAN, NAN, 1000}};
	for (const auto& peak : kPeaks) {
		check(hdr_peak(peak.screen, peak.pixel) == peak.peak, "the peak of "
			+ std::to_string(peak.screen) + " and " + std::to_string(peak.pixel));
	}
}


/*!	All numbers that fit in the memory of a picture, also ones with too many
	bits, in each layout.
*/
static void
test_layouts()
{
	std::vector<int16_t> table(kHDRTableCount);
	hdr_make_table(make_source(false, 1000), table.data());
	srand(2);
	const int width = 67, height = 9;
	for (int depth = 8; depth <= 16; depth++) {
		for (int layout = 0; layout < 6; layout++) {
			const int bytes = depth > 8 ? 2 : 1;
			hdr_planes planes = {};
			planes.depth = depth;
			planes.shift = depth > 8 && layout % 2 == 1 ? 16 - depth : 0;
			planes.chromaShiftX = layout >= 2;
			planes.chromaShiftY = layout >= 4;
			planes.chromaStep = layout % 2 + 1;
			std::vector<uint8_t> memory[3];
			for (int i = 0; i < 3; i++) {
				const int samples = i == 0 ? width
					: ((width + (1 << planes.chromaShiftX) - 1) >> planes.chromaShiftX)
						* planes.chromaStep;
				const int rows = i == 0 ? height
					: (height + (1 << planes.chromaShiftY) - 1) >> planes.chromaShiftY;
				// exactly as much as there is, for the address sanitizer
				memory[i].resize(samples * bytes * rows);
				for (uint8_t& byte : memory[i])
					byte = rand() >> 8;
				planes.data[i] = memory[i].data();
				planes.bytesPerRow[i] = samples * bytes;
			}
			for (int grey = 0; grey < 2; grey++) {
				if (grey)
					planes.data[1] = planes.data[2] = NULL;
				std::vector<uint8_t> fast(width * height * 4);
				std::vector<uint8_t> plain(fast.size());
				hdr_convert(table.data(), planes, width, 0, height, fast.data(), width * 4);
				// in two parts, as with two threads
				hdr_convert_plain(table.data(), planes, width, 5, height, plain.data(),
					width * 4);
				hdr_convert_plain(table.data(), planes, width, 0, 5, plain.data(), width * 4);
				check(fast == plain, "layout " + std::to_string(layout) + ", "
					+ std::to_string(depth) + " bits: the fast way differs");
			}
		}
	}
}


// #pragma mark -


static double
now()
{
	timespec time;
	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
	return time.tv_sec * 1000.0 + time.tv_nsec / 1e6;
}


static void
measure()
{
	std::vector<int16_t> table(kHDRTableCount);
	double start = now();
	hdr_make_table(make_source(false, 1000), table.data());
	printf("the table: %.1f ms\n", now() - start);
	for (int width : {1920, 3840}) {
		const int height = width * 9 / 16;
		std::vector<uint16_t> luma(width * height), chroma(width * height / 2);
		for (int i = 0; i < width * height; i++)
			luma[i] = 64 + (i % width / 4 + i / width / 2 + rand() % 12) % 876;
		for (int i = 0; i < width * height / 2; i++)
			chroma[i] = 480 + (i % width / 16 + rand() % 6) % 64;
		hdr_planes planes = {};
		planes.data[0] = (const uint8_t*)luma.data();
		planes.data[1] = (const uint8_t*)chroma.data();
		planes.data[2] = (const uint8_t*)(chroma.data() + 1);
		for (int& bytes : planes.bytesPerRow)
			bytes = width * 2;
		planes.chromaStep = 2;
		planes.chromaShiftX = planes.chromaShiftY = 1;
		planes.depth = 10;
		std::vector<uint8_t> pixels(width * height * 4);
		for (bool fast : {true, false}) {
			double best = 1e9;
			for (int i = 0; i < 10; i++) {
				start = now();
				(fast ? hdr_convert : hdr_convert_plain)(table.data(), planes, width, 0, height,
					pixels.data(), width * 4);
				best = std::min(best, now() - start);
			}
			printf("%dx%d, one thread%s: %.1f ms for a picture\n", width, height,
				fast ? "" : ", without SSE2", best);
		}
	}
}


int
main(int argc, char** argv)
{
	if (argc > 1 && strcmp(argv[1], "--time") == 0) {
		measure();
		return 0;
	}
	test_known_values();
	test_greys();
	test_colors();
	test_peak();
	test_layouts();
	printf("HDR colors: %s\n", sFailed == 0 ? "ok" : "FAILED");
	return sFailed != 0;
}
