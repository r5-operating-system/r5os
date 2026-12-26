/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Lights Off as glass quads (GlassTiles): the lights and their
 * glow, the ring of the keyboard, the card of a solved puzzle and the party.
 */
#ifndef LIGHTS_SCENE_H
#define LIGHTS_SCENE_H


#include <PartyEffect.h>
#include <String.h>

#include <vector>

#include <GlassTiles.h>

#include "LightGame.h"


class Atlas;


class LightsScene {
public:
								LightsScene();

			void				SetSize(float width, float height);
			// The corners of the theme, in units.
			void				SetLook(bool dark, float boardCorner,
									float lightCorner);

			// The lights as they are now. With `opening` they all go out
			// and come on one after the other, for a new puzzle.
			void				SetLights(int32 side, uint64 lights,
									bool opening, bigtime_t now);
			void				SetPressed(int32 index, bigtime_t now);
			// -1 shows no ring.
			void				SetCursor(int32 index);
			void				StartParty(int32 index, bigtime_t now);
			// The card over the field, from `start` on; ClearCard() takes
			// it away.
			void				SetCard(const char* title, const char* text,
									const char* action, bigtime_t start);
			void				ClearCard();
			bool				HasCard() const { return fCardStart != 0; }
			bool				IsCardShown(bigtime_t now) const;
			void				Fade(bool out, bigtime_t now);

			// The light at that point, or -1.
			int32				LightAt(float x, float y) const;

			SceneState			Build(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);

private:
			void				_Layout();
			BRect				_LightFrame(int32 index) const;
			// How far a light is on, 0 to 1.
			float				_Glow(int32 index, bigtime_t now,
									SceneState& state) const;
			bool				_Build(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads,
									SceneState& state);
			bool				_AddCard(float alpha, Atlas& atlas,
									std::vector<Quad>& quads) const;

			float				fWidth;
			float				fHeight;
			bool				fDark;
			float				fBoardCorner;
			float				fLightCorner;
			BRect				fBoard;
			float				fLightSide;
			float				fGap;

			int32				fSide;
			uint64				fLights;
			bigtime_t			fChanged[LightGame::kMaxSide
									* LightGame::kMaxSide];
				// when a light began to go on or off, or 0
			int32				fPressed;
			bigtime_t			fPressedAt;
			int32				fCursor;

			BString				fTitle;
			BString				fText;
			BString				fAction;
			bigtime_t			fCardStart;
				// 0: no card
			BGameKit::BPartyEffect fParty;
			bool				fPartying;
			bool				fFadeOut;
			bigtime_t			fFadeStart;
};


#endif	// LIGHTS_SCENE_H
