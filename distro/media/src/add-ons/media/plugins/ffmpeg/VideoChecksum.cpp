/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A file of its own, because scripts/make-video-check.cpp uses it too.
 */


#include "VideoCheck.h"

#include <vector>

extern "C" {
	// Haiku has an md5.h too.
	#include "libavutil/md5.h"
	#include "mem.h"
	#include "pixdesc.h"
}


bool
VideoCheck::Checksum(const AVFrame* picture, uint8 _sum[16])
{
	const AVPixFmtDescriptor* format
		= av_pix_fmt_desc_get((AVPixelFormat)picture->format);
	AVMD5* md5 = av_md5_alloc();
	if (format == NULL || md5 == NULL) {
		av_free(md5);
		return false;
	}
	av_md5_init(md5);
	std::vector<uint8> line;
	for (int i = 0; i < format->nb_components; i++) {
		const AVComponentDescriptor& part = format->comp[i];
		const bool color = i == 1 || i == 2;
		const int width = AV_CEIL_RSHIFT(picture->width,
			color ? format->log2_chroma_w : 0);
		const int height = AV_CEIL_RSHIFT(picture->height,
			color ? format->log2_chroma_h : 0);
		const int bytes = part.depth > 8 ? 2 : 1;
		line.resize(width * bytes);
		for (int y = 0; y < height; y++) {
			const uint8* from = picture->data[part.plane]
				+ y * picture->linesize[part.plane] + part.offset;
			for (int x = 0; x < width; x++, from += part.step) {
				if (bytes == 1) {
					line[x] = *from;
					continue;
				}
				const int sample = (from[0] | from[1] << 8) >> part.shift;
				line[2 * x] = sample & 0xff;
				line[2 * x + 1] = sample >> 8;
			}
			av_md5_update(md5, line.data(), line.size());
		}
	}
	av_md5_final(md5, _sum);
	av_free(md5);
	return true;
}
