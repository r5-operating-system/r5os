/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The R5 Graphics Kit, libr5graphics.so (docs/design/GRAPHICS-KIT.md).
 * BVideoView shows the pictures of a video. The GPU makes the colors and the
 * size, and nothing is copied for a picture that the GPU decoded.
 */
#ifndef _VIDEO_VIEW_H
#define _VIDEO_VIEW_H


#include <VideoPicture.h>
#include <VulkanView.h>


class BBitmap;


namespace BGraphicsKit {


/*!	The program decides when a picture is shown: it calls SetPicture() at that
	moment. The calls below work from any thread, also before the view is in a
	window. InitCheck() and ErrorCallback() are the ones of BVulkanView; after
	an error the program shows its video in another way, for example with
	BMediaTrack::ReadFrames() and a BBitmap.
*/
class BVideoView : public BVulkanView {
public:
								BVideoView(BRect frame, const char* name,
									uint32 resizingMode, uint32 flags);
								BVideoView(const char* name, uint32 flags);
									// for a layout
	virtual						~BVideoView();

			// Shows this picture until the next one. An empty one makes the
			// view black. After a lost device the view is black until there
			// is a picture of the new one.
			void				SetPicture(const BVideoPicture& picture);

			// Where the first picture of the video goes, in the view. One
			// with another shape gets black bars inside that frame. With
			// BRect(), as at the start, each picture is as large as fits.
			void				SetVideoFrame(BRect frame);
			BRect				VideoFrame() const;

			// Whether pixels go over into each other when the size is not the
			// one of the video. On at the start.
			void				SetSmooth(bool smooth);
			bool				IsSmooth() const;

			// Something over the video, such as a subtitle, with its left
			// top at this point of the view. The view makes a copy of the
			// bitmap. B_RGBA32 and B_RGB32; NULL takes it away.
			status_t			SetOverlay(const BBitmap* bitmap,
									BPoint where = B_ORIGIN);

	virtual	void				AttachedToWindow();
	virtual	void				FrameResized(float newWidth, float newHeight);
	virtual	status_t			Perform(perform_code code, void* data);

protected:
	virtual	status_t			DeviceConnected();
	virtual	void				DeviceDisconnected();
	virtual	status_t			Render(const vulkan_frame& frame);

private:
	virtual	void				_ReservedVideoView1();
	virtual	void				_ReservedVideoView2();
	virtual	void				_ReservedVideoView3();
	virtual	void				_ReservedVideoView4();

								BVideoView(const BVideoView& other);
			BVideoView&			operator=(const BVideoView& other);
				// not implemented

			class Private;
			Private*			fPrivate;
			uint32				_reserved[4];
};


} // namespace BGraphicsKit


#endif	// _VIDEO_VIEW_H
