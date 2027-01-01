/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Inside libr5graphics.so: what the BVideoPicture objects of one picture
 * share.
 */
#ifndef VIDEO_PICTURE_PRIVATE_H
#define VIDEO_PICTURE_PRIVATE_H


#include <VideoPicture.h>

#include "DecoderPicture.h"


namespace BGraphicsKit {


class BVideoPicture::Private {
public:
			int32				references;
			int64				number;
									// each picture has another one
			BPrivate::media::decoder_picture picture;
};


} // namespace BGraphicsKit


#endif	// VIDEO_PICTURE_PRIVATE_H
