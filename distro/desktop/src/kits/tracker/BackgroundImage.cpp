/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2000, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered trademarks
of Be Incorporated in the United States and other countries. Other brand product
names are registered trademarks or trademarks of their respective holders.
All rights reserved.
*/

//  Classes used for setting up and managing background images


#include <Bitmap.h>
#include <ControlLook.h>
#include <Node.h>
#include <StackOrHeapArray.h>
#include <TranslationKit.h>
#include <View.h>
#include <Window.h>

#include <fs_attr.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <File.h>
#include <syslog.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
#include <new>
// SPDX-SnippetEnd

#include "BackgroundImage.h"

#include "Background.h"
#include "Commands.h"
#include "PoseView.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5ServerProtocol.h>
#include <R5Wallpaper.h>

#include <new>
// SPDX-SnippetEnd


namespace BPrivate {

const char* kBackgroundImageInfo 			= B_BACKGROUND_INFO;
const char* kBackgroundImageInfoOffset 		= B_BACKGROUND_ORIGIN;
const char* kBackgroundImageInfoTextOutline	= B_BACKGROUND_TEXT_OUTLINE;
const char* kBackgroundImageInfoMode 		= B_BACKGROUND_MODE;
const char* kBackgroundImageInfoWorkspaces 	= B_BACKGROUND_WORKSPACES;
const char* kBackgroundImageInfoPath 		= B_BACKGROUND_IMAGE;

}	// namespace BPrivate


//	#pragma mark - BackgroundImage


BackgroundImage*
BackgroundImage::GetBackgroundImage(const BNode* node, bool isDesktop)
{
	attr_info info;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// GitHub #5615: a desktop without its wallpaper says why.
	status_t infoStatus = node->GetAttrInfo(kBackgroundImageInfo, &info);
	if (infoStatus != B_OK) {
		if (isDesktop) {
			syslog(LOG_INFO, "Tracker: wallpaper: no setting on the Desktop "
				"folder: %s\n", strerror(infoStatus));
		}
		return NULL;
	}
// SPDX-SnippetEnd

	BMessage container;
	BStackOrHeapArray<char, 512> buffer(info.size);
	if (!buffer.IsValid())
		return NULL;

	status_t error = node->ReadAttr(kBackgroundImageInfo, info.type, 0,
		buffer, (size_t)info.size);
	if (error == info.size)
		error = container.Unflatten(buffer, info.size);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (error != B_OK && isDesktop) {
		syslog(LOG_ERR, "Tracker: wallpaper: the setting on the Desktop "
			"folder cannot be read: %s\n",
			error < 0 ? strerror(error) : "too short");
	}
// SPDX-SnippetEnd
	if (error != B_OK)
		return NULL;

	BackgroundImage* backgroundImage = NULL;
	for (int32 index = 0; ; index++) {
		const char* path;
		uint32 workspaces = B_ALL_WORKSPACES;
		Mode mode = kTiled;
		bool textWidgetLabelOutline = false;
		BPoint offset;
		BBitmap* bitmap = NULL;

		if (container.FindString(kBackgroundImageInfoPath, index, &path)
				== B_OK) {
			bitmap = BTranslationUtils::GetBitmap(path);
			if (!bitmap)
				PRINT(("failed to load background bitmap from path\n"));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// An empty path is a plain colour. The name of a picture is the
			// person's own and stays out of the log.
			if (bitmap == NULL && isDesktop && path[0] != '\0') {
				status_t fileStatus = BFile(path, B_READ_ONLY).InitCheck();
				syslog(LOG_ERR, "Tracker: wallpaper: picture %d (%s) did not "
					"load: %s\n", (int)index,
					strcmp(path, R5_WALLPAPER_DEFAULT_PATH) == 0
						? "R5's own" : "chosen",
					fileStatus != B_OK ? strerror(fileStatus)
						: "no translator could read it");
			}
// SPDX-SnippetEnd
		} else
			break;

		if (isDesktop)
			be_control_look->SetBackgroundInfo(container);

		container.FindInt32(kBackgroundImageInfoWorkspaces, index,
			(int32*)&workspaces);
		container.FindInt32(kBackgroundImageInfoMode, index, (int32*)&mode);
		container.FindBool(kBackgroundImageInfoTextOutline, index,
			&textWidgetLabelOutline);
		container.FindPoint(kBackgroundImageInfoOffset, index, &offset);

		BackgroundImage::BackgroundImageInfo* imageInfo = new
			BackgroundImage::BackgroundImageInfo(workspaces, bitmap, mode,
				offset, textWidgetLabelOutline);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// A record without the R5 fields (Haiku, or the Backgrounds program)
		// is for every screen, with the fit of its Haiku mode.
		int32 fit = container.GetInt32(R5_BACKGROUND_FIT, index, (int32)mode);
		if (!r5_wallpaper_valid_fit(fit))
			fit = (int32)mode;
		imageInfo->fR5Fit = fit;
		const char* screen = NULL;
		if (container.FindString(R5_BACKGROUND_SCREEN, index, &screen) == B_OK
			&& screen != NULL)
			imageInfo->fR5Screen = screen;
// SPDX-SnippetEnd

		if (backgroundImage == NULL)
			backgroundImage = new BackgroundImage(node, isDesktop);

		backgroundImage->Add(imageInfo);
	}

	return backgroundImage;
}


