/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BeMines' achievements: two for each level and two for any level. The
 * names and the times are BeMines' own.
 */
#ifndef ACHIEVEMENTS_H
#define ACHIEVEMENTS_H


#include <Message.h>
#include <String.h>
#include <StringList.h>


enum {
	kLevelBeginner = 0,
	kLevelIntermediate,
	kLevelExpert,
	kLevelCustom,
	kLevelCount
};


class Achievements {
public:
	enum {
		kGroupCount = 4,
			// the three levels, then any level
		kPerGroup = 2,
		kAnyLevel = 3
	};

								Achievements();

			// Counts a won game; the names of what it unlocked go into
			// `unlocked`.
			void				AddWin(int32 level, int64 seconds,
									BStringList& unlocked);
			void				Reset();

			bool				IsUnlocked(int32 group, int32 index) const;
	static	BString				GroupTitle(int32 group);
			// The name, and what it takes.
	static	void				GetText(int32 group, int32 index,
									BString& name, BString& task);

			// The fields in BeMines' settings file.
			void				Load(const BMessage& settings);
			void				Save(BMessage& settings) const;

private:
			bool				_Unlock(int32 group, int32 index,
									BStringList& unlocked);

			bool				fUnlocked[kGroupCount][kPerGroup];
			int32				fGamesWon;
};


#endif	// ACHIEVEMENTS_H
