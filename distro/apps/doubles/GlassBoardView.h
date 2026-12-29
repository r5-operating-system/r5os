/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A game board of glass tiles, shared by Doubles and Sudoku (docs/design/
 * SUDOKU.md, "Owner's rule"). With Vulkan a render thread draws the
 * scene on the view's surface and waits while nothing moves; without it
 * the view draws the same scene itself, without the light (docs/design/
 * DOUBLES.md, "Without a GPU"). A game derives from it, builds its scene
 * in BuildScene() and handles its own input. A scene and its input count in
 * the units of the view; the finished quads and the atlas get the pixels of
 * the screen here, for every game (docs/design/SCALING.md).
 */
#ifndef GLASS_BOARD_VIEW_H
#define GLASS_BOARD_VIEW_H


#include <Locker.h>
#include <Messenger.h>
#include <View.h>

#include <atomic>
#include <vector>

#include "Atlas.h"
#include "GlassTiles.h"


class BBitmap;
class BMessageRunner;
class VulkanRenderer;


enum {
	kMsgFrame = 'dfrm',
		// the next frame of the BView fallback
	kMsgRendererFailed = 'drfl',
		// from the render thread: Vulkan cannot draw, use the fallback
	kMsgRendererStopped = 'drst'
		// to the renderer target: the render thread let go of the surface
};


class GlassBoardView : public BView {
public:
								GlassBoardView(const char* name,
									const char* logName);
	virtual						~GlassBoardView();

			// Gets kMsgRendererStopped.
			void				SetRendererTarget(BMessenger target);

			// Starts the render thread; the window must be shown.
			void				StartRendering();
			// Asks the render thread to stop. Returns true when there is
			// none; otherwise the target gets kMsgRendererStopped once the
			// surface is let go, and calls JoinRenderThread().
			bool				StopRendering();
			void				JoinRenderThread();
			bool				UsesVulkan() const;
			void				SetMinimized(bool minimized);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);

protected:
			// The scene at `now`, with the scene locked; from the render
			// thread or from Draw(). Returns whether the next frame looks
			// different.
	virtual	SceneState			BuildScene(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads) = 0;
			// The size of the view in units, or the theme, changed; with
			// the scene locked.
	virtual	void				SceneSizeChanged(float width,
									float height) = 0;
	virtual	void				SceneColorsChanged(bool dark,
									rgb_color panel) = 0;

			bool				LockScene();
			void				UnlockScene();
			// Draws the next frame soon.
			void				WakeScene();
			// The destructor of a derived class calls this first, so the
			// render thread never builds a scene that is being destroyed.
			void				StopAndJoin();

private:
	static	int32				_RenderThread(void* data);
			void				_Render();
			void				_RenderLoop(VulkanRenderer& renderer);
			void				_UpdateColors();
			void				_SetSceneSize(float width, float height);
			// The next frame gets a new swapchain and a new buffer.
			void				_ScreenChanged();
			void				_ScheduleFrame(SceneState state);
			void				_DrawSoftware(BView* view,
									const std::vector<Quad>& quads);

			BMessenger			fRendererTarget;
			BLocker				fSceneLock;
			Atlas				fAtlas;
			rgb_color			fPanel;
			float				fSceneWidth;
			float				fSceneHeight;
				// in units; with the scene locked
			const char*			fLogName;

			thread_id			fThread;
			sem_id				fWake;
			std::atomic<bool>	fStop;
			std::atomic<bool>	fVulkan;
			std::atomic<bool>	fSoftware;
			std::atomic<bool>	fMinimized;
			std::atomic<uint32>	fResized;

			BMessageRunner*		fFrameRunner;
			BBitmap*			fBuffer;
				// the BView fallback draws a frame here first
			std::vector<Quad>	fSoftwareQuads;
			float				fSoftwareScale;
				// pixels to a unit in the fallback, or 0 when the window has
				// to be asked
};


#endif	// GLASS_BOARD_VIEW_H
