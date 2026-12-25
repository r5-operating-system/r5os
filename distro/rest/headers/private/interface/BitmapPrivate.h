/*
 * Copyright 2006, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */
#ifndef _BITMAP_PRIVATE_H
#define _BITMAP_PRIVATE_H


#include <Bitmap.h>
#include <OS.h>


// This structure is placed in the client/server shared memory area.

struct overlay_client_data {
	sem_id	lock;
	uint8*	buffer;
};


void reconnect_bitmaps_to_app_server();


class BBitmap::Private {
public:
								Private(BBitmap* bitmap);
			void				ReconnectToAppServer();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Display scaling (docs/design/SCALING.md, phase 3). A sharp
			// picture is the same picture with more pixels; app_server draws
			// it in the bitmap's place on a scaled screen. A copy or an
			// archive of a bitmap has none.

			// How much larger to make one: the largest scale of the screens
			// in use, 1 for a program without app_server. Read from shared
			// memory, without a message.
	static	float				SharpScale();
			// A new, empty bitmap for the sharp picture of this one, NULL
			// when it needs none: a desktop at 100 %, a program without
			// app_server, a bitmap that takes views.
			BBitmap*			CreateSharp() const;
			// Gives the bitmap its sharp picture, after both were drawn. It
			// owns `sharp` from here on, also after an error. NULL takes the
			// one it has away.
			status_t			SetSharp(BBitmap* sharp);
			// The sharp picture, NULL when there is none or the pixels of
			// the bitmap were changed since. It belongs to the bitmap.
			const BBitmap*		Sharp() const;
// SPDX-SnippetEnd
private:
			BBitmap*			fBitmap;
};

#endif // _BITMAP_PRIVATE_H