BackgroundImage::BackgroundImageInfo::BackgroundImageInfo(uint32 workspaces,
	BBitmap* bitmap, Mode mode, BPoint offset, bool textWidgetOutline)
	:
	fWorkspace(workspaces),
	fBitmap(bitmap),
	fMode(mode),
	fOffset(offset),
	fTextWidgetOutline(textWidgetOutline),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fR5Fit((int32)mode)
// SPDX-SnippetEnd
{
}


BackgroundImage::BackgroundImageInfo::~BackgroundImageInfo()
{
	delete fBitmap;
}


BackgroundImage::BackgroundImage(const BNode* node, bool desktop)
	:
	fIsDesktop(desktop),
	fDefinedByNode(*node),
	fView(NULL),
	fShowingBitmap(NULL),
	fBitmapForWorkspaceList(1),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fR5Screens(NULL),
	fR5ScreenCount(0)
// SPDX-SnippetEnd
{
}


BackgroundImage::~BackgroundImage()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	delete[] fR5Screens;
// SPDX-SnippetEnd
}


void
BackgroundImage::Add(BackgroundImageInfo* info)
{
	fBitmapForWorkspaceList.AddItem(info);
}


void
BackgroundImage::Show(BView* view, int32 workspace)
{
	fView = view;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fIsDesktop && fR5ScreenCount > 0) {
		_R5ShowScreens(workspace);
		return;
	}
// SPDX-SnippetEnd

	BackgroundImageInfo* info = ImageInfoForWorkspace(workspace);
	if (info) {
		BPoseView* poseView = dynamic_cast<BPoseView*>(fView);
		if (poseView != NULL)
			poseView->SetWidgetTextOutline(info->fTextWidgetOutline);

		Show(info, fView);
	}
}


