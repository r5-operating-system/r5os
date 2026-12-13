/*
 * Copyright 2000, Georges-Edouard Berenger. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * R5 changes are MIT, in SPDX-Snippet markers.
 */
#ifndef _TEAM_BAR_MENU_ITEM_H_
#define _TEAM_BAR_MENU_ITEM_H_


#include "IconMenuItem.h"


class TeamBarMenuItem : public IconMenuItem {
public:
					TeamBarMenuItem(BMenu* menu, BMessage* kill_team, team_id team,
						BBitmap* icon, bool deleteIcon);

	virtual			~TeamBarMenuItem();

	virtual	void	DrawContent();
	virtual	void	GetContentSize(float* width, float* height);
	void			DrawBar(bool force);
	void			BarUpdate();
	void			Init();
	void			Reset(char* name, team_id team, BBitmap* icon, bool deleteIcon);

	double			fUser;
	double			fKernel;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	double			fGPU;
		// the team's share of GPU time, -1 without a GPU file open
// SPDX-SnippetEnd

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void	_DrawGPUBar();
// SPDX-SnippetEnd

private:
	team_id			fTeamID;
	team_usage_info	fTeamUsageInfo;
	bigtime_t		fLastTime;
	float			fGrenze1;
	float			fGrenze2;
};


#endif // _TEAM_BAR_MENU_ITEM_H_
