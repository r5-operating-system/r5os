/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#include "CardStripItem.h"

#include <Bitmap.h>
#include <Message.h>

#include <algorithm>
#include <new>

#include "CardStrip.h"


namespace BAppearanceKit {


static const int32 kMaxLevels = 16;


struct BCardStripItem::Data {
	BString		mark;
	bool		hasStatus;
	rgb_color	status;
	int32		levelCount;
	float		levels[kMaxLevels];
	rgb_color	levelColors[kMaxLevels];

	Data()
		:
		hasStatus(false),
		levelCount(0)
	{
		status = make_color(0, 0, 0);
	}
};


static const char* kCardStripItemClassName = "BAppearanceKit::BCardStripItem";


static BBitmap*
copy_picture(const BBitmap* picture)
{
	if (picture == NULL || !picture->IsValid())
		return NULL;
	BBitmap* copy = new(std::nothrow) BBitmap(picture);
	if (copy != NULL && !copy->IsValid()) {
		delete copy;
		copy = NULL;
	}
	return copy;
}


BCardStripItem::BCardStripItem(const char* title, const char* subtitle,
	const BBitmap* picture)
	:
	fTitle(title),
	fSubtitle(subtitle),
	fPicture(copy_picture(picture)),
	fOwner(NULL),
	fData(NULL)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


BCardStripItem::BCardStripItem(BMessage* archive)
	:
	BArchivable(archive),
	fPicture(NULL),
	fOwner(NULL),
	fData(NULL)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (archive == NULL)
		return;
	const char* text;
	if (archive->FindString("r5:title", &text) == B_OK)
		fTitle = text;
	if (archive->FindString("r5:subtitle", &text) == B_OK)
		fSubtitle = text;
	if (archive->FindString("r5:mark", &text) == B_OK)
		SetMark(text);
	rgb_color color;
	if (archive->FindColor("r5:status", &color) == B_OK)
		SetStatusColor(color);
	float levels[kMaxLevels];
	rgb_color colors[kMaxLevels];
	int32 count = 0;
	while (count < kMaxLevels
		&& archive->FindFloat("r5:level", count, &levels[count]) == B_OK
		&& archive->FindColor("r5:level_color", count, &colors[count])
			== B_OK)
		count++;
	if (count > 0)
		SetLevels(levels, colors, count);

	BMessage picture;
	if (archive->FindMessage("r5:picture", &picture) == B_OK) {
		BBitmap* bitmap = new(std::nothrow) BBitmap(&picture);
		if (bitmap != NULL && bitmap->IsValid())
			fPicture = bitmap;
		else
			delete bitmap;
	}
}


BCardStripItem::~BCardStripItem()
{
	delete fPicture;
	delete fData;
}


BArchivable*
BCardStripItem::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kCardStripItemClassName))
		return NULL;
	return new(std::nothrow) BCardStripItem(archive);
}


status_t
BCardStripItem::Archive(BMessage* archive, bool deep) const
{
	status_t status = BArchivable::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kCardStripItemClassName) != B_OK)
		status = archive->AddString("class", kCardStripItemClassName);
	if (status == B_OK)
		status = archive->AddString("r5:title", fTitle);
	if (status == B_OK)
		status = archive->AddString("r5:subtitle", fSubtitle);
	if (status == B_OK && fData != NULL) {
		if (fData->mark.Length() > 0)
			status = archive->AddString("r5:mark", fData->mark);
		if (status == B_OK && fData->hasStatus)
			status = archive->AddColor("r5:status", fData->status);
		for (int32 i = 0; status == B_OK && i < fData->levelCount; i++) {
			status = archive->AddFloat("r5:level", fData->levels[i]);
			if (status == B_OK)
				status = archive->AddColor("r5:level_color",
					fData->levelColors[i]);
		}
	}
	if (status == B_OK && deep && fPicture != NULL) {
		BMessage picture;
		status = fPicture->Archive(&picture);
		if (status == B_OK)
			status = archive->AddMessage("r5:picture", &picture);
	}
	return status;
}