void
BackgroundImage::Show(BackgroundImageInfo* info, BView* view)
{
	BPoseView* poseView = dynamic_cast<BPoseView*>(view);
	if (poseView != NULL)
		poseView->SetWidgetTextOutline(info->fTextWidgetOutline);

	if (info->fBitmap == NULL) {
		view->ClearViewBitmap();
		view->Invalidate();
		fShowingBitmap = info;
		return;
	}
	BRect viewBounds(view->Bounds());
	BRect bitmapBounds(info->fBitmap->Bounds());
	BRect destinationBitmapBounds(bitmapBounds);

	uint32 options = 0;
	uint32 followFlags = B_FOLLOW_TOP | B_FOLLOW_LEFT;

	// figure out the display mode and the destination bounds for the bitmap
	switch (info->fMode) {
		case kCentered:
			if (fIsDesktop) {
				destinationBitmapBounds.OffsetBy(
					(viewBounds.Width() - bitmapBounds.Width()) / 2,
					(viewBounds.Height() - bitmapBounds.Height()) / 2);
				break;
			}
			// else fall thru
		case kScaledToFit:
			if (fIsDesktop) {
				if (BRectRatio(destinationBitmapBounds)
						>= BRectRatio(viewBounds)) {
					float overlap = BRectHorizontalOverlap(viewBounds,
						destinationBitmapBounds);
					destinationBitmapBounds.Set(-overlap, 0,
						viewBounds.Width() + overlap, viewBounds.Height());
				} else {
					float overlap = BRectVerticalOverlap(viewBounds,
						destinationBitmapBounds);
					destinationBitmapBounds.Set(0, -overlap,
						viewBounds.Width(), viewBounds.Height() + overlap);
				}
				followFlags = B_FOLLOW_ALL;
				options |= B_FILTER_BITMAP_BILINEAR;
				break;
			}
			// else fall thru
		case kAtOffset:
			if (!fIsDesktop && poseView != NULL)
				destinationBitmapBounds.OffsetTo(poseView->Extent().LeftTop() + info->fOffset);
			else
				destinationBitmapBounds.OffsetTo(info->fOffset);
			break;

		case kTiled:
			if (fIsDesktop) {
				destinationBitmapBounds.OffsetBy(
					(viewBounds.Width() - bitmapBounds.Width()) / 2,
					(viewBounds.Height() - bitmapBounds.Height()) / 2);
			} else if (poseView != NULL) {
				// tile from top left of window even if scrolled over
				destinationBitmapBounds.OffsetTo(poseView->Extent().LeftTop());
			}
			options |= B_TILE_BITMAP;
			break;
	}

	// switch to the bitmap and force a redraw
	view->SetViewBitmap(info->fBitmap, bitmapBounds, destinationBitmapBounds,
		followFlags, options);
	view->Invalidate();
	fShowingBitmap = info;
}


float
BackgroundImage::BRectRatio(BRect rect)
{
	return rect.Width() / rect.Height();
}


float
BackgroundImage::BRectHorizontalOverlap(BRect hostRect, BRect resizedRect)
{
	return ((hostRect.Height() / resizedRect.Height() * resizedRect.Width())
		- hostRect.Width()) / 2;
}


float
BackgroundImage::BRectVerticalOverlap(BRect hostRect, BRect resizedRect)
{
	return ((hostRect.Width() / resizedRect.Width() * resizedRect.Height())
		- hostRect.Height()) / 2;
}


void
BackgroundImage::Remove()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The other screens' views; the first one is fView and follows below.
	for (int32 index = 1; index < fR5ScreenCount; index++) {
		fR5Screens[index].view->ClearViewBitmap();
		fR5Screens[index].view->Invalidate();
	}
// SPDX-SnippetEnd
	if (fShowingBitmap != NULL) {
		fView->ClearViewBitmap();
		fView->Invalidate();
		BPoseView* poseView = dynamic_cast<BPoseView*>(fView);
		// make sure text widgets draw the default way, erasing
		// their background
		if (poseView != NULL)
			poseView->SetWidgetTextOutline(true);
	}

	fShowingBitmap = NULL;
}


BackgroundImage::BackgroundImageInfo*
BackgroundImage::ImageInfoForWorkspace(int32 workspace) const
{
	uint32 workspaceMask = 1;

	for ( ; workspace; workspace--)
		workspaceMask *= 2;

	int32 count = fBitmapForWorkspaceList.CountItems();

	// do a simple lookup for the most likely candidate bitmap -
	// pick the imageInfo that is only defined for this workspace over one
	// that supports multiple workspaces
	BackgroundImageInfo* result = NULL;
	for (int32 index = 0; index < count; index++) {
		BackgroundImageInfo* info = fBitmapForWorkspaceList.ItemAt(index);
		if (info->fWorkspace == workspaceMask)
			return info;

		if (info->fWorkspace & workspaceMask)
			result = info;
	}

	return result;
}


