/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media's Audio Devices page (issue #5680): one table of every audio and
 * video device, the chosen device's hardware controls under it, and the
 * engine buffer, headphone surround and USB layout behind the lock.
 */
#ifndef AUDIO_DEVICES_VIEW_H
#define AUDIO_DEVICES_VIEW_H


#include <MediaAddOn.h>
#include <MediaNode.h>
#include <ObjectList.h>

#include "MediaPage.h"


class BBox;
class BColumnListView;
class BGridView;
class BGroupView;
class BMenuField;
class BMessageRunner;
class BParameterWeb;
class BPopUpMenu;
class BStringView;
class MenuColumn;
class ParameterWebView;


class AudioDevicesView : public MediaPage {
public:
								AudioDevicesView();
	virtual						~AudioDevicesView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

	virtual	void				MediaServicesChanged(bool running);
	virtual	void				LockChanged(bool unlocked);
	virtual	bool				CanRevert() const { return true; }
	virtual	void				Revert();
	virtual	bool				HasDefaults() const { return true; }
	virtual	void				Defaults();

			struct Device {
				dormant_node_info	info;
				bool				audioOut;
				bool				audioIn;
				bool				videoOut;
				bool				videoIn;
				BParameterWeb*		web;
				int32				rateParameter;
			};

private:
			void				_FindDevices();
			void				_BuildTable();
			void				_ReadDefaults();
			void				_SelectDevice(int32 index);
			void				_MarkSelected();
			void				_ShowCellMenu(BMessage* message);
			void				_UpdateArrows();
			void				_AlignLabels();
			void				_ReleaseControlNode();
			void				_ShowControls();
			void				_SetRate(int32 index, int32 value);
			void				_SetDefaults(int32 index, bool output,
									bool input);
			void				_WatchFlavors();
			void				_ScheduleRefresh();

			BMenuField*			_MakeBufferMenu();
			BMenuField*			_MakeSurroundMenu();
			BMenuField*			_MakeLayoutMenu();
			void				_SetEngineBuffer(int32 frames);
			void				_SetSurround(bool enabled);
			void				_SetLayout(int32 channels);
			void				_RefreshLock();
			void				_UpdateLock();
			void				_SaveFailed(const char* what,
									const BString& error, status_t status);

			BObjectList<Device, true> fDevices;
			int32				fSelected;
			dormant_node_info	fDefaultOut;
			dormant_node_info	fDefaultIn;
			dormant_node_info	fDefaultVideoOut;
			dormant_node_info	fDefaultVideoIn;
			bool				fHasDefaultOut;
			bool				fHasDefaultIn;
			bool				fHasDefaultVideoOut;
			bool				fHasDefaultVideoIn;

			BColumnListView*	fTable;
			MenuColumn*			fRateColumn;
			MenuColumn*			fDefaultColumn;
			BBox*				fControlsBox;
			BGroupView*			fControlsHolder;
			BGridView*			fEngineGrid;
			media_node			fControlNode;
			bool				fHasControlNode;
			BParameterWeb*		fControlWeb;
			ParameterWebView*	fControlView;

			BMenuField*			fBufferField;
			BMenuField*			fSurroundField;
			BMenuField*			fLayoutField;
			BPopUpMenu*			fBufferMenu;
			BPopUpMenu*			fSurroundMenu;
			BPopUpMenu*			fLayoutMenu;
			BStringView*		fHint;
			BMessageRunner*		fRefreshRunner;
			bool				fNeedsLock;
			bool				fUnlocked;

			// The values from when the window opened, for Revert.
			int32				fOpenBuffer;
			bool				fOpenSurround;
			int32				fOpenLayout;
			dormant_node_info	fOpenDefaultOut;
			dormant_node_info	fOpenDefaultIn;
			bool				fOpenHasDefaultOut;
			bool				fOpenHasDefaultIn;
};


#endif	// AUDIO_DEVICES_VIEW_H
