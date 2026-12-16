/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the board. With Vulkan a render thread draws the scene on the
 * view's surface and waits while nothing moves; without it the view draws
 * the same scene itself, without the light (docs/design/DOUBLES.md,
 * "Without a GPU"). Keys, swipes and clicks become messages to the target.
 */
#ifndef DOUBLES_BOARD_VIEW_H
#define DOUBLES_BOARD_VIEW_H


#include <Locker.h>
#include <Messenger.h>
#include <View.h>

#include <atomic>
#include <vector>

#include "Atlas.h"
#include "Scene.h"


class BBitmap;
class BMessageRunner;
class VulkanRenderer;


enum {
	kMsgMove = 'dmov',
		// "direction": int32, a Direction
	kMsgUndo = 'dund',
	kMsgCardChoice = 'dcrd',
		// "choice": int32, the button of the card (0 the first)
	kMsgFrame = 'dfrm',
		// the next frame of the BView fallback
	kMsgRendererFailed = 'drfl',
		// from the render thread: Vulkan cannot draw, use the fallback
	kMsgRendererStopped = 'drst'
		// to the target: the render thread let go of the surface
};


class BoardView : public BView {
public:
								BoardView();
	virtual						~BoardView();

			void				SetTarget(BMessenger target);

			// Starts the render thread; the window must be shown.
			void				StartRendering();
			// Asks the render thread to stop. Returns true when there is
			// none; otherwise the target gets kMsgRendererStopped once the
			// surface is let go, and calls JoinRenderThread().
			bool				StopRendering();
			void				JoinRenderThread();
			bool				UsesVulkan() const;

			// All of these lock the scene and wake the drawing.
			void				ShowBoard(const Board& board);
			void				AnimateMove(const Board& board,
									Direction direction,
									const Board::MoveResult& result,
									const TileSpawn* spawn);
			void				Nudge(Direction direction);
			void				StartParty(int32 x, int32 y, int32 value);
			bool				IsPartying();
			void				SetCardTexts(const char* won,
									const char* lost, const char* fromR5,
									const char* keepGoing,
									const char* newGame);
			void				ShowCard(CardKind kind);
			CardKind			Card();
			void				MoveCardSelection(int32 step);
			// Sends the highlighted choice of the card, as Enter does.
			void				ChooseCard();
			void				FadeBoard(bool out);
			void				SetMinimized(bool minimized);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MakeFocus(bool focus = true);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	bool				HasHeightForWidth();
	virtual	void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);

private:
	static	int32				_RenderThread(void* data);
			void				_Render();
			void				_RenderLoop(VulkanRenderer& renderer);
			void				_Wake();
			void				_UpdateColors();
			void				_ScheduleFrame(SceneState state);
			void				_SendMove(Direction direction);
			void				_SendCardChoice(int32 choice);
			void				_DrawSoftware(BView* view,
									const std::vector<Quad>& quads);

			BMessenger			fTarget;
			BLocker				fSceneLock;
			BoardScene			fScene;
			Atlas				fAtlas;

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

			bool				fPressed;
			BPoint				fPressPoint;
			float				fWheelX;
			float				fWheelY;
			bool				fWheelUsed;
};


#endif	// DOUBLES_BOARD_VIEW_H
