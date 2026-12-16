/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the board. GlassBoardView draws the scene, with Vulkan or
 * without (docs/design/DOUBLES.md, "Without a GPU"). Keys, swipes and
 * clicks become messages to the target.
 */
#ifndef DOUBLES_BOARD_VIEW_H
#define DOUBLES_BOARD_VIEW_H


#include <Messenger.h>

#include "GlassBoardView.h"
#include "Scene.h"


enum {
	kMsgMove = 'dmov',
		// "direction": int32, a Direction
	kMsgUndo = 'dund',
	kMsgCardChoice = 'dcrd'
		// "choice": int32, the button of the card (0 the first)
};


class BoardView : public GlassBoardView {
public:
								BoardView();
	virtual						~BoardView();

			// Gets the moves, the card choices and kMsgRendererStopped.
			void				SetTarget(BMessenger target);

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

protected:
	virtual	SceneState			BuildScene(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);
	virtual	void				SceneSizeChanged(float width, float height);
	virtual	void				SceneColorsChanged(bool dark,
									rgb_color panel);

private:
			void				_SendMove(Direction direction);
			void				_SendCardChoice(int32 choice);

			BMessenger			fTarget;
			BoardScene			fScene;

			bool				fPressed;
			BPoint				fPressPoint;
			float				fWheelX;
			float				fWheelY;
			bool				fWheelUsed;
};


#endif	// DOUBLES_BOARD_VIEW_H
