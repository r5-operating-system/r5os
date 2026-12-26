/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The photos of a camera, a heading for each day.
 */
#ifndef PHOTO_GRID_H
#define PHOTO_GRID_H


#include <String.h>
#include <View.h>

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Photo.h"


class BBitmap;


enum {
	kMsgSelectionChanged = 'pgsc'
};


float		px(float value);
	// a size at font size 12, for the size of the plain font


class PhotoGrid : public BView {
public:
								PhotoGrid();
	virtual						~PhotoGrid();

	static	BSize				ThumbnailSize();

			void				Clear();
			// "copied" has the copied_key() of what was copied before. A new
			// photo is selected.
			void				AddPhotos(const std::vector<Photo>& photos,
									const std::set<std::string>& copied);
			// The grid keeps the bitmap.
			void				SetThumbnail(int32 index, BBitmap* bitmap);
			void				SetCopied(int32 index);
			void				RemovePhoto(int32 index);
			// What stands in the middle when there are no photos.
			void				SetEmptyText(const char* title,
									const char* text);

			const Photo*		PhotoAt(int32 index) const;
			int32				CountPhotos() const;
			// A film is not called a photo.
			bool				HasFilm() const;
			bool				HasFilm(const std::vector<int32>& indices) const;
			std::vector<int32>	Selected() const;
									// in the order they are shown
			bool				IsCopied(int32 index) const;
			void				SelectAll();
			void				SelectNew();
			void				SelectNone();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 count);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				MessageReceived(BMessage* message);

private:
	struct Item {
		Photo					photo;
		std::unique_ptr<BBitmap> thumbnail;
		bool					copied;
		bool					selected;
		bool					gone;
	};
	struct Day {
		BString					title;
		BString					summary;
		float					top;
		size_t					first;
		size_t					count;
			// in fOrder
	};

			void				_Arrange();
			void				_UpdateScrollBar();
			int32				_Columns() const;
			float				_Step(orientation direction) const;
			// The place in fOrder.
			BRect				_Frame(size_t place) const;
			int32				_PlaceAt(BPoint where) const;
			const Day*			_DayAt(BPoint where) const;
			void				_DrawPhoto(size_t place);
			void				_DrawEmpty();
			void				_Select(size_t first, size_t last, bool select);
			void				_MoveTo(int32 place, bool extend);
			void				_Changed();

			std::vector<Item>	fItems;
			std::vector<int32>	fOrder;
				// the newest day first, and in a day the oldest photo
			std::vector<Day>	fDays;
			float				fHeight;
			int32				fFocus;
			int32				fAnchor;
			BString				fEmptyTitle;
			BString				fEmptyText;
};


#endif	// PHOTO_GRID_H
