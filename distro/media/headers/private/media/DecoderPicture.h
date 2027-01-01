/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A decoded picture on its way from a decoder add-on to the Graphics Kit
 * (BGraphicsKit::BVideoPicture), without a copy. libmedia passes it on.
 * Programs use BVideoPicture. docs/design/VIDEO-DECODE.md, section 7.
 */
#ifndef _DECODER_PICTURE_H
#define _DECODER_PICTURE_H


#include <MediaDefs.h>


namespace BPrivate { namespace media {


enum {
	// For BMediaTrack::Perform() and Decoder::Perform(). The data is a
	// decoder_picture_request.
	B_DECODER_READ_PICTURE	= 'R5vp',

	kMaxPicturePlanes		= 3
};

// One plane of a picture: one, two or four numbers for each sample.
struct picture_plane {
	uint32		width;
	uint32		height;
		// in samples
	uint32		channels;
	uint32		bytes_per_channel;

	// In memory of the processor. NULL when the picture is on the GPU.
	const void*	data;
	uint32		bytes_per_row;

	// On the GPU: which image, and VkImageAspectFlags for its view.
	uint32		image;
	uint32		aspect;
};

// The images of a picture on the GPU, as they are now. Handles of Vulkan are
// numbers here, so that libmedia does not need its headers.
struct picture_image {
	uint64		image;
	uint64		semaphore;
	uint64		value;
		// a timeline semaphore; the image is ready at this value
	uint32		layout;
		// VkImageLayout
	uint32		access;
		// VkAccessFlags
	uint32		queue_family;
};

struct decoder_picture {
	uint32		width;
	uint32		height;
		// what is to be seen of plane 0
	uint32		left;
	uint32		top;
		// where that starts
	float		aspect;
		// of the picture on the screen, width to height
	float		shape;
		// aspect divided by the one of the first picture of the video

	uint32		plane_count;
	picture_plane planes[kMaxPicturePlanes];

	// From the numbers of a sample, 0 to 1 and in the order of the planes, to
	// red, green and blue. The last column is added.
	float		matrix[3][4];

	// Samples of plane 0 for each one of the others, and how far the first
	// one of those is from the first one of plane 0.
	float		chroma_step[2];
	float		chroma_offset[2];

	// On the GPU.
	void*		device;
		// VkDevice, or NULL for the processor
	uint32		image_count;
	// Nobody else changes or submits the images between these two. Unlock with
	// what they are after the caller's submit, or with NULL when there was
	// none.
	void		(*lock_images)(void* cookie, picture_image* images);
	void		(*unlock_images)(void* cookie, const picture_image* images);

	// Everything above stays until release(). After that, put_add_on() lets
	// the code of the decoder go.
	void		(*release)(void* cookie);
	void*		cookie;
	void		(*put_add_on)(void* addOn);
	void*		add_on;

	// For an HDR film, else NULL. Then the matrix does not make a color but the
	// place of one in this table: 0 to 1 for "table_size" places in each
	// direction, the first one next to each other. Between places it is the
	// mean. Each has blue, green, red and alpha, and "table_one" is 1.
	const int16* table;
	uint32		table_size;
	uint32		table_one;
	int64		table_number;
		// each table has another one
};

struct decoder_picture_request {
	uint32			size;
		// of this struct
	status_t		status;
		// The caller sets B_NOT_SUPPORTED. A library or a decoder that does
		// not know the request returns B_OK and leaves it like that.
	media_header	header;
	decoder_picture	picture;
};


} } // namespace BPrivate::media


#endif	// _DECODER_PICTURE_H