void
BackgroundImage::WorkspaceActivated(BView* view, int32 workspace, bool state)
{
	if (!fIsDesktop) {
		// we only care for desktop bitmaps
		return;
	}

	if (!state) {
		// we only care comming into a new workspace, not leaving one
		return;
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fR5ScreenCount > 0) {
		fView = view;
		_R5ShowScreens(workspace);
		return;
	}
// SPDX-SnippetEnd

	BackgroundImageInfo* info = ImageInfoForWorkspace(workspace);
	if (info != fShowingBitmap) {
		if (info != NULL)
			Show(info, view);
		else {
			BPoseView* poseView = dynamic_cast<BPoseView*>(view);
			if (poseView != NULL)
				poseView->SetWidgetTextOutline(true);

			view->ClearViewBitmap();
			view->Invalidate();
		}

		fShowingBitmap = info;
	}
}


void
BackgroundImage::ScreenChanged(BRect, color_space)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fIsDesktop && fR5ScreenCount > 0) {
		_R5ShowScreens(current_workspace());
		return;
	}
// SPDX-SnippetEnd
	if (!fIsDesktop || fShowingBitmap == NULL || fShowingBitmap->fBitmap == NULL)
		return;

	if (fShowingBitmap->fMode == kCentered) {
		BRect viewBounds(fView->Bounds());
		BRect bitmapBounds(fShowingBitmap->fBitmap->Bounds());
		BRect destinationBitmapBounds(bitmapBounds);
		destinationBitmapBounds.OffsetBy(
			(viewBounds.Width() - bitmapBounds.Width()) / 2,
			(viewBounds.Height() - bitmapBounds.Height()) / 2);

		fView->SetViewBitmap(fShowingBitmap->fBitmap, bitmapBounds,
			destinationBitmapBounds, B_FOLLOW_NONE, 0);
		fView->Invalidate();
	}
}


BackgroundImage*
BackgroundImage::Refresh(BackgroundImage* oldBackgroundImage,
	const BNode* fromNode, bool desktop, BPoseView* poseView)
{
	if (oldBackgroundImage != NULL) {
		oldBackgroundImage->Remove();
		delete oldBackgroundImage;
	}

	BackgroundImage* backgroundImage = GetBackgroundImage(fromNode, desktop);
	if (backgroundImage != NULL && poseView != NULL && poseView->ViewMode() != kListMode)
		backgroundImage->Show(poseView, current_workspace());

	return backgroundImage;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
BackgroundImage::R5SetScreens(BView* const* views, const BRect* frames,
	const BString* keys, int32 count)
{
	delete[] fR5Screens;
	fR5Screens = NULL;
	fR5ScreenCount = 0;
	if (views == NULL || frames == NULL || keys == NULL || count <= 0)
		return;
	fR5Screens = new(std::nothrow) R5Screen[count];
	if (fR5Screens == NULL)
		return;
	for (int32 index = 0; index < count; index++) {
		fR5Screens[index].view = views[index];
		fR5Screens[index].frame = frames[index];
		fR5Screens[index].key = keys[index];
	}
	fR5ScreenCount = count;
}


/*!	The record for \a key on \a workspace: one for that screen before one
	for every screen, and one for this workspace alone before one for more
	workspaces (as ImageInfoForWorkspace()). An empty \a key asks for the
	record for every screen.
*/
BackgroundImage::BackgroundImageInfo*
BackgroundImage::_R5InfoFor(int32 workspace, const BString& key) const
{
	uint32 workspaceMask = 1;
	for ( ; workspace > 0; workspace--)
		workspaceMask *= 2;

	BackgroundImageInfo* best = NULL;
	int32 bestRank = 0;
	int32 count = fBitmapForWorkspaceList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BackgroundImageInfo* info = fBitmapForWorkspaceList.ItemAt(index);
		if ((info->fWorkspace & workspaceMask) == 0)
			continue;
		bool forScreen = info->fR5Screen.Length() > 0;
		if (forScreen && (key.Length() == 0 || info->fR5Screen != key))
			continue;
		int32 rank = (forScreen ? 2 : 0)
			+ (info->fWorkspace == workspaceMask ? 1 : 0) + 1;
		if (rank > bestRank) {
			best = info;
			bestRank = rank;
		}
	}
	return best;
}


