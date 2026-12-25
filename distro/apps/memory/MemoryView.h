/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the board, a GlassBoardView like Doubles' and Sudoku's
 * (docs/design/PAIRS.md, "Look" and "Controls"). It shows the game the
 * window keeps and tells the window which card was chosen: a click or a
 * tap, or Space and Enter on the yellow ring that the arrows move.
 */
#ifndef MEMORY_VIEW_H
#define MEMORY_VIEW_H


#include "GlassBoardView.h"
#include "MemoryScene.h"


class MemoryIcons;


class MemoryBoardListener {
public:
	virtual						~MemoryBoardListener();

	// A card was chosen with the mouse, a finger or the keyboard.
	virtual	void				BoardChoose(int32 card) = 0;
};


class MemoryView : public GlassBoardView {
public:
								MemoryView(MemoryBoardListener* listener,
									const MemoryIcons* icons);
	virtual						~MemoryView();

			// The game is not owned. Sync() shows it as it is now; with
			// `animate`, cards that turned over flip.
			void				SetGame(const MemoryPlay::Game* game);
			void				Sync(bool animate);

			void				Match(int32 first, int32 second);
			void				Miss(int32 first, int32 second);
			void				StartParty(int32 card);
			void				FadeBoard(bool out);

			// The yellow ring: shown from the first arrow key or controller
			// push, hidden by the mouse.
			void				MoveRing(int32 dx, int32 dy);
			void				ChooseRing();

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	bool				HasHeightForWidth();
	virtual	void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);

protected:
	virtual	void				AttachedToWindow();
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

	virtual	SceneState			BuildScene(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);
	virtual	void				SceneSizeChanged(float width, float height);
	virtual	void				SceneColorsChanged(bool dark,
									rgb_color panel);

private:
								MemoryView(const MemoryView&);
			MemoryView&			operator=(const MemoryView&);

			MemoryBoardListener* fListener;
			const MemoryPlay::Game* fGame;
			MemoryScene			fScene;
			int32				fRing;
			bool				fShowRing;
};


#endif	// MEMORY_VIEW_H