void
BCardStripItem::SetTitle(const char* title)
{
	if (fTitle == title)
		return;
	fTitle = title;
	_Changed();
}


const char*
BCardStripItem::Title() const
{
	return fTitle.String();
}


void
BCardStripItem::SetSubtitle(const char* subtitle)
{
	if (fSubtitle == subtitle)
		return;
	fSubtitle = subtitle;
	_Changed();
}


const char*
BCardStripItem::Subtitle() const
{
	return fSubtitle.String();
}


void
BCardStripItem::SetPicture(const BBitmap* picture)
{
	delete fPicture;
	fPicture = copy_picture(picture);
	_Changed();
}


const BBitmap*
BCardStripItem::Picture() const
{
	return fPicture;
}


void
BCardStripItem::SetMark(const char* mark)
{
	if (!_EnsureData() || fData->mark == mark)
		return;
	fData->mark = mark;
	_ChangedSize();
}


const char*
BCardStripItem::Mark() const
{
	return fData != NULL ? fData->mark.String() : "";
}


void
BCardStripItem::SetStatusColor(rgb_color color)
{
	if (!_EnsureData())
		return;
	bool sizeChanged = !fData->hasStatus;
	fData->hasStatus = true;
	fData->status = color;
	if (sizeChanged)
		_ChangedSize();
	else
		_Changed();
}


void
BCardStripItem::ClearStatusColor()
{
	if (fData == NULL || !fData->hasStatus)
		return;
	fData->hasStatus = false;
	_ChangedSize();
}


bool
BCardStripItem::GetStatusColor(rgb_color* color) const
{
	if (fData == NULL || !fData->hasStatus)
		return false;
	if (color != NULL)
		*color = fData->status;
	return true;
}


void
BCardStripItem::SetLevels(const float* levels, const rgb_color* colors,
	int32 count)
{
	if (!_EnsureData())
		return;
	if (levels == NULL || colors == NULL || count < 0)
		count = 0;
	if (count > kMaxLevels)
		count = kMaxLevels;
	bool sizeChanged = (fData->levelCount == 0) != (count == 0);
	fData->levelCount = count;
	for (int32 i = 0; i < count; i++) {
		fData->levels[i] = std::max(0.0f, std::min(1.0f, levels[i]));
		fData->levelColors[i] = colors[i];
	}
	if (sizeChanged)
		_ChangedSize();
	else
		_Changed();
}


int32
BCardStripItem::CountLevels() const
{
	return fData != NULL ? fData->levelCount : 0;
}


float
BCardStripItem::LevelAt(int32 index) const
{
	if (fData == NULL || index < 0 || index >= fData->levelCount)
		return 0;
	return fData->levels[index];
}


rgb_color
BCardStripItem::LevelColorAt(int32 index) const
{
	if (fData == NULL || index < 0 || index >= fData->levelCount)
		return make_color(0, 0, 0);
	return fData->levelColors[index];
}


bool
BCardStripItem::_EnsureData()
{
	if (fData == NULL)
		fData = new(std::nothrow) Data;
	return fData != NULL;
}


//! A change that can make every card taller or shorter.
void
BCardStripItem::_ChangedSize()
{
	if (fOwner == NULL)
		return;
	fOwner->InvalidateLayout();
	fOwner->Invalidate();
}


bool
BCardStripItem::_HasExtras() const
{
	return fData != NULL && (fData->mark.Length() > 0 || fData->hasStatus
		|| fData->levelCount > 0);
}


void
BCardStripItem::_Changed()
{
	if (fOwner != NULL)
		fOwner->InvalidateItem(fOwner->IndexOf(this));
}


void BCardStripItem::_ReservedCardStripItem1() {}
void BCardStripItem::_ReservedCardStripItem2() {}
void BCardStripItem::_ReservedCardStripItem3() {}
void BCardStripItem::_ReservedCardStripItem4() {}


}	// namespace BAppearanceKit