void
BackgroundImage::_R5ShowOne(BackgroundImageInfo* info, BView* view,
	BRect frame, BRect area, bool span)
{
	if (view == NULL)
		return;
	if (info == NULL || info->fBitmap == NULL) {
		view->ClearViewBitmap();
		view->Invalidate();
		return;
	}
	int32 fit = span ? (int32)R5_WALLPAPER_SPAN : info->fR5Fit;
	BRect bitmapBounds(info->fBitmap->Bounds());
	BRect destination = r5_wallpaper_destination(bitmapBounds, area, fit,
		info->fOffset);
	// From client coordinates to the view's own.
	destination.OffsetBy(-frame.left, -frame.top);

	uint32 options = 0;
	if (fit == R5_WALLPAPER_TILE)
		options |= B_TILE_BITMAP;
	else if (fit != R5_WALLPAPER_MANUAL && fit != R5_WALLPAPER_CENTER)
		options |= B_FILTER_BITMAP_BILINEAR
			| ((uint32)fit << R5_VIEW_BITMAP_FIT_SHIFT);
	// Nothing but the picture is on the other screens, so app_server can draw
	// it in the pixels of each. The icons are on the main one.
	if (view != fR5Screens[0].view)
		options |= R5_VIEW_BITMAP_OWN_SCREEN;

	view->SetViewBitmap(info->fBitmap, bitmapBounds, destination,
		B_FOLLOW_TOP | B_FOLLOW_LEFT, options);
	view->Invalidate();
}


/*!	Every screen gets its picture: the record for its monitor key, else the
	one for every screen. With Span the record for every screen goes across
	the rectangle around all screens and each screen shows its part; what
	falls in a gap between screens is not shown.
*/
void
BackgroundImage::_R5ShowScreens(int32 workspace)
{
	if (fR5ScreenCount <= 0)
		return;

	BackgroundImageInfo* every = _R5InfoFor(workspace, BString());
	bool span = every != NULL && every->fR5Fit == R5_WALLPAPER_SPAN;
	BRect all = fR5Screens[0].frame;
	for (int32 index = 1; index < fR5ScreenCount; index++)
		all = all | fR5Screens[index].frame;

	BackgroundImageInfo* mainInfo = NULL;
	// GitHub #5615: what every screen got, once for each change. When this
	// names a picture and the screen has none, look in app_server.
	BString shown;
	for (int32 index = 0; index < fR5ScreenCount; index++) {
		R5Screen& screen = fR5Screens[index];
		BackgroundImageInfo* info = span ? every
			: _R5InfoFor(workspace, screen.key);
		if (index == 0)
			mainInfo = info;
		_R5ShowOne(info, screen.view, screen.frame,
			span ? all : screen.frame, span);

		BString line;
		line.SetToFormat("; screen %d (%s) %dx%d at %d,%d: ", (int)index,
			screen.key.String(), (int)screen.frame.IntegerWidth() + 1,
			(int)screen.frame.IntegerHeight() + 1, (int)screen.frame.left,
			(int)screen.frame.top);
		shown << line;
		if (info == NULL)
			shown << "no setting for it";
		else if (info->fBitmap == NULL)
			shown << "no picture";
		else {
			line.SetToFormat("picture %dx%d, fit %d",
				(int)info->fBitmap->Bounds().IntegerWidth() + 1,
				(int)info->fBitmap->Bounds().IntegerHeight() + 1,
				(int)(span ? (int32)R5_WALLPAPER_SPAN : info->fR5Fit));
			shown << line;
		}
	}
	// the desktop window is locked here
	static BString sLastShown;
	if (shown != sLastShown) {
		sLastShown = shown;
		syslog(LOG_INFO, "Tracker: wallpaper: %d settings, workspace %d%s\n",
			(int)fBitmapForWorkspaceList.CountItems(), (int)workspace,
			shown.String());
	}

	BPoseView* poseView = dynamic_cast<BPoseView*>(fR5Screens[0].view);
	if (poseView != NULL) {
		poseView->SetWidgetTextOutline(mainInfo != NULL
			? mainInfo->fTextWidgetOutline : true);
	}
	fView = fR5Screens[0].view;
	fShowingBitmap = mainInfo;
}
// SPDX-SnippetEnd
