/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of a game: a GlassBoardView with the card, the party and the
 * fade that every game has. A game draws its own things in it.
 */
#ifndef GAME_FIELD_H
#define GAME_FIELD_H


#include <PartyEffect.h>

#include <GlassBoardView.h>

#include "GameCard.h"


enum MoveStep {
	kOneBack = 0,
	kOneForward,
	kToStart
};


// Called in the window's thread, without the scene lock.
class FieldListener {
public:
	virtual						~FieldListener();

	// A move was made in the field.
	virtual	void				FieldChanged() = 0;
	// The card was clicked, or Enter or the space bar was pressed.
	virtual	void				CardChosen() = 0;
	// Backspace and Home
	virtual	void				GoThroughMoves(MoveStep step) = 0;
};


class GameField : public GlassBoardView {
public:
								// The size it likes to have, with the
								// system font at 12 points.
								GameField(const char* logName, float width,
									float height);

			void				SetListener(FieldListener* listener);

			// After a short pause, or after a party.
			void				ShowCard(const char* title,
									const char* text, const char* action,
									bool party);
			void				HideCard();
			void				Fade(bool out);

			// The first push only shows the ring; the mouse hides it.
			void				PushCursor(int32 dx, int32 dy);
			void				PushButton();

			// Sent to the window: what a field that plays by itself saw
			// happen, "events" (uint32), added up.
	enum {
		kMsgFieldEvents = 'gfev'
	};

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	void				AttachedToWindow();
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

protected:
	// Holds the scene while the game changes; the next frame is drawn when
	// it is let go.
	class Change {
	public:
		Change(GameField* field)
			:
			fField(field)
		{
			field->LockScene();
		}
		~Change()
		{
			fField->UnlockScene();
			fField->WakeScene();
		}
	private:
		GameField*		fField;
	};
	friend class Change;

			// All with the scene locked.
			// The room for the field, or its look, changed.
	virtual	void				LayoutField() = 0;
			// Draws at `now`. False when the atlas is full.
	virtual	bool				DrawField(bigtime_t now, float alpha,
									Atlas& atlas, std::vector<Quad>& quads,
									SceneState& state) = 0;

			// Without the scene lock.
			// Whether the key that is being handled is held down.
			bool				IsKeyRepeat();
			// A key that the field may use; true when it did.
	virtual	bool				FieldKey(char key);
	virtual	void				MoveCursor(int32 dx, int32 dy);
	virtual	void				PressCursor();
	virtual	void				FieldMouseDown(BPoint where,
									uint32 buttons);

			FieldListener*		Listener() const { return fListener; }
			bool				IsCursorShown() const
									{ return fCursorShown; }
			// Whether there is a card; it is chosen once it is in view, and
			// `after` that long.
			bool				ChooseCard(bigtime_t after = 0);
			bool				HasCard();

			// For LayoutField() and DrawField().
			BRect				Room() const
									{ return BRect(0, 0, fWidth, fHeight); }
			// One at 12 points.
	static	float				Unit();
			void				SetBoard(BRect board) { fBoard = board; }
			BRect				Board() const { return fBoard; }
			// For kMsgFieldEvents, from DrawField().
			void				Report(uint32 events)
									{ fEvents |= events; }
			bool				IsDark() const { return fDark; }
			float				BoardCorner() const { return fBoardCorner; }
			float				TileCorner(float side) const;

	virtual	SceneState			BuildScene(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);
	virtual	void				SceneSizeChanged(float width, float height);
	virtual	void				SceneColorsChanged(bool dark,
									rgb_color panel);

private:
								GameField(const GameField&);
			GameField&			operator=(const GameField&);

			void				_ShowCursor(bool show);
			bool				_Build(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads,
									SceneState& state);

			FieldListener*		fListener;
			float				fLikedWidth;
			float				fLikedHeight;
			float				fWidth;
			float				fHeight;
			BRect				fBoard;
			bool				fDark;
			float				fBoardCorner;
			float				fTileCorner;
			bool				fCursorShown;
			uint32				fEvents;
				// not sent yet

			GameCard			fCard;
			BGameKit::BPartyEffect fParty;
			bool				fPartying;
			bool				fFadeOut;
			bigtime_t			fFadeStart;
};


#endif	// GAME_FIELD_H
