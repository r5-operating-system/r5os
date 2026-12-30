/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef OVERVIEW_VIEW_H
#define OVERVIEW_VIEW_H


#include <View.h>

#include <map>
#include <vector>

#include "OverviewReader.h"


class BColumn;
class BColumnListView;
class BGroupLayout;
class BRow;


/*!	The page Overview: whether the card or the processor renders the desktop,
	runs Vulkan and decodes a film, what the parts of the computer do, and the
	programs (docs/design/ACTIVITY-OVERVIEW.md).
*/
class OverviewView : public BView {
public:
								OverviewView();
	virtual						~OverviewView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				FrameResized(float width, float height);

			// Nothing is read while the page is not on the screen.
			void				SetActive(bool active);
			void				CopyToClipboard() const;

private:
			class StatusCard;
			class ValueCard;
			class SystemCard;

			void				_Update();
			void				_UpdateStatus(const OverviewData& data);
			void				_UpdateParts(const OverviewData& data);
			void				_UpdateSystem(const OverviewData& data);
			void				_UpdatePrograms(const OverviewData& data);
			void				_FitColumns();

			OverviewReader*		fReader;
			bool				fActive;

			StatusCard*			fDesktop;
			StatusCard*			fVulkan;
			StatusCard*			fVideo;
			BGroupLayout*		fParts;
			ValueCard*			fProcessor;
			std::vector<ValueCard*> fCards;
			ValueCard*			fMemory;
			SystemCard*			fSystem;

			BColumnListView*	fPrograms;
			std::vector<BColumn*> fColumns;
			std::map<team_id, BRow*> fRows;
			bool				fHasCards;
};


#endif	// OVERVIEW_VIEW_H
