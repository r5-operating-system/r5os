/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The sounds of a game that a person installs, such as BeMines and Lights
 * Off: files in a folder beside the program.
 */
#ifndef GAME_SOUNDS_H
#define GAME_SOUNDS_H


#include <SupportDefs.h>


class BFileGameSound;


class GameSounds {
public:
	enum {
		kMaxSounds = 8
	};

								// `folder` is beside the program; `files`
								// are static texts.
								GameSounds(const char* folder,
									const char* const* files, int32 count);
								~GameSounds();

			void				SetEnabled(bool enabled);
			bool				IsEnabled() const { return fEnabled; }
			// Nothing happens when a sound cannot be played, as on a
			// computer without an audio device.
			void				Play(int32 which);

private:
								GameSounds(const GameSounds&);
			GameSounds&			operator=(const GameSounds&);

			void				_Load();

			const char*			fFolder;
			const char* const*	fFiles;
			int32				fCount;
			bool				fEnabled;
			bool				fLoaded;
			BFileGameSound*		fPlayers[kMaxSounds];
};


#endif	// GAME_SOUNDS_H
