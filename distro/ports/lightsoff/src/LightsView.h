/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Lights Off, a GlassBoardView as in Doubles, Sudoku and
 * Memory: a click or a finger presses a light, the arrows move a ring and
 * the space bar presses the light in it.
 */
#ifndef LIGHTS_VIEW_H
#define LIGHTS_VIEW_H


#include <GlassBoardView.h>

#include "LightsScene.h"


enum MoveStep {
	kOneBack = 0,
	kOneForward,
	kToStart,
	kToEnd
};


class LightsListener {
public:
	virtual						~LightsListener();

	virtual	void				LightPressed(int32 index) = 0;
	// The card of a solved puzzle was clicked, or Enter was pressed.
	virtual	void				CardChosen() = 0;
	// Backspace, Home and End
	virtual	void				GoThroughMoves(MoveStep step) = 0;
};


class LightsView : public GlassBoardView {
public:
								LightsView(LightsListener* listener);
	virtual						~LightsView();

			void				ShowGame(const LightGame& game,
									bool opening);
			void				Pressed(int32 index);
			void				ShowCard(const char* title,
									const char* text, const char* action,
									bool party);
			void				HideCard();
			void				Fade(bool out);

			// The ring appears at the first push and is hidden by the
			// mouse.
			void				MoveCursor(int32 dx, int32 dy);
			void				PressCursor();

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	bool				HasHeightForWidth();
	virtual	void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);

	virtual	void				AttachedToWindow();
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

protected:
	virtual	SceneState			BuildScene(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);
	virtual	void				SceneSizeChanged(float width, float height);
	virtual	void				SceneColorsChanged(bool dark,
									rgb_color panel);

private:
								LightsView(const LightsView&);
			LightsView&			operator=(const LightsView&);

			void				_ShowCursor(bool show);
			// Whether there is a card; it is chosen once it is in view.
			bool				_ChooseCard();

			LightsListener*		fListener;
			LightsScene			fScene;
			int32				fSide;
			int32				fCursor;
			bool				fCursorShown;
			int32				fLastPressed;
};


#endif	// LIGHTS_VIEW_H
