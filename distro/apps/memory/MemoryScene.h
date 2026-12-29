/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: what the board shows at a given moment, as Doubles' glass quads
 * (docs/design/PAIRS.md, "Look" and "Effects"). The board glass, the
 * tiles, the streak of light and the party come from GlassTiles, the code
 * Doubles and Sudoku draw with; the program icons on the faces come from
 * MemoryIcons, drawn at the size they are shown.
 */
#ifndef MEMORY_SCENE_H
#define MEMORY_SCENE_H


#include <OS.h>

#include <PartyEffect.h>

#include <vector>

#include "GlassTiles.h"
#include "MemoryPlay.h"


class Atlas;
class MemoryIcons;


// The flags of a card in a MemorySnapshot.
enum {
	kCardOpen = 0x01,
		// face up
	kCardFound = 0x02
		// part of a found pair: face up and a little lighter
};


struct MemorySnapshot {
	uint32				side;
	uint32				faces[MemoryPlay::kMaxCards];
		// the icon of each card (MemoryIcons)
	uint8				flags[MemoryPlay::kMaxCards];
	int32				ring;
		// the card with the yellow ring of the keyboard or a controller,
		// or -1
};


class MemoryScene {
public:
								MemoryScene();

			// The icons are not owned; they live as long as the
			// application.
			void				SetIcons(const MemoryIcons* icons);
			void				SetSize(float width, float height);
			void				SetDark(bool dark);
			const MemoryPlay::Layout& Layout() const { return fLayout; }

			// A card whose kCardOpen changed turns over with a flip. With
			// `animate` false (a new game) the cards just lie as they are.
			void				SetSnapshot(const MemorySnapshot& snapshot,
									bool animate, bigtime_t now);

			// A pair: both cards swell like a Doubles merge and a streak of
			// light runs over them, once the second card is open.
			void				Match(int32 first, int32 second,
									bigtime_t now);
			// A miss: both cards shake, once the second card is open.
			void				Miss(int32 first, int32 second,
									bigtime_t now);
			// Doubles' party, from `card`.
			void				StartParty(int32 card, bigtime_t now);
			// The board fades out (for the best times) or back in.
			void				FadeBoard(bool out, bigtime_t now);

			SceneState			Build(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);

private:
			struct Effect {
				int32			cards[2];
				bigtime_t		start;
			};

			// False when the atlas was full and `lastTry` is false; on
			// the last try a face without room is drawn empty.
			bool				_BuildAll(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads,
									SceneState& state, bool lastTry);
			bool				_AddCard(uint32 card, bigtime_t now,
									float boardAlpha, Atlas& atlas,
									std::vector<Quad>& quads,
									SceneState& state, bool lastTry);
			// B_OK with the icon's place in the atlas; B_NO_MEMORY when
			// the atlas is full; another error when the icon cannot be
			// drawn (the face stays empty).
			status_t			_IconSource(uint32 face, Atlas& atlas,
									BRect& source);
			float				_EffectProgress(
									const std::vector<Effect>& effects,
									uint32 card, bigtime_t now,
									bigtime_t length) const;

			const MemoryIcons*	fIcons;
			MemoryPlay::Layout	fLayout;
			float				fWidth;
			float				fHeight;
			bool				fDark;
			MemorySnapshot		fSnapshot;
			bigtime_t			fFlipStart[MemoryPlay::kMaxCards];
				// 0, or when the card began to turn over
			std::vector<Effect>	fMatches;
			std::vector<Effect>	fMisses;
			BGameKit::BPartyEffect fParty;
			bool				fPartying;
			bigtime_t			fPartyStart;
			bool				fFadeOut;
			bigtime_t			fFadeStart;
};


#endif	// MEMORY_SCENE_H
