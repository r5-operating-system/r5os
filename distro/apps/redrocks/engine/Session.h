/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A person at the game: the title, the map, the levels, the texts, the end.
 * The window gives it the keys and shows the picture, the sounds and the
 * cards.
 */
#ifndef REDROCKS_SESSION_H
#define REDROCKS_SESSION_H


#include <memory>
#include <string>
#include <vector>

#include "Ending.h"
#include "MapPlay.h"
#include "Stage.h"
#include "TextReader.h"


// The cards the window shows over the picture. The game stands still until
// CloseCard().
enum CardKind {
	kNoCard = 0,
	kStatueCard,
	kShipCard,
	kGameOverCard,
	kEndCard
};

enum BookText {
	kStoryText = 0,
	kHelpText
};


class Session : public SoundSink {
public:
							Session(const GameData& data, uint32_t seed);
	virtual					~Session();

			void			NewGame();
			void			Continue(const Progress& progress);
			// Back to the title.
			void			EndGame();
			bool			IsPlaying() const { return fPlaying; }

			// One update. `key`: some key went down since the last.
			void			Update(const Input& input, bool key, int ticks);
			void			Draw(Canvas& canvas) const;
			uint8_t			BorderColour() const;

			CardKind		Card() const { return fCard; }
			const std::string& Message() const { return fMessage; }
			void			CloseCard();

			// A text over what is on now. Closes with a key.
			void			OpenText(BookText text);
			bool			IsReading() const { return fReader.IsOpen(); }
			void			CloseText();
			void			ScrollText(int lines) { fReader.ScrollBy(lines); }
			int				TextPage() const { return fReader.PageLines(); }

			const Progress&	Game() const { return fProgress; }
			// What to save: inside a level, the state from before it.
			const Progress&	Saved() const
								{ return fStage ? fBefore : fProgress; }
			// True once after each time that a level ended.
			bool			TakeSaveNow();
			// NULL when he is not in a level.
			const bool*		Keys() const
								{ return fStage ? fStage->Keys() : NULL; }

			// The sounds that began since the last call.
			std::vector<int> TakeSounds();
	virtual	void			PlaySound(int number);

private:
	enum Scene {
		kTitleScene = 0,
		kCreditsScene,
		kMapScene,
		kKeensScene,
			// how many are left, over the map
		kStageScene,
		kEndingScene,
		kEndTextScene
	};

			void			_ShowMap();
			void			_ShowKeens();
			void			_StageEnded(StageResult result);
			void			_DrawTitle(Canvas& canvas) const;
			void			_DrawCredits(Canvas& canvas) const;
			void			_DrawKeens(Canvas& canvas) const;

			const GameData&	fData;
			uint32_t		fSeed;
			Scene			fScene;
			int				fTicks;
				// in the scene
			bool			fPlaying;
			Progress		fProgress;
			Progress		fBefore;
				// when he went into the level
			std::unique_ptr<MapPlay> fMap;
			std::unique_ptr<Stage> fStage;
			std::unique_ptr<Ending> fEnding;
			TextReader		fReader;
			int				fScrollUpdates;
			CardKind		fCard;
			std::string		fMessage;
			bool			fSaveNow;
			std::vector<int> fSounds;
};


#endif	// REDROCKS_SESSION_H
