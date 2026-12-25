// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The clip library on Haiku's clipboard. A picture has the form that
// ShowImage, Screenshot and WonderBrush use.

#include "clip.h"
#include "clip_lock_impl.h"

#include <Bitmap.h>
#include <Clipboard.h>
#include <Message.h>

#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>


namespace clip {


static const char* const kText = "text/plain";
static const char* const kBitmap = "image/bitmap";
static const format kFirstOwnFormat = 100;


static BClipboard&
system_clipboard()
{
	static BClipboard sClipboard("system");
	return sClipboard;
}


static std::vector<std::string>&
own_formats()
{
	static std::vector<std::string> sFormats;
	return sFormats;
}


static const char*
name_of(format f)
{
	if (f == text_format())
		return kText;
	if (f >= kFirstOwnFormat && f - kFirstOwnFormat < own_formats().size())
		return own_formats()[f - kFirstOwnFormat].c_str();
	return NULL;
}


// The picture on the clipboard as 32 bits per pixel, or nothing.
static std::unique_ptr<BBitmap>
clipboard_bitmap()
{
	BMessage* data = system_clipboard().Data();
	BMessage archive;
	if (data == NULL || data->FindMessage(kBitmap, &archive) != B_OK)
		return nullptr;
	const BBitmap source(&archive);
	if (source.InitCheck() != B_OK || !source.Bounds().IsValid())
		return nullptr;
	std::unique_ptr<BBitmap> result(new BBitmap(source.Bounds(),
		B_BITMAP_NO_SERVER_LINK, B_RGBA32));
	if (result->InitCheck() != B_OK
		|| result->ImportBits(&source) != B_OK) {
		return nullptr;
	}
	const color_space space = source.ColorSpace();
	if (space != B_RGBA32 && space != B_RGBA32_BIG && space != B_RGBA15
		&& space != B_RGBA15_BIG && space != B_CMAP8) {
		// The fourth byte of the others means nothing.
		uint8* bits = (uint8*)result->Bits();
		const size_t length = result->BitsLength();
		for (size_t i = 3; i < length; i += 4)
			bits[i] = 255;
	}
	return result;
}


static image_spec
spec_of(const BBitmap& bitmap)
{
	image_spec spec;
	spec.width = bitmap.Bounds().IntegerWidth() + 1;
	spec.height = bitmap.Bounds().IntegerHeight() + 1;
	spec.bits_per_pixel = 32;
	spec.bytes_per_row = bitmap.BytesPerRow();
	spec.blue_mask = 0xff;
	spec.green_mask = 0xff00;
	spec.red_mask = 0xff0000;
	spec.alpha_mask = 0xff000000;
	spec.blue_shift = 0;
	spec.green_shift = 8;
	spec.red_shift = 16;
	spec.alpha_shift = 24;
	return spec;
}


lock::impl::impl(void*)
	:
	m_locked(system_clipboard().Lock())
{
}


lock::impl::~impl()
{
	if (m_locked)
		system_clipboard().Unlock();
}


bool
lock::impl::clear()
{
	return m_locked && system_clipboard().Clear() == B_OK
		&& system_clipboard().Commit() == B_OK;
}


bool
lock::impl::is_convertible(format f) const
{
	BMessage* data = m_locked ? system_clipboard().Data() : NULL;
	if (data == NULL)
		return false;
	if (f == image_format())
		return data->HasMessage(kBitmap);
	const char* name = name_of(f);
	return name != NULL && data->HasData(name, B_MIME_TYPE);
}


bool
lock::impl::set_data(format f, const char* buffer, size_t length)
{
	BMessage* data = m_locked ? system_clipboard().Data() : NULL;
	const char* name = name_of(f);
	if (data == NULL || name == NULL || buffer == NULL)
		return false;
	data->RemoveName(name);
	return data->AddData(name, B_MIME_TYPE, buffer, length, false) == B_OK
		&& system_clipboard().Commit() == B_OK;
}


bool
lock::impl::get_data(format f, char* buffer, size_t length) const
{
	BMessage* data = m_locked ? system_clipboard().Data() : NULL;
	const char* name = name_of(f);
	const void* found;
	ssize_t size;
	if (data == NULL || name == NULL || buffer == NULL
		|| data->FindData(name, B_MIME_TYPE, &found, &size) != B_OK) {
		return false;
	}
	const size_t copied = std::min(length, (size_t)size);
	memcpy(buffer, found, copied);
	if (copied < length)
		memset(buffer + copied, 0, length - copied);
	return true;
}


size_t
lock::impl::get_data_length(format f) const
{
	BMessage* data = m_locked ? system_clipboard().Data() : NULL;
	const char* name = name_of(f);
	const void* found;
	ssize_t size;
	if (data == NULL || name == NULL
		|| data->FindData(name, B_MIME_TYPE, &found, &size) != B_OK) {
		return 0;
	}
	// get_text() reads up to a zero, which the clipboard does not have.
	return f == text_format() ? size + 1 : size;
}


bool
lock::impl::set_image(const image& image)
{
	const image_spec& spec = image.spec();
	BMessage* data = m_locked ? system_clipboard().Data() : NULL;
	if (data == NULL || !image.is_valid() || spec.bits_per_pixel != 32
		|| spec.width == 0 || spec.height == 0) {
		return false;
	}
	BBitmap bitmap(BRect(0, 0, spec.width - 1, spec.height - 1),
		B_BITMAP_NO_SERVER_LINK, B_RGBA32);
	if (bitmap.InitCheck() != B_OK)
		return false;
	for (unsigned long y = 0; y < spec.height; y++) {
		const char* from = image.data() + y * spec.bytes_per_row;
		uint8* to = (uint8*)bitmap.Bits() + y * bitmap.BytesPerRow();
		for (unsigned long x = 0; x < spec.width; x++, from += 4, to += 4) {
			uint32 pixel;
			memcpy(&pixel, from, sizeof(pixel));
			to[0] = (pixel & spec.blue_mask) >> spec.blue_shift;
			to[1] = (pixel & spec.green_mask) >> spec.green_shift;
			to[2] = (pixel & spec.red_mask) >> spec.red_shift;
			to[3] = spec.alpha_mask != 0
				? (pixel & spec.alpha_mask) >> spec.alpha_shift : 255;
		}
	}
	BMessage archive;
	data->RemoveName(kBitmap);
	return bitmap.Archive(&archive) == B_OK
		&& data->AddMessage(kBitmap, &archive) == B_OK
		&& system_clipboard().Commit() == B_OK;
}


bool
lock::impl::get_image(image& result) const
{
	if (!m_locked)
		return false;
	const std::unique_ptr<BBitmap> bitmap = clipboard_bitmap();
	if (bitmap == nullptr) {
		get_error_handler()(ErrorCode::ImageNotSupported);
		return false;
	}
	const image_spec spec = spec_of(*bitmap);
	image copy(spec);
	memcpy(copy.data(), bitmap->Bits(), spec.required_data_size());
	result = std::move(copy);
	return true;
}


bool
lock::impl::get_image_spec(image_spec& spec) const
{
	if (!m_locked)
		return false;
	const std::unique_ptr<BBitmap> bitmap = clipboard_bitmap();
	if (bitmap == nullptr)
		return false;
	spec = spec_of(*bitmap);
	return true;
}


format
register_format(const std::string& name)
{
	std::vector<std::string>& formats = own_formats();
	for (size_t i = 0; i < formats.size(); i++) {
		if (formats[i] == name)
			return kFirstOwnFormat + i;
	}
	formats.push_back(name);
	return kFirstOwnFormat + formats.size() - 1;
}


}	// namespace clip
